// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PerformanceEffectsTests.h"
#include "SequenceTestData.h"

#include "PerformanceEffects.h"
#include "PerformanceRecorder.h"
#include "PerformanceStates.h"
#include "PlaybackEngine.h"
#include "RemoteControl.h"
#include "SequencePattern.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Eighth = TicksPerQuarterNote / 2;
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
    }

    struct Sent
    {
        uint64_t Timestamp{ 0 };
        std::array<uint32_t, 4> Words{};
    };

    class Recorder final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const&, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept override
        {
            try
            {
                Sent message{ timestamp, {} };
                std::copy_n(words, std::min<uint8_t>(wordCount, 4), message.Words.begin());

                std::scoped_lock guard{ m_lock };
                m_sent.push_back(message);
            }
            catch (...)
            {
            }
        }

        std::vector<Sent> All()
        {
            std::scoped_lock guard{ m_lock };
            return m_sent;
        }

    private:
        std::mutex m_lock{};
        std::vector<Sent> m_sent{};
    };

    struct Fixture
    {
        uint64_t Now{ PlayPressedAt };
        Recorder Output{};
        PlaybackEngine Engine{ Output, EngineClock{ [this]() { return Now; }, 1000000 } };
    };

    void RunUntil(Fixture& f, uint64_t end)
    {
        for (; f.Now < end; f.Now += 5000)
        {
            f.Engine.Sweep();
        }
    }

    bool IsNote(Sent const& message, uint32_t const status) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == status;
    }

    uint32_t NoteNumber(Sent const& message) noexcept
    {
        return (message.Words[0] >> 8) & 0x7F;
    }

    // The note started at a time, or 0 when none was.
    uint32_t NoteAt(std::vector<Sent> const& sent, uint64_t timestamp)
    {
        for (auto const& message : sent)
        {
            if (IsNote(message, 0x9) && message.Timestamp == timestamp)
            {
                return NoteNumber(message);
            }
        }

        return 0;
    }

    // In time order, ends first at a time: every end ends a note that's sounding, on the same
    // number. Before Stop, nothing may still sound at until; after Stop (sent at until, or at 0 for
    // now), nothing may sound at all.
    void VerifyNotesMatched(std::vector<Sent> sent, uint64_t until, bool stopped)
    {
        for (auto& message : sent)
        {
            if (message.Timestamp == 0)
            {
                message.Timestamp = until;
            }
        }

        std::stable_sort(sent.begin(), sent.end(), [](Sent const& a, Sent const& b)
        {
            if (a.Timestamp != b.Timestamp)
            {
                return a.Timestamp < b.Timestamp;
            }

            return IsNote(a, 0x8) && !IsNote(b, 0x8);
        });

        std::map<uint32_t, int32_t> open{};

        for (auto const& message : sent)
        {
            auto const key = message.Words[0] & 0x0F0F7F00u;

            if (message.Timestamp >= until)
            {
                break;
            }

            if (IsNote(message, 0x9))
            {
                ++open[key];
            }
            else if (IsNote(message, 0x8))
            {
                VERIFY_IS_TRUE(open[key] > 0);
                --open[key];
            }
        }

        if (!stopped)
        {
            for (auto const& [key, count] : open)
            {
                VERIFY_ARE_EQUAL(0, count);
            }

            return;
        }

        std::map<uint32_t, int32_t> all{};

        for (auto const& message : sent)
        {
            auto const key = message.Words[0] & 0x0F0F7F00u;
            all[key] += IsNote(message, 0x9) ? 1 : IsNote(message, 0x8) ? -1 : 0;
        }

        for (auto const& [key, count] : all)
        {
            VERIFY_IS_TRUE(count <= 0);
        }
    }

    // One track, its Effects switch on as every new track's is: notes 60 to 67 on each eighth note
    // of a looping bar.
    Sequence Eighths(int64_t noteLength)
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        Clip clip{};
        clip.Id = L"c-eighths";
        clip.Length = Bar;
        clip.Loop = true;

        for (uint8_t i = 0; i < 8; ++i)
        {
            clip.Notes.push_back(testdata::MakeNote(Eighth * i, noteLength, static_cast<uint8_t>(60 + i)));
        }

        Track track{};
        track.Id = L"t-keys";
        track.Name = L"Keys";
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Timeline.push_back(Placement{ clip.Id, 0, Bar * 16 });

        sequence.Clips = { clip };
        sequence.Tracks = { track };
        NormalizeSequence(sequence);
        return sequence;
    }

    // The note the bar of eighths has at a tick.
    uint32_t WrittenAt(int64_t tick)
    {
        return static_cast<uint32_t>(60 + (tick % Bar) / Eighth);
    }
}

