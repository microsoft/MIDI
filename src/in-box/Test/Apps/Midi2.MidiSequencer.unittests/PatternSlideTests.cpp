// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatternSlideTests.h"

#include "NoteExpression.h"
#include "PatternTemplates.h"
#include "SequencePattern.h"
#include "SequencePatternSlide.h"
#include "SequenceRender.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Step = TicksPerQuarterNote / 4;

    // Step 0 (48) slides into step 1 (55); step 2 (50) doesn't follow a slide.
    Clip Line(PatternSlide style)
    {
        Clip clip{};
        clip.Id = L"line";
        clip.Kind = ClipKind::Pattern;
        clip.Seed = 7;
        clip.Pattern = MakeMelodicPattern();
        clip.Pattern->SlideStyle = style;

        auto& lane = clip.Pattern->Lanes[0];
        lane.Id = L"lane";
        SetStepOn(lane, 0, true, 48)->Slide = true;
        SetStepOn(lane, 1, true, 55);
        SetStepOn(lane, 2, true, 50);

        RefreshPatternPreview(clip);
        return clip;
    }

    struct Played
    {
        std::vector<Note> Notes{};
        std::vector<ClipEvent> Events{};
    };

    Played Pass(Clip const& clip, uint64_t pass, HumanizeContext const* humanize = nullptr)
    {
        auto const start = static_cast<int64_t>(pass) * clip.Length;

        Played played{};
        std::function<void(ClipEvent const&)> const addEvent = [&played](ClipEvent const& event) { played.Events.push_back(event); };
        ForEachPatternNote(clip, start, start + clip.Length, pass, start, start + clip.Length, true,
            [&played](Note const& note) { played.Notes.push_back(note); }, humanize, &addEvent);
        return played;
    }

    Sequence OneClip(Clip const& clip, double beatsPerMinute = 120.0)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, beatsPerMinute } };
        sequence.Clips = { clip };

        Track track{};
        track.Id = L"t";
        track.Timeline = { Placement{ clip.Id, 0, 0 } };
        sequence.Tracks.push_back(track);
        return sequence;
    }

    std::vector<RenderedMessage> Render(Sequence const& sequence, int64_t from, int64_t to)
    {
        std::vector<RenderedMessage> messages{};
        RenderTrack(sequence, sequence.Tracks[0], from, to, messages);
        return messages;
    }

    uint32_t Status(uint32_t word) noexcept { return (word >> 20) & 0x0F; }
    uint32_t Index(uint32_t word) noexcept { return (word >> 8) & 0x7F; }

    bool IsController(ClipEvent const& event, uint8_t controller) noexcept
    {
        return Status(event.Words[0]) == 0xB && Index(event.Words[0]) == controller;
    }

    bool IsController(RenderedMessage const& message, uint8_t controller) noexcept
    {
        return message.Kind == RenderedKind::Other && Status(message.Words[0]) == 0xB && Index(message.Words[0]) == controller;
    }

    bool IsNoteOn(RenderedMessage const& message, uint8_t number) noexcept
    {
        return message.Kind == RenderedKind::NoteOn && Index(message.Words[0]) == number;
    }

    // Where the first message matching is, or the number of messages when none does.
    template <typename Match>
    size_t Find(std::vector<RenderedMessage> const& messages, Match const& match)
    {
        return static_cast<size_t>(std::find_if(messages.begin(), messages.end(), match) - messages.begin());
    }

    std::vector<ClipEvent> BendsOn(std::vector<ClipEvent> const& events, uint8_t number)
    {
        std::vector<ClipEvent> bends{};

        for (auto const& event : events)
        {
            if (auto const bent = PerNotePitchBendOf(event); bent.has_value() && bent->Number == number)
            {
                bends.push_back(event);
            }
        }

        return bends;
    }

    bool InNaturalMinor(uint8_t note, uint8_t key) noexcept
    {
        auto const degree = (note + 12 - key % 12) % 12;
        return degree == 0 || degree == 2 || degree == 3 || degree == 5 || degree == 7 || degree == 8 || degree == 10;
    }
}

void PatternSlideTests::OverlapPlaysAsBefore()
{
    auto const played = Pass(Line(PatternSlide::Overlap), 0);

    VERIFY_ARE_EQUAL(size_t{ 3 }, played.Notes.size());
    VERIFY_ARE_EQUAL(Step + Step / 4, played.Notes[0].Length);
    VERIFY_ARE_EQUAL(Step / 2, played.Notes[1].Length);
    VERIFY_IS_TRUE(played.Events.empty());
}

