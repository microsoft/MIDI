// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HumanizeTests.h"

#include "GeneratorKinds.h"
#include "SequenceArpeggiator.h"
#include "SequenceBlockChords.h"
#include "SequenceGenerator.h"
#include "SequenceHumanize.h"
#include "SequencePattern.h"
#include "SequenceRender.h"
#include "SequenceSerializer.h"
#include "SequenceStrum.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Step = TicksPerQuarterNote / 4;
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    HumanizeAmount Amount(uint8_t ms, uint8_t velocity, bool tighter)
    {
        HumanizeAmount amount{};
        amount.TimingMs = ms;
        amount.VelocityPercent = velocity;
        amount.TighterOnBeat = tighter;
        return amount;
    }

    Clip EuclidClip(HumanizeAmount const& amount, uint32_t seed = 11)
    {
        Clip clip{};
        clip.Id = L"euclid";
        clip.Kind = ClipKind::Generator;
        clip.Length = Bar;
        clip.Seed = seed;
        clip.Generator = MakeEuclideanGenerator();
        clip.Generator->Humanize = amount;
        return clip;
    }

    // A kick on each beat and a hi-hat on every step.
    Clip DrumClip(HumanizeAmount const& amount, uint32_t seed = 11)
    {
        Clip clip{};
        clip.Id = L"drums";
        clip.Kind = ClipKind::Pattern;
        clip.Length = Bar;
        clip.Seed = seed;
        clip.Pattern = MakeDrumPattern();

        // Ids as a file keeps them, so two clips made here move the same way.
        for (size_t lane = 0; lane < clip.Pattern->Lanes.size(); ++lane)
        {
            clip.Pattern->Lanes[lane].Id = L"lane" + std::to_wstring(lane);
        }

        for (uint16_t i = 0; i < 16; ++i)
        {
            if (i % 4 == 0)
            {
                SetStepOn(clip.Pattern->Lanes[0], i, true, 36);
            }

            SetStepOn(clip.Pattern->Lanes[2], i, true, 42);
        }

        clip.Pattern->Humanize = amount;
        return clip;
    }

    std::vector<Note> GeneratorPass(Clip const& clip, uint64_t pass, HumanizeContext const* context = nullptr)
    {
        auto const start = static_cast<int64_t>(pass) * clip.Length;
        std::vector<Note> notes{};
        ForEachGeneratorNote(clip, start, start + clip.Length, pass, start, start + clip.Length, true,
            [&notes](Note const& note) { notes.push_back(note); }, nullptr, context);
        return notes;
    }

    std::vector<Note> PatternPass(Clip const& clip, uint64_t pass, HumanizeContext const* context = nullptr)
    {
        auto const start = static_cast<int64_t>(pass) * clip.Length;
        std::vector<Note> notes{};
        ForEachPatternNote(clip, start, start + clip.Length, pass, start, start + clip.Length, true,
            [&notes](Note const& note) { notes.push_back(note); }, context);
        return notes;
    }

    // Where a note was written: the step nearest to it.
    int64_t Written(int64_t tick) noexcept
    {
        return (tick + Step / 2) / Step * Step;
    }

    std::vector<int64_t> Offsets(std::vector<Note> const& notes, int64_t passStart)
    {
        std::vector<int64_t> offsets{};

        for (auto const& note : notes)
        {
            offsets.push_back(note.Tick - passStart - Written(note.Tick - passStart));
        }

        return offsets;
    }

    bool SameNotes(std::vector<Note> const& a, std::vector<Note> const& b)
    {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](Note const& x, Note const& y)
        {
            return x.Tick == y.Tick && x.Length == y.Length && x.Number == y.Number && x.Velocity == y.Velocity;
        });
    }

    // Every message, in an order that doesn't depend on how the render was split up.
    std::vector<std::tuple<int64_t, int, std::array<uint32_t, 4>>> Messages(std::vector<RenderedMessage> const& rendered)
    {
        std::vector<std::tuple<int64_t, int, std::array<uint32_t, 4>>> messages{};

        for (auto const& message : rendered)
        {
            messages.emplace_back(message.Tick, static_cast<int>(message.Kind), message.Words);
        }

        std::sort(messages.begin(), messages.end());
        return messages;
    }
}