void PerformanceEffectsTests::ButtonsAreHeldFromSeveralPlaces()
{
    EffectsHeld held{};

    VERIFY_IS_TRUE(held.Press(PerformanceEffect::Repeat8, EffectSource::Stage));
    VERIFY_IS_TRUE(held.Now().Time == TimeEffect::Repeat8);

    // The one pressed last plays; letting go of it goes back to the other.
    VERIFY_IS_TRUE(held.Press(PerformanceEffect::HalfTime, EffectSource::Remote));
    VERIFY_IS_TRUE(held.Now().Time == TimeEffect::HalfTime);
    VERIFY_IS_TRUE(held.Release(PerformanceEffect::HalfTime, EffectSource::Remote));
    VERIFY_IS_TRUE(held.Now().Time == TimeEffect::Repeat8);

    // Held from two places, it stays held until both let go.
    VERIFY_IS_FALSE(held.Press(PerformanceEffect::Repeat8, EffectSource::Remote));
    VERIFY_IS_FALSE(held.Release(PerformanceEffect::Repeat8, EffectSource::Stage));
    VERIFY_IS_TRUE(held.IsHeld(PerformanceEffect::Repeat8));
    VERIFY_IS_FALSE(held.IsHeldBy(PerformanceEffect::Repeat8, EffectSource::Stage));

    // Fill goes with a time effect.
    VERIFY_IS_TRUE(held.Press(PerformanceEffect::Fill, EffectSource::Latch));
    VERIFY_IS_TRUE((held.Now() == EffectsNow{ TimeEffect::Repeat8, true }));

    // Letting go of something not held changes nothing.
    VERIFY_IS_FALSE(held.Release(PerformanceEffect::Repeat16, EffectSource::Stage));

    VERIFY_IS_TRUE(held.ReleaseAll());
    VERIFY_IS_TRUE((held.Now() == EffectsNow{}));
}

void PerformanceEffectsTests::ASliceIsKeptAndPlayedAgain()
{
    auto const message = [](int64_t tick, RenderedKind kind, uint8_t number)
    {
        RenderedMessage m{};
        m.Tick = tick;
        m.Kind = kind;
        m.WordCount = 2;
        m.Words[0] = kind == RenderedKind::Other ? 0x40B00700u : (kind == RenderedKind::NoteOn ? 0x40900000u : 0x40800000u) | (static_cast<uint32_t>(number) << 8);
        m.Words[1] = 0x80000000u;
        return m;
    };

    // As a render gives them: each start with its end, in pieces.
    std::vector<RenderedMessage> const played{
        message(0, RenderedKind::NoteOn, 64),
        message(100, RenderedKind::NoteOn, 60),
        message(300, RenderedKind::NoteOn, 62),
        message(350, RenderedKind::NoteOff, 64),
        message(400, RenderedKind::NoteOff, 62),
        message(450, RenderedKind::Other, 0),
        message(600, RenderedKind::NoteOn, 65),
        message(700, RenderedKind::NoteOff, 60),
        message(900, RenderedKind::NoteOff, 65),
    };

    // Notes that started before the slice are left out; one that runs past it ends with it.
    auto const slice = CaptureRepeatSlice(played, 200, 680);
    VERIFY_ARE_EQUAL(size_t{ 5 }, slice.size());
    VERIFY_ARE_EQUAL(int64_t{ 100 }, slice[0].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 200 }, slice[1].Tick);
    VERIFY_IS_TRUE(slice[1].Kind == RenderedKind::NoteOff);
    VERIFY_ARE_EQUAL(int64_t{ 250 }, slice[2].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 400 }, slice[3].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, slice[4].Tick);
    VERIFY_ARE_EQUAL(uint32_t{ 65 }, (slice[4].Words[0] >> 8) & 0x7F);

    // Played again in pieces, it comes out as it does in one go, each start with its end.
    std::vector<RenderedMessage> whole{};
    ReplayRepeatSlice(slice, 480, 1000, 1000, 2000, whole);

    std::vector<RenderedMessage> pieces{};
    ReplayRepeatSlice(slice, 480, 1000, 1000, 1300, pieces);
    ReplayRepeatSlice(slice, 480, 1000, 1300, 1450, pieces);
    ReplayRepeatSlice(slice, 480, 1000, 1450, 2000, pieces);

    VERIFY_ARE_EQUAL(size_t{ 10 }, whole.size());
    VERIFY_ARE_EQUAL(whole.size(), pieces.size());

    auto const ticks = [](std::vector<RenderedMessage> messages)
    {
        std::vector<int64_t> result{};

        for (auto const& m : messages)
        {
            result.push_back(m.Tick);
        }

        std::sort(result.begin(), result.end());
        return result;
    };

    VERIFY_IS_TRUE(ticks(whole) == ticks(pieces));
    VERIFY_IS_TRUE((ticks(whole) == std::vector<int64_t>{ 1100, 1200, 1250, 1400, 1480, 1580, 1680, 1730, 1880, 1960 }));

    // Half time: back to back ranges take back to back source ranges.
    auto const first = HalfTimeSource(1000, 1000, 1003);
    auto const second = HalfTimeSource(1000, 1003, 1010);
    VERIFY_ARE_EQUAL(int64_t{ 1000 }, first.first);
    VERIFY_ARE_EQUAL(first.second, second.first);
    VERIFY_ARE_EQUAL(int64_t{ 1005 }, second.second);
    VERIFY_ARE_EQUAL(int64_t{ 1004 }, HalfTimeTick(1000, 1002));
}