void PatternSlideTests::PortamentoSendsControllersBeforeEachNoteOn()
{
    auto clip = Line(PatternSlide::Portamento);
    clip.Pattern->SlideMs = 250;

    // The overlap stays, so a synth that only glides on overlapping notes still slides.
    auto const played = Pass(clip, 0);
    VERIFY_ARE_EQUAL(Step + Step / 4, played.Notes[0].Length);

    auto const messages = Render(OneClip(clip), 0, clip.Length);

    struct Expected
    {
        int64_t Tick{ 0 };
        uint8_t Number{ 0 };
        bool Slid{ false };
    };

    for (auto const& expected : { Expected{ 0, 48, false }, Expected{ Step, 55, true }, Expected{ Step * 2, 50, false } })
    {
        auto const tick = expected.Tick;
        auto const number = expected.Number;
        auto const slid = expected.Slid;
        auto const on = Find(messages, [&](RenderedMessage const& m) { return m.Tick == tick && IsNoteOn(m, number); });
        auto const portamento = Find(messages, [&](RenderedMessage const& m) { return m.Tick == tick && IsController(m, PortamentoController); });
        auto const time = Find(messages, [&](RenderedMessage const& m) { return m.Tick == tick && IsController(m, PortamentoTimeController); });

        VERIFY_IS_LESS_THAN(on, messages.size());
        VERIFY_IS_LESS_THAN(portamento, on);
        VERIFY_ARE_EQUAL(slid ? 0xFFFFFFFFu : 0u, messages[portamento].Words[1]);

        if (slid)
        {
            // Time first, then on, then the note.
            VERIFY_IS_LESS_THAN(time, portamento);
            VERIFY_ARE_EQUAL(ScaleUp(PortamentoTimeValue(250), 7, 32), messages[time].Words[1]);
            VERIFY_ARE_EQUAL(uint8_t{ 64 }, PortamentoTimeValue(250));
        }
        else
        {
            VERIFY_ARE_EQUAL(messages.size(), time);
        }
    }

    // The last step slides into the first step of the next pass.
    FindStep(clip.Pattern->Lanes[0], 2)->Slide = false;
    SetStepOn(clip.Pattern->Lanes[0], 15, true, 43)->Slide = true;
    auto const next = Pass(clip, 1);
    auto const first = std::find_if(next.Events.begin(), next.Events.end(), [](ClipEvent const& e) { return IsController(e, PortamentoController); });
    VERIFY_IS_TRUE(first != next.Events.end());
    VERIFY_ARE_EQUAL(clip.Length, first->Tick);
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, first->Words[1]);
    VERIFY_ARE_EQUAL(0u, Pass(clip, 0).Events[0].Words[1]);
}

void PatternSlideTests::PortamentoMovesWithHumanize()
{
    auto clip = Line(PatternSlide::Portamento);
    clip.Pattern->Humanize.TimingMs = 30;
    clip.Pattern->Humanize.TighterOnBeat = false;

    auto const played = Pass(clip, 3);
    auto moved{ false };

    for (auto const& note : played.Notes)
    {
        moved = moved || (note.Tick - 3 * clip.Length) % Step != 0;
        VERIFY_IS_TRUE(std::any_of(played.Events.begin(), played.Events.end(),
            [&](ClipEvent const& e) { return e.Tick == note.Tick && IsController(e, PortamentoController); }));
    }

    VERIFY_IS_TRUE(moved);
}

void PatternSlideTests::PerNoteBendSlidesFromTheNoteBefore()
{
    auto const clip = Line(PatternSlide::PerNoteBend);
    auto const played = Pass(clip, 0);

    // No overlap: the sliding note ends where the next starts.
    VERIFY_ARE_EQUAL(Step, played.Notes[0].Length);

    // Only the note slid into bends, starting at 48's pitch, below 55, and coming back to the middle.
    VERIFY_IS_TRUE(BendsOn(played.Events, 48).empty());
    VERIFY_IS_TRUE(BendsOn(played.Events, 50).empty());

    auto const bends = BendsOn(played.Events, 55);
    VERIFY_IS_GREATER_THAN(bends.size(), size_t{ 4 });
    VERIFY_ARE_EQUAL(Step, bends.front().Tick);
    VERIFY_ARE_EQUAL(BendValue(-7.0, 12.0), bends.front().Words[1]);
    VERIFY_IS_LESS_THAN(bends.front().Words[1], PitchBendCenter);
    VERIFY_ARE_EQUAL(PitchBendCenter, bends.back().Words[1]);
    VERIFY_IS_LESS_THAN(bends.back().Tick, played.Notes[1].Tick + played.Notes[1].Length);
    VERIFY_IS_TRUE(std::none_of(played.Events.begin(), played.Events.end(), [](ClipEvent const& e) { return IsController(e, PortamentoController); }));

    // The first bend goes out before the note on at the same tick.
    auto const messages = Render(OneClip(clip), 0, clip.Length);
    auto const on = Find(messages, [](RenderedMessage const& m) { return IsNoteOn(m, 55); });
    auto const bend = Find(messages, [](RenderedMessage const& m) { return m.Kind == RenderedKind::Other && Status(m.Words[0]) == 0x6; });
    VERIFY_IS_LESS_THAN(bend, on);
    VERIFY_ARE_EQUAL(messages[on].Tick, messages[bend].Tick);
}