void HumanizeTests::OffLeavesNotesOnTheGrid()
{
    // Velocity alone leaves the timing as it was.
    for (auto const& amount : { Amount(0, 0, true), Amount(0, 0, false), Amount(0, 30, true) })
    {
        for (auto const& notes : { GeneratorPass(EuclidClip(amount), 0), PatternPass(DrumClip(amount), 0) })
        {
            VERIFY_IS_FALSE(notes.empty());

            for (auto const& note : notes)
            {
                VERIFY_ARE_EQUAL(int64_t{ 0 }, note.Tick % Step);
            }
        }
    }

    // Off is what the generator and the pattern always played.
    VERIFY_IS_TRUE(SameNotes(GeneratorPass(EuclidClip(Amount(0, 0, false)), 2), GeneratorPass(EuclidClip(HumanizeAmount{}), 2)));
    VERIFY_IS_TRUE(SameNotes(PatternPass(DrumClip(Amount(0, 0, false)), 2), PatternPass(DrumClip(HumanizeAmount{}), 2)));

    std::map<uint8_t, uint16_t> written{};

    for (auto const& ring : MakeEuclideanGenerator().Rings)
    {
        written[ring.Note] = ring.Velocity;
    }

    for (auto const& note : GeneratorPass(EuclidClip(Amount(0, 0, true)), 0))
    {
        VERIFY_ARE_EQUAL(written[note.Number], note.Velocity);
    }
}

void HumanizeTests::MovesWithinTheAmount()
{
    // At 120 BPM, 20 ms is 38.4 ticks; at 60 BPM, 19.2.
    Sequence slow{};
    slow.Tempo = { TempoPoint{ 0, 60.0 } };
    HumanizeContext const atSixty{ &slow, nullptr, nullptr };

    std::map<uint8_t, uint16_t> written{};

    for (auto const& ring : MakeEuclideanGenerator().Rings)
    {
        written[ring.Note] = ring.Velocity;
    }

    struct Case
    {
        HumanizeContext const* Context;
        int64_t Most;
    };

    for (auto const& run : { Case{ nullptr, 39 }, Case{ &atSixty, 20 } })
    {
        for (uint64_t pass = 0; pass < 3; ++pass)
        {
            auto const passStart = static_cast<int64_t>(pass) * Bar;
            auto const generated = GeneratorPass(EuclidClip(Amount(20, 10, false)), pass, run.Context);
            auto const pattern = PatternPass(DrumClip(Amount(20, 10, false)), pass, run.Context);

            VERIFY_ARE_EQUAL(GeneratorPass(EuclidClip(HumanizeAmount{}), pass).size(), generated.size());
            VERIFY_ARE_EQUAL(PatternPass(DrumClip(HumanizeAmount{}), pass).size(), pattern.size());

            size_t moved{ 0 };
            size_t louder{ 0 };

            for (auto const* notes : { &generated, &pattern })
            {
                for (auto const offset : Offsets(*notes, passStart))
                {
                    VERIFY_IS_TRUE(std::abs(offset) <= run.Most, String().Format(L"moved %lld ticks", offset));
                    moved += offset != 0 ? 1 : 0;
                }

                for (auto const& note : *notes)
                {
                    // Never out of its own pass, so it never plays before the clip starts.
                    VERIFY_IS_TRUE(note.Tick >= passStart && note.Tick < passStart + Bar);
                }
            }

            for (auto const& note : generated)
            {
                auto const was = static_cast<double>(written[note.Number]);
                VERIFY_IS_TRUE(std::abs(static_cast<double>(note.Velocity) - was) <= was * 0.1 + 1.0);
                louder += note.Velocity != written[note.Number] ? 1 : 0;
            }

            VERIFY_IS_TRUE(moved > pattern.size() / 2);
            VERIFY_IS_TRUE(louder > generated.size() / 2);
        }
    }
}