void PerformanceEffectsTests::RepeatPlaysTheLastSliceAndEveryNoteEnds()
{
    auto const sequence = Eighths(Eighth * 3 / 4);

    Fixture f{};
    auto const tap = std::make_shared<PerformanceTap>();
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.SetPerformanceTap(tap);
    f.Engine.Play(0);

    // Held a little into bar 2: it starts at the next eighth note, and plays the eighth before it.
    RunUntil(f, At(Bar + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::Repeat8, false });

    // Let go a little into bar 3: the music carries on where it is, from the next sixteenth note.
    RunUntil(f, At(Bar * 2 + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{});

    // Repeat 1/16 held part way through a note cuts it there, and repeats its first sixteenth.
    RunUntil(f, At(Bar * 3 + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::Repeat16, false });

    RunUntil(f, At(Bar * 4 + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{});
    RunUntil(f, At(Bar * 5 + 400) + 100000);

    auto const sent = f.Output.All();

    VERIFY_ARE_EQUAL(WrittenAt(Bar), NoteAt(sent, At(Bar)));

    for (auto tick = Bar + Eighth; tick < Bar * 2 + Eighth / 2; tick += Eighth)
    {
        VERIFY_ARE_EQUAL(uint32_t{ 60 }, NoteAt(sent, At(tick)));
    }

    VERIFY_ARE_EQUAL(WrittenAt(Bar * 2 + Eighth), NoteAt(sent, At(Bar * 2 + Eighth)));

    for (auto tick = Bar * 3 + Eighth / 2; tick <= Bar * 4; tick += Eighth / 2)
    {
        VERIFY_ARE_EQUAL(uint32_t{ 60 }, NoteAt(sent, At(tick)));
    }

    VERIFY_ARE_EQUAL(WrittenAt(Bar * 4 + Eighth * 2), NoteAt(sent, At(Bar * 4 + Eighth * 2)));

    // The written note in bar 4 was cut where the repeat took over.
    auto const cut = std::find_if(sent.begin(), sent.end(), [](Sent const& message)
    {
        return IsNote(message, 0x8) && NoteNumber(message) == 60 && message.Timestamp == At(Bar * 3 + Eighth / 2);
    });
    VERIFY_IS_TRUE(cut != sent.end());

    VerifyNotesMatched(sent, At(Bar * 5 + 400), false);

    // Held again and stopped part way through a repeated note: Stop ends it.
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::Repeat4, false });
    RunUntil(f, f.Now + 700000);
    auto const stoppedAt = f.Now;
    f.Engine.Stop();
    VerifyNotesMatched(f.Output.All(), stoppedAt, true);

    // Recorded as heard: the marker where it started, and the repeated note.
    std::vector<PerformanceEvent> markers{};
    auto heardAgain = false;

    for (auto& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Marker && event.Marker == PerformanceMarkerKind::Effect)
        {
            markers.push_back(std::move(event));
        }
        else if (event.Kind == PerformanceEventKind::Message && event.Timestamp == At(Bar + Eighth * 2) &&
            (event.Words[0] >> 20 & 0x0F) == 0x9 && (event.Words[0] >> 8 & 0x7F) == 60)
        {
            heardAgain = true;
        }
    }

    VERIFY_IS_TRUE(heardAgain);
    VERIFY_ARE_EQUAL(size_t{ 3 }, markers.size());
    VERIFY_ARE_EQUAL(static_cast<int32_t>(PerformanceEffect::Repeat8), markers[0].Amount);
    VERIFY_ARE_EQUAL(At(Bar + Eighth), markers[0].Timestamp);
    VERIFY_ARE_EQUAL(static_cast<int32_t>(PerformanceEffect::Repeat16), markers[1].Amount);
}