void PatternSlideTests::PerNoteBendFollowsTheTempo()
{
    auto clip = Line(PatternSlide::PerNoteBend);
    clip.Pattern->SlideMs = 40;

    auto const lastBend = [&clip](double beatsPerMinute)
    {
        int64_t last{ 0 };

        for (auto const& m : Render(OneClip(clip, beatsPerMinute), 0, clip.Length))
        {
            if (m.Kind == RenderedKind::Other && Status(m.Words[0]) == 0x6)
            {
                last = m.Tick;
            }
        }

        return last;
    };

    // 40 ms is 76.8 ticks at 120 BPM and 38.4 at 60 BPM, rounded down by the tempo map.
    VERIFY_ARE_EQUAL(Step + 76, lastBend(120.0));
    VERIFY_ARE_EQUAL(Step + 38, lastBend(60.0));
}

void PatternSlideTests::PerNoteBendInsideAWindow()
{
    auto const clip = Line(PatternSlide::PerNoteBend);
    auto const sequence = OneClip(clip);

    auto const bendsIn = [](std::vector<RenderedMessage> const& messages)
    {
        std::vector<std::pair<int64_t, uint32_t>> bends{};

        for (auto const& m : messages)
        {
            if (m.Kind == RenderedKind::Other && Status(m.Words[0]) == 0x6)
            {
                bends.emplace_back(m.Tick, m.Words[1]);
            }
        }

        return bends;
    };

    auto const whole = bendsIn(Render(sequence, 0, clip.Length));
    std::vector<std::pair<int64_t, uint32_t>> pieces{};

    // In pieces that start after the note does, the way playback renders.
    for (int64_t from = 0; from < clip.Length; from += 37)
    {
        auto const part = bendsIn(Render(sequence, from, std::min(from + 37, clip.Length)));
        pieces.insert(pieces.end(), part.begin(), part.end());
    }

    VERIFY_IS_FALSE(whole.empty());
    VERIFY_IS_TRUE(whole == pieces);
}

void PatternSlideTests::IntervalsPastTheRangeAreNotBent()
{
    auto clip = Line(PatternSlide::PerNoteBend);
    clip.Pattern->SlideBendRange = 5;
    VERIFY_IS_TRUE(Pass(clip, 0).Events.empty());

    clip.Pattern->SlideBendRange = 7;
    VERIFY_IS_FALSE(Pass(clip, 0).Events.empty());
}

void PatternSlideTests::DrumPatternsIgnoreSlides()
{
    Clip clip{};
    clip.Id = L"drums";
    clip.Kind = ClipKind::Pattern;
    clip.Pattern = MakeDrumPattern();
    clip.Pattern->SlideStyle = PatternSlide::Portamento;

    for (uint16_t i = 0; i < 4; ++i)
    {
        SetStepOn(clip.Pattern->Lanes[0], i, true, 36)->Slide = true;
    }

    RefreshPatternPreview(clip);

    auto const played = Pass(clip, 0);
    VERIFY_ARE_EQUAL(size_t{ 4 }, played.Notes.size());
    VERIFY_IS_TRUE(played.Events.empty());
    VERIFY_ARE_EQUAL(Step / 2, played.Notes[0].Length);
}

void PatternSlideTests::MakeNotesKeepsTheSlides()
{
    for (auto const style : { PatternSlide::Portamento, PatternSlide::PerNoteBend })
    {
        auto const clip = Line(style);
        auto const notes = MakeNotesFromPattern(clip, clip.Length);
        auto const played = Pass(clip, 0);

        VERIFY_IS_TRUE(notes.Notes == played.Notes);
        VERIFY_IS_TRUE(notes.Events == played.Events);
        VERIFY_IS_FALSE(notes.Events.empty());
    }
}