void HumanizeTests::SameEveryTimeAndEachPassWhenAsked()
{
    auto const amount = Amount(30, 10, true);

    // The same seed and pass always move the same way.
    VERIFY_IS_TRUE(SameNotes(GeneratorPass(EuclidClip(amount), 1), GeneratorPass(EuclidClip(amount), 1)));
    VERIFY_IS_TRUE(SameNotes(PatternPass(DrumClip(amount), 1), PatternPass(DrumClip(amount), 1)));

    // Another seed moves them differently.
    VERIFY_IS_FALSE(Offsets(PatternPass(DrumClip(amount, 11), 0), 0) == Offsets(PatternPass(DrumClip(amount, 12), 0), 0));

    // A generator that plays the same each pass moves the same each pass; one that changes, and a
    // pattern, move differently each pass.
    auto same = EuclidClip(amount);
    VERIFY_IS_TRUE(Offsets(GeneratorPass(same, 0), 0) == Offsets(GeneratorPass(same, 1), Bar));

    auto changes = EuclidClip(amount);
    changes.Generator->ChangesEachPass = true;
    VERIFY_IS_FALSE(Offsets(GeneratorPass(changes, 0), 0) == Offsets(GeneratorPass(changes, 1), Bar));

    auto const drums = DrumClip(amount);
    VERIFY_IS_FALSE(Offsets(PatternPass(drums, 0), 0) == Offsets(PatternPass(drums, 1), Bar));

    // Make notes plays what playback does, pass by pass.
    auto const made = MakeNotesFromPattern(drums, Bar);
    Clip played{};
    played.Notes = PatternPass(drums, 0);
    SortClip(played);
    VERIFY_IS_TRUE(SameNotes(made.Notes, played.Notes));
}

void HumanizeTests::TighterOnTheBeat()
{
    // The same notes with the same seed, one loose and one tighter on the beat: on the beat it
    // moves about a third as far, and off the beat just as far. Pass 1, so nothing is held at the
    // pass start.
    auto const loose = PatternPass(DrumClip(Amount(40, 0, false)), 1);
    auto const tight = PatternPass(DrumClip(Amount(40, 0, true)), 1);

    VERIFY_ARE_EQUAL(loose.size(), tight.size());

    auto const looseOffsets = Offsets(loose, Bar);
    auto const tightOffsets = Offsets(tight, Bar);

    // 40 ms at 120 BPM is 76.8 ticks, a third of that about 27.
    size_t onBeat{ 0 };

    for (size_t i = 0; i < loose.size(); ++i)
    {
        if (Written(loose[i].Tick - Bar) % Beat == 0)
        {
            ++onBeat;
            VERIFY_IS_TRUE(std::abs(tightOffsets[i]) <= 28);
            VERIFY_IS_TRUE(std::abs(static_cast<double>(tightOffsets[i]) - static_cast<double>(looseOffsets[i]) * OnBeatTightness) <= 1.5);
        }
        else
        {
            VERIFY_ARE_EQUAL(looseOffsets[i], tightOffsets[i]);
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 8 }, onBeat);
}