void PerformanceEffectsTests::HalfTimePlaysAtHalfSpeedAndEveryNoteEnds()
{
    // Notes longer than an eighth, so one is sounding when half time starts.
    auto const sequence = Eighths(Eighth + Eighth / 4);

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.Play(0);

    RunUntil(f, At(Bar + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::HalfTime, false });

    RunUntil(f, At(Bar * 3 + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{});
    RunUntil(f, At(Bar * 4));

    auto const sent = f.Output.All();

    // From the next beat, the music from there at half speed: each eighth note takes a quarter.
    constexpr int64_t anchor = Bar + Beat;
    constexpr int64_t release = Bar * 3 + Eighth / 2;

    for (int64_t j = 0; anchor + Beat * j < release; ++j)
    {
        VERIFY_ARE_EQUAL(WrittenAt(anchor + Eighth * j), NoteAt(sent, At(anchor + Beat * j)));
    }

    // Each note lasts twice as long.
    auto const firstEnd = std::find_if(sent.begin(), sent.end(), [&](Sent const& message)
    {
        return IsNote(message, 0x8) && NoteNumber(message) == WrittenAt(anchor) && message.Timestamp > At(anchor);
    });
    VERIFY_IS_TRUE(firstEnd != sent.end());
    VERIFY_ARE_EQUAL(At(anchor + (Eighth + Eighth / 4) * 2), firstEnd->Timestamp);

    // The note sounding where it started ended there.
    auto const cut = std::find_if(sent.begin(), sent.end(), [&](Sent const& message)
    {
        return IsNote(message, 0x8) && NoteNumber(message) == WrittenAt(anchor - Eighth) && message.Timestamp == At(anchor);
    });
    VERIFY_IS_TRUE(cut != sent.end());

    // Let go, the music is where it would have been.
    VERIFY_ARE_EQUAL(WrittenAt(Bar * 3 + Eighth), NoteAt(sent, At(Bar * 3 + Eighth)));

    auto const stoppedAt = f.Now;
    f.Engine.Stop();
    VerifyNotesMatched(f.Output.All(), stoppedAt, true);
}

void PerformanceEffectsTests::FillPlaysTheFillSteps()
{
    constexpr uint8_t Kick = 36;
    constexpr uint8_t Snare = 38;

    Clip clip{};
    clip.Id = L"c-drums";
    clip.Kind = ClipKind::Pattern;
    clip.Length = Bar;
    clip.Loop = true;
    clip.Pattern = MakeDrumPattern();

    for (size_t lane = 0; lane < clip.Pattern->Lanes.size(); ++lane)
    {
        clip.Pattern->Lanes[lane].Id = L"lane" + std::to_wstring(lane);
    }

    SetStepOn(clip.Pattern->Lanes[0], 0, true, Kick)->Condition = StepCondition::Fill;
    SetStepOn(clip.Pattern->Lanes[1], 0, true, Snare)->Condition = StepCondition::NotFill;

    // The same pattern a semitone up, on a track with Effects off: it plays as written.
    constexpr uint8_t OtherKick = Kick + 1;
    constexpr uint8_t OtherSnare = Snare + 1;
    auto other = clip;
    other.Id = L"c-drums-other";
    FindStep(other.Pattern->Lanes[0], 0)->Note = OtherKick;
    FindStep(other.Pattern->Lanes[1], 0)->Note = OtherSnare;
    other.Pattern->Lanes[0].Note = OtherKick;
    other.Pattern->Lanes[1].Note = OtherSnare;

    // Fill follows a track's Effects switch, whatever its T.
    Track track{};
    track.Id = L"t-drums";
    track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
    track.Timeline.push_back(Placement{ clip.Id, 0, Bar * 8 });

    Track straight = track;
    straight.Id = L"t-straight";
    straight.Effects = false;
    straight.Transpose = true;
    straight.Timeline = { Placement{ other.Id, 0, Bar * 8 } };

    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
    sequence.Clips = { clip, other };
    sequence.Tracks = { track, straight };
    NormalizeSequence(sequence);

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));

    // Held before Play, it's there from the start.
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::None, true });
    f.Engine.Play(0);
    RunUntil(f, At(Bar + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{});
    RunUntil(f, At(Bar * 3));
    f.Engine.Stop();

    auto const sent = f.Output.All();
    auto const played = [&sent](int64_t tick, uint8_t number)
    {
        return std::any_of(sent.begin(), sent.end(), [&](Sent const& message)
        {
            return IsNote(message, 0x9) && NoteNumber(message) == number && message.Timestamp == At(tick);
        });
    };

    VERIFY_IS_TRUE(played(0, Kick));
    VERIFY_IS_FALSE(played(0, Snare));
    VERIFY_IS_TRUE(played(Bar, Kick));
    VERIFY_IS_FALSE(played(Bar, Snare));

    // Let go, the second pass of the cycle plays as written.
    VERIFY_IS_TRUE(played(Bar * 2, Snare));
    VERIFY_IS_FALSE(played(Bar * 2, Kick));

    // The track with Effects off never filled.
    VERIFY_IS_TRUE(played(0, OtherSnare));
    VERIFY_IS_FALSE(played(0, OtherKick));
    VERIFY_IS_TRUE(played(Bar, OtherSnare));
}