void PatternSlideTests::SettingsRoundTrip()
{
    auto const write = [](Clip const& clip)
    {
        auto sequence = OneClip(clip);
        return WriteSequenceJson(sequence);
    };

    // Nothing new is written at the defaults, or for a drum pattern.
    auto const plain = write(Line(PatternSlide::Overlap));

    for (auto const key : { L"slideStyle", L"slideMs", L"slideBendRange" })
    {
        VERIFY_IS_TRUE(plain.find(key) == std::wstring::npos, key);
    }

    Clip drums{};
    drums.Id = L"drums";
    drums.Kind = ClipKind::Pattern;
    drums.Pattern = MakeDrumPattern();
    drums.Pattern->SlideStyle = PatternSlide::PerNoteBend;
    drums.Pattern->SlideMs = 200;
    VERIFY_IS_TRUE(write(drums).find(L"slide") == std::wstring::npos);

    for (auto const style : { PatternSlide::Portamento, PatternSlide::PerNoteBend })
    {
        auto clip = Line(style);
        clip.Pattern->SlideMs = 120;
        clip.Pattern->SlideBendRange = 24;

        Sequence read{};
        VERIFY_IS_TRUE(ReadSequenceJson(write(clip), read).Succeeded());

        auto const& back = *FindClip(read, L"line")->Pattern;
        VERIFY_IS_TRUE(SamePatternSlide(*clip.Pattern, back));
        VERIFY_IS_TRUE(back.Unknown == nullptr || !back.Unknown.HasKey(L"slideStyle"));
    }

    // Out of range values come back in range.
    PatternSettings wild = MakeMelodicPattern();
    wild.SlideStyle = static_cast<PatternSlide>(9);
    wild.SlideMs = 5000;
    wild.SlideBendRange = 0;
    NormalizePattern(wild);
    VERIFY_IS_TRUE(wild.SlideStyle == PatternSlide::Overlap);
    VERIFY_ARE_EQUAL(MaximumSlideMs, wild.SlideMs);
    VERIFY_ARE_EQUAL(MinimumSlideBendRange, wild.SlideBendRange);
}

void PatternSlideTests::AcidLineIsInKeyAndRepeatable()
{
    for (uint8_t key = 0; key < 12; ++key)
    {
        for (uint32_t seed = 1; seed <= 20; ++seed)
        {
            auto const line = MakeAcidLine(key, seed * 7919u, 3);
            VERIFY_IS_TRUE(line.Mode == PatternMode::Melodic);
            VERIFY_ARE_EQUAL(uint16_t{ 16 }, line.StepCount);
            VERIFY_ARE_EQUAL(Step, line.StepTicks);
            VERIFY_ARE_EQUAL(uint8_t{ 3 }, line.Channel);

            auto const& lane = line.Lanes.at(0);
            auto const root = lane.Note;
            VERIFY_ARE_EQUAL(static_cast<int>(key), root % 12);
            VERIFY_IS_TRUE(root >= 30 && root <= 42);

            auto const first = FindStep(lane, 0);
            VERIFY_IS_NOT_NULL(first);
            VERIFY_ARE_EQUAL(root, first->Note);

            auto const last = FindStep(lane, 15);
            VERIFY_IS_TRUE(last == nullptr || !last->Slide);

            for (auto const& step : lane.Steps)
            {
                VERIFY_IS_TRUE(InNaturalMinor(step.Note, key));
                VERIFY_IS_TRUE(step.Note >= root && step.Note <= root + 24);
            }
        }
    }

    // The same seed makes the same line; other seeds make others.
    auto const a = MakeAcidLine(9, 1234, 0);
    VERIFY_IS_TRUE(a.Lanes[0].Steps == MakeAcidLine(9, 1234, 0).Lanes[0].Steps);

    std::set<std::vector<uint8_t>> lines{};
    size_t on{ 0 };
    size_t accents{ 0 };
    size_t slides{ 0 };

    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        std::vector<uint8_t> notes(16, 0);
        auto const line = MakeAcidLine(9, seed, 0);

        for (auto const& step : line.Lanes[0].Steps)
        {
            notes[step.Index] = step.Note;
            ++on;
            accents += step.Accent ? 1 : 0;
            slides += step.Slide ? 1 : 0;
        }

        lines.insert(notes);
    }

    VERIFY_IS_GREATER_THAN(lines.size(), size_t{ 45 });

    // About 70% of 800 steps on, and about a quarter and a fifth of those accented and sliding.
    VERIFY_IS_TRUE(on > 480 && on < 640);
    VERIFY_IS_TRUE(accents > on / 8 && accents < on * 2 / 5);
    VERIFY_IS_TRUE(slides > on / 10 && slides < on / 3);
}