void HumanizeTests::SmallWindowsPlayWhatOneWindowPlays()
{
    auto const amount = Amount(45, 15, true);

    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 100.0, true }, TempoPoint{ Bar * 4, 70.0 } };
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Chords.push_back(ChordEvent{ 0, Bar, 0, ChordType::Major });
    sequence.Harmony->Chords.push_back(ChordEvent{ Bar, Bar, 5, ChordType::Major });
    sequence.Harmony->Chords.push_back(ChordEvent{ Bar * 2, Bar * 4, 7, ChordType::Major });

    auto drums = DrumClip(amount);
    sequence.Clips.push_back(drums);

    auto euclid = EuclidClip(amount);
    euclid.Generator->ChangesEachPass = true;
    sequence.Clips.push_back(euclid);

    Clip melody{};
    melody.Id = L"melody";
    melody.Kind = ClipKind::Generator;
    melody.Length = Bar;
    melody.Seed = 5;
    melody.Generator = MakeChanceMelodyGenerator();
    melody.Generator->Humanize = amount;
    sequence.Clips.push_back(melody);

    Clip block{};
    block.Id = L"block";
    block.Kind = ClipKind::Generator;
    block.Length = Bar * 2;
    block.Seed = 3;
    block.Generator = MakeBlockChordsGenerator();
    block.Generator->BlockHits = BlockRhythm::Step;
    block.Generator->StepTicks = Beat / 2;
    block.Generator->BlockHold = true;
    block.Generator->Humanize = amount;
    sequence.Clips.push_back(block);

    Clip arpeggiator{};
    arpeggiator.Id = L"arp";
    arpeggiator.Kind = ClipKind::Generator;
    arpeggiator.Length = Bar;
    arpeggiator.Seed = 9;
    arpeggiator.Generator = MakeArpeggiatorGenerator();
    arpeggiator.Generator->ArpSource = ArpeggiatorSource::Chords;
    arpeggiator.Generator->Humanize = amount;
    sequence.Clips.push_back(arpeggiator);

    Clip strum{};
    strum.Id = L"strum";
    strum.Kind = ClipKind::Generator;
    strum.Length = Bar;
    strum.Seed = 4;
    strum.Generator = MakeStrumGenerator();
    strum.Generator->Humanize = amount;
    sequence.Clips.push_back(strum);

    // Each on a track of its own, placed off the bar so passes don't start at 0, looping.
    for (auto const& clip : sequence.Clips)
    {
        Track track{};
        track.Id = L"t" + clip.Id;
        track.Timeline = { Placement{ clip.Id, Beat * 3, Bar * 5 } };
        sequence.Tracks.push_back(track);
    }

    auto const end = Beat * 3 + Bar * 5;

    for (auto const& track : sequence.Tracks)
    {
        Log::Comment(String().Format(L"Track %s", track.Id.c_str()));

        std::vector<RenderedMessage> whole{};
        RenderTrack(sequence, track, 0, end, whole);

        std::vector<RenderedMessage> pieces{};

        for (int64_t from = 0; from < end; from += 37)
        {
            RenderTrack(sequence, track, from, std::min(from + 37, end), pieces);
        }

        size_t offGrid{ 0 };

        for (auto const& message : whole)
        {
            offGrid += message.Kind == RenderedKind::NoteOn && (message.Tick - Beat * 3) % Step != 0 ? 1 : 0;
        }

        VERIFY_IS_TRUE(whole.size() > 20);
        VERIFY_IS_TRUE(offGrid > 0);
        VERIFY_IS_TRUE(Messages(whole) == Messages(pieces));
    }
}

void HumanizeTests::SettingsRoundTrip()
{
    Sequence sequence{};

    auto drums = DrumClip(Amount(25, 12, false));
    auto euclid = EuclidClip(Amount(7, 0, true));
    sequence.Clips = { drums, euclid };

    Track track{};
    track.Id = L"t";
    track.Timeline = { Placement{ L"drums", 0, 0 }, Placement{ L"euclid", Bar, 0 } };
    sequence.Tracks.push_back(track);

    auto const text = WriteSequenceJson(sequence);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_IS_TRUE(FindClip(read, L"drums")->Pattern->Humanize == Amount(25, 12, false));
    VERIFY_IS_TRUE(FindClip(read, L"euclid")->Generator->Humanize == Amount(7, 0, true));

    // Off isn't written at all, so files without it don't change.
    sequence.Clips[0].Pattern->Humanize = HumanizeAmount{};
    sequence.Clips[1].Generator->Humanize = HumanizeAmount{};
    VERIFY_IS_TRUE(WriteSequenceJson(sequence).find(L"humanize") == std::wstring::npos);

    // Too much in a file is held to the most there can be.
    std::wstring tooMuch = text;
    auto const at = tooMuch.find(L"\"humanizeMs\": 25");
    VERIFY_IS_TRUE(at != std::wstring::npos);
    tooMuch.replace(at, 16, L"\"humanizeMs\": 900");

    Sequence clamped{};
    VERIFY_IS_TRUE(ReadSequenceJson(tooMuch, clamped).Succeeded());
    VERIFY_ARE_EQUAL(MaximumHumanizeMs, FindClip(clamped, L"drums")->Pattern->Humanize.TimingMs);
}