void PerformanceEffectsTests::OnlyTracksWithEffectsOnRepeat()
{
    // Keys: Effects on, T off. Bass: Effects off, T on. Pads: Effects on, T on.
    auto sequence = Eighths(Eighth * 3 / 4);
    sequence.Tracks[0].Transpose = false;

    auto bassClip = sequence.Clips[0];
    bassClip.Id = L"c-bass";

    for (auto& note : bassClip.Notes)
    {
        note.Number = static_cast<uint8_t>(note.Number - 24);
    }

    auto padsClip = sequence.Clips[0];
    padsClip.Id = L"c-pads";

    for (auto& note : padsClip.Notes)
    {
        note.Number = static_cast<uint8_t>(note.Number + 24);
    }

    auto bass = sequence.Tracks[0];
    bass.Id = L"t-bass";
    bass.Effects = false;
    bass.Transpose = true;
    bass.Timeline = { Placement{ bassClip.Id, 0, Bar * 16 } };

    auto pads = sequence.Tracks[0];
    pads.Id = L"t-pads";
    pads.Transpose = true;
    pads.Timeline = { Placement{ padsClip.Id, 0, Bar * 16 } };

    sequence.Clips.push_back(bassClip);
    sequence.Clips.push_back(padsClip);
    sequence.Tracks.push_back(bass);
    sequence.Tracks.push_back(pads);
    NormalizeSequence(sequence);

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.Play(0);

    RunUntil(f, At(Bar + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::Repeat8, false });
    RunUntil(f, At(Bar * 2 + 100));
    f.Engine.SetPerformanceEffects(EffectsNow{});
    RunUntil(f, At(Bar * 3 + 400) + 100000);

    auto const sent = f.Output.All();
    auto const played = [&sent](int64_t tick, uint32_t number)
    {
        return std::any_of(sent.begin(), sent.end(), [&](Sent const& message)
        {
            return IsNote(message, 0x9) && NoteNumber(message) == number && message.Timestamp == At(tick);
        });
    };

    for (auto tick = Bar + Eighth; tick <= Bar * 2; tick += Eighth)
    {
        // Keys and pads repeat the eighth before; bass plays straight through.
        VERIFY_IS_TRUE(played(tick, 60));
        VERIFY_IS_TRUE(played(tick, 84));
        VERIFY_IS_TRUE(played(tick, WrittenAt(tick) - 24));
    }

    VerifyNotesMatched(sent, At(Bar * 3 + 400), false);

    // With its switch turned off while playing, a track doesn't repeat; the others still do.
    sequence.Tracks[0].Effects = false;
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.SetPerformanceEffects(EffectsNow{ TimeEffect::Repeat8, false });
    auto const heldAt = f.Now;
    RunUntil(f, heldAt + 1000000);
    auto const stoppedAt = f.Now;
    f.Engine.Stop();

    auto const after = f.Output.All();
    auto repeatedKeys = 0;
    auto repeatedPads = 0;

    for (auto const& message : after)
    {
        if (IsNote(message, 0x9) && message.Timestamp > heldAt + 300000 && message.Timestamp < stoppedAt)
        {
            auto const tick = static_cast<int64_t>(std::llround(static_cast<double>(message.Timestamp - MusicStartsAt) * TicksPerQuarterNote / 500000.0));
            auto const number = NoteNumber(message);

            repeatedKeys += number < 72 && number >= 60 && number != WrittenAt(tick) ? 1 : 0;
            repeatedPads += number >= 84 && number != WrittenAt(tick) + 24 ? 1 : 0;
        }
    }

    VERIFY_ARE_EQUAL(0, repeatedKeys);
    VERIFY_IS_TRUE(repeatedPads > 0);
    VerifyNotesMatched(after, stoppedAt, true);
}

void PerformanceEffectsTests::TheEffectsSwitchIsSavedOnlyWhenOff()
{
    auto sequence = Eighths(Eighth);
    auto second = sequence.Tracks[0];
    second.Id = L"t-second";
    second.Effects = false;
    sequence.Tracks.push_back(second);

    // A performance state keeps it, as it keeps T and I.
    sequence.States.push_back(CapturePerformanceState(sequence, 0, L"st-one", L"One"));
    NormalizeSequence(sequence);

    auto const text = WriteSequenceJson(sequence);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_IS_TRUE(read.Tracks[0].Effects);
    VERIFY_IS_FALSE(read.Tracks[1].Effects);
    VERIFY_ARE_EQUAL(size_t{ 1 }, read.States.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, read.States[0].Tracks.size());
    VERIFY_IS_TRUE(read.States[0].Tracks[0].Effects);
    VERIFY_IS_FALSE(read.States[0].Tracks[1].Effects);

    // Written only when off, so a file from before the switch reads with it on.
    auto const plain = WriteSequenceJson(Eighths(Eighth));
    VERIFY_IS_TRUE(plain.find(L"\"effects\"") == std::wstring::npos);

    // Recalling the state puts it back.
    read.Tracks[1].Effects = true;
    std::vector<StateSend> sends{};
    VERIFY_IS_TRUE(ApplyPerformanceStateTracks(read.Tracks, read.States[0], sends));
    VERIFY_IS_FALSE(read.Tracks[1].Effects);
}

void PerformanceEffectsTests::RemoteNotesHoldTheEffects()
{
    // Note 103 on, on the sequence's channel, holds Repeat 1/4.
    uint32_t const on = 0x209F6764u;
    auto command = ParseRemoteMessage(&on, 1);
    VERIFY_IS_TRUE(command.has_value());
    VERIFY_IS_TRUE(command->Action == RemoteAction::Effect);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, command->Effect);
    VERIFY_IS_TRUE(command->On);

    // Note 105 off, and note 107 on at velocity 0, let go.
    uint32_t const off = 0x208F6900u;
    command = ParseRemoteMessage(&off, 1);
    VERIFY_IS_TRUE(command.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, command->Effect);
    VERIFY_IS_FALSE(command->On);

    uint32_t const silent = 0x209F6B00u;
    command = ParseRemoteMessage(&silent, 1);
    VERIFY_IS_TRUE(command.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, command->Effect);
    VERIFY_IS_FALSE(command->On);

    // A MIDI 2.0 note on works too.
    uint32_t const wide[2]{ 0x409F6800u, 0x80000000u };
    command = ParseRemoteMessage(wide, 2);
    VERIFY_IS_TRUE(command.has_value() && command->Action == RemoteAction::Effect && command->Effect == 1 && command->On);

    // Other note offs still do nothing: not on a track's channel, and not for the transport.
    uint32_t const trackOff = 0x20801400u;
    VERIFY_IS_FALSE(ParseRemoteMessage(&trackOff, 1).has_value());

    uint32_t const playOff = 0x208F6000u;
    VERIFY_IS_FALSE(ParseRemoteMessage(&playOff, 1).has_value());

    // A held effect lights its note.
    RemoteState before{};
    auto now = before;
    now.Effects[1] = true;
    auto const feedback = RemoteFeedback(&before, now);
    VERIFY_ARE_EQUAL(size_t{ 1 }, feedback.size());
    VERIFY_ARE_EQUAL(uint32_t{ 0x209F687Fu }, feedback[0]);
}
