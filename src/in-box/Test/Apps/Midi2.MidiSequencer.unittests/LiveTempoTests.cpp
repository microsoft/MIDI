// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveTempoTests.h"

#include "LiveTempo.h"
#include "PlaybackEngine.h"
#include "SequenceTestData.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <tuple>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // The fake clock counts microseconds: at 120 BPM a quarter note is 500,000.
    constexpr uint64_t PlayPressedAt = 1000000;
    constexpr uint64_t MusicStartsAt = PlayPressedAt + 20000;

    uint64_t At(int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(tick) * 500000.0 / TicksPerQuarterNote));
    }

    // When a tick plays with a tempo map, from the same start.
    uint64_t AtWith(std::vector<TempoPoint> const& points, int64_t tick)
    {
        return MusicStartsAt + static_cast<uint64_t>(std::llround(TempoMap{ points }.SecondsAtTick(tick) * 1000000.0));
    }

    bool Near(uint64_t expected, uint64_t actual, uint64_t slack = 1)
    {
        return (expected > actual ? expected - actual : actual - expected) <= slack;
    }

    bool Near(double expected, double actual)
    {
        return std::abs(expected - actual) < 0.01;
    }

    struct Sent
    {
        std::wstring Endpoint{};
        uint64_t Timestamp{ 0 };
        uint32_t Word0{ 0 };
    };

    class Recorder final : public IEngineOutput
    {
    public:
        void Send(EndpointRef const& endpoint, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept override
        {
            try
            {
                if (wordCount > 0)
                {
                    std::scoped_lock guard{ m_lock };
                    m_sent.push_back(Sent{ endpoint.Name, timestamp, words[0] });
                }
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

    bool IsNote(Sent const& message, uint32_t status) noexcept
    {
        return (message.Word0 >> 28) == 0x4 && ((message.Word0 >> 20) & 0x0F) == status;
    }

    uint32_t NoteNumber(Sent const& message) noexcept
    {
        return (message.Word0 >> 8) & 0x7F;
    }

    // Every note started was ended, on the same number, as often as it was started, and no end
    // came before its start.
    void VerifyEveryNoteEnded(std::vector<Sent> const& sent)
    {
        std::map<uint32_t, std::vector<uint64_t>> open{};

        for (auto const& message : sent)
        {
            auto const key = message.Word0 & 0x0F0F7F00u;

            if (IsNote(message, 0x9))
            {
                open[key].push_back(message.Timestamp);
            }
            else if (IsNote(message, 0x8) && !open[key].empty())
            {
                // A timestamp of 0 is now, as Stop sends them.
                VERIFY_IS_TRUE(message.Timestamp == 0 || message.Timestamp > open[key].front());
                open[key].erase(open[key].begin());
            }
        }

        for (auto const& [key, starts] : open)
        {
            VERIFY_IS_TRUE(starts.empty());
        }
    }

    std::vector<uint64_t> Pulses(std::vector<Sent> const& sent)
    {
        std::vector<uint64_t> pulses{};

        for (auto const& message : sent)
        {
            if (message.Endpoint == L"Clock" && message.Word0 == 0x10F80000u)
            {
                pulses.push_back(message.Timestamp);
            }
        }

        std::sort(pulses.begin(), pulses.end());
        return pulses;
    }

    // One track: a note on every beat for some bars, and one long note under the first three.
    Sequence Beats(int64_t bars)
    {
        Clip clip{};
        clip.Id = L"c-beats";
        clip.Length = Bar * bars;
        clip.Notes.push_back(testdata::MakeNote(0, Bar * 3, 48));

        for (int64_t beat = 0; beat < bars * 4; ++beat)
        {
            clip.Notes.push_back(testdata::MakeNote(beat * Beat, Beat / 2, static_cast<uint8_t>(60 + beat % 4)));
        }

        Track track{};
        track.Id = L"t-keys";
        track.Name = L"Keys";
        track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        track.Timeline = { Placement{ clip.Id, 0, 0 } };

        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
        sequence.Clips = { clip };
        sequence.Tracks = { track };
        NormalizeSequence(sequence);
        return sequence;
    }

    EngineSettings WithClock()
    {
        ClockOutput clock{};
        clock.Endpoint = EndpointRef{ L"Clock", L"" };
        clock.SendTempo = true;

        EngineSettings settings{};
        settings.ClockOutputs = { clock };
        return settings;
    }
}

// ---------------------------------------------------------------- the arithmetic

void LiveTempoTests::ARampReplacesTheSongsTempoAndHolds()
{
    std::vector<TempoPoint> const song{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Bar * 2 + Bar / 2, 100.0, false } };

    // No live tempo: the song's map as it is.
    VERIFY_IS_TRUE(LiveTempoMap(song, LiveTempo{}, 0, 0) == song);

    LiveTempo live{};
    AddLiveTempoRamp(live, Bar, Bar * 2, 120.0, 240.0);

    auto const map = LiveTempoMap(song, live, 0, 0);
    VERIFY_ARE_EQUAL(size_t{ 4 }, map.size());
    VERIFY_IS_TRUE((TempoPoint{ Bar, 120.0, true }) == map[1]);
    VERIFY_IS_TRUE((TempoPoint{ Bar * 2, 240.0, false }) == map[2]);

    // The song's own change after it is covered by the tempo the ramp ended on.
    TempoMap const tempo{ map };
    VERIFY_IS_TRUE(Near(180.0, tempo.BeatsPerMinuteAtTick(Bar + Bar / 2)));
    VERIFY_IS_TRUE(Near(240.0, tempo.BeatsPerMinuteAtTick(Bar * 3)));

    // Before the ramp, the time is the song's.
    VERIFY_IS_TRUE(std::abs(TempoMap{ song }.SecondsAtTick(Bar) - tempo.SecondsAtTick(Bar)) < 1e-12);
}

void LiveTempoTests::AChangeOfScaleInsideASongRampLeavesWhatCameBefore()
{
    std::vector<TempoPoint> const song{ TempoPoint{ 0, 120.0, true }, TempoPoint{ Bar, 240.0, false } };

    LiveTempo live{};
    SetLiveTempoScale(live, Bar / 2, TempoScale::Double);
    VERIFY_IS_TRUE(TempoScale::Double == LiveTempoScaleWanted(live));
    VERIFY_IS_TRUE(TempoScale::Normal == LiveTempoScaleAt(live, Bar / 2 - 1));

    auto const map = LiveTempoMap(song, live, 0, 0);
    TempoMap const tempo{ map };
    TempoMap const plain{ song };

    // The song's ramp runs as before up to the change, then doubled from there.
    VERIFY_IS_TRUE(std::abs(plain.SecondsAtTick(Bar / 2 - 20) - tempo.SecondsAtTick(Bar / 2 - 20)) < 1e-9);
    VERIFY_IS_TRUE(Near(360.0, tempo.BeatsPerMinuteAtTick(Bar / 2)));
    VERIFY_IS_TRUE(Near(420.0, tempo.BeatsPerMinuteAtTick(Bar * 3 / 4)));
    VERIFY_IS_TRUE(Near(480.0, tempo.BeatsPerMinuteAtTick(Bar)));

    // Asking for the scale already playing changes nothing.
    SetLiveTempoScale(live, Bar, TempoScale::Double);
    VERIFY_ARE_EQUAL(size_t{ 1 }, live.ScaleChanges.size());
}

void LiveTempoTests::ARampCarriesOnAfterTheLoopGoesRound()
{
    std::vector<TempoPoint> const song{ TempoPoint{ 0, 120.0, false } };

    LiveTempo live{};
    AddLiveTempoRamp(live, Bar, Bar * 5, 120.0, 240.0);

    // A two-bar loop went round once: tick 0 is unwrapped bar 3, a quarter of the way into the ramp.
    TempoMap const tempo{ LiveTempoMap(song, live, 0, Bar * 2) };
    VERIFY_IS_TRUE(Near(150.0, tempo.BeatsPerMinuteAtTick(0)));
    VERIFY_IS_TRUE(Near(180.0, tempo.BeatsPerMinuteAtTick(Bar)));
    VERIFY_IS_TRUE(Near(240.0, tempo.BeatsPerMinuteAtTick(Bar * 3)));
    VERIFY_IS_TRUE(Near(240.0, tempo.BeatsPerMinuteAtTick(Bar * 4)));
}

void LiveTempoTests::AJumpAndBackToSongTempoKeepWhereTheRampGot()
{
    LiveTempo live{};
    AddLiveTempoRamp(live, Bar, Bar * 2, 120.0, 240.0);
    SetLiveTempoScale(live, Bar * 3, TempoScale::Half);

    // Halfway through the ramp, playback jumps to the top: the ramp carries on from there.
    ShiftLiveTempo(live, Bar + Bar / 2, 0);
    VERIFY_IS_TRUE(Near(180.0, LiveBaseTempoAt(live, 0).value_or(0)));
    VERIFY_IS_TRUE(Near(210.0, LiveBaseTempoAt(live, Bar / 4).value_or(0)));
    VERIFY_IS_TRUE(Near(240.0, LiveBaseTempoAt(live, Bar).value_or(0)));
    VERIFY_IS_TRUE(TempoScale::Half == LiveTempoScaleAt(live, Bar * 3 / 2));
    VERIFY_IS_TRUE(TempoScale::Normal == LiveTempoScaleAt(live, Bar * 3 / 2 - 1));

    // Back to the song's tempo part way through: up to there, the ramp; from there, the song.
    ReturnToSongTempo(live, Bar / 4);
    VERIFY_IS_TRUE(Near(209.0, std::floor(LiveBaseTempoAt(live, Bar / 4 - 1).value_or(0))));
    VERIFY_IS_FALSE(LiveBaseTempoAt(live, Bar / 4).has_value());
    VERIFY_IS_FALSE(HasLiveTempoFrom(live, Bar / 4));
    VERIFY_IS_FALSE(LastLiveTempoTarget(live).has_value());

    TempoMap const tempo{ LiveTempoMap({ TempoPoint{ 0, 120.0, false } }, live, 0, 0) };
    VERIFY_IS_TRUE(tempo.BeatsPerMinuteAtTick(Bar / 4 - 1) > 209.0);
    VERIFY_IS_TRUE(Near(120.0, tempo.BeatsPerMinuteAtTick(Bar / 4)));

    // Stop: the song's tempo, and the scale last asked for.
    ClearLiveTempo(live);
    VERIFY_IS_TRUE(live.Points.empty());
    VERIFY_IS_TRUE(TempoScale::Half == live.BaseScale);
}

void LiveTempoTests::WritingARampReplacesThePointsInsideIt()
{
    std::vector<TempoPoint> tempo{ TempoPoint{ 0, 120.0, false }, TempoPoint{ 5000, 90.0, false }, TempoPoint{ 20000, 100.0, false } };
    WriteTempoRamp(tempo, Bar, Bar * 3, 120.0, 150.0);

    std::vector<TempoPoint> const expected{
        TempoPoint{ 0, 120.0, false },
        TempoPoint{ Bar, 120.0, true },
        TempoPoint{ Bar * 3, 150.0, false },
        TempoPoint{ 20000, 100.0, false } };

    VERIFY_IS_TRUE(expected == tempo);

    // A ramp to the tempo already there is a plain change, and tempos stay in range.
    WriteTempoRamp(tempo, 0, Bar, 2000.0, 2000.0);
    VERIFY_IS_TRUE((TempoPoint{ 0, MaximumBeatsPerMinute, false }) == tempo.front());
}

void LiveTempoTests::RampLengthCountsBarsInTheMeter()
{
    std::vector<MeterChange> const meter{ MeterChange{ 0, 4, 4 }, MeterChange{ Bar * 2, 3, 4 } };

    // From bar 2: bar 2 in 4/4, then bar 3 in 3/4.
    VERIFY_ARE_EQUAL(Bar + Beat * 3, TempoRampLength(meter, Bar, 2));

    // Part way into a bar, to the bar line that many bars on.
    VERIFY_ARE_EQUAL(Bar * 2 + Beat * 3 - (Bar + 160), TempoRampLength(meter, Bar + 160, 2));

    // Kept from 1 to 64 bars.
    VERIFY_ARE_EQUAL(Bar, TempoRampLength({}, 0, 0));
    VERIFY_ARE_EQUAL(Bar * 64, TempoRampLength({}, 0, 500));
}

// ---------------------------------------------------------------- the engine

void LiveTempoTests::DoubleTempoStartsAtTheNextBeatAndTheClockFollows()
{
    Fixture f{};
    f.Engine.SetSettings(WithClock());
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));
    f.Engine.Play(0);

    RunUntil(f, MusicStartsAt + 100000);
    f.Engine.SetTempoScale(TempoScale::Double);
    VERIFY_IS_TRUE(TempoScale::Double == f.Engine.LiveTempoState().Scale);

    std::vector<TempoPoint> const heard{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Beat, 240.0, false } };
    RunUntil(f, AtWith(heard, Bar * 2));
    VERIFY_IS_TRUE(Near(240.0, f.Engine.LiveTempoState().BeatsPerMinute));

    auto const sent = f.Output.All();

    // 24 pulses a quarter note: at 120 BPM to the second beat, then twice as fast.
    auto const pulses = Pulses(sent);
    VERIFY_IS_TRUE(pulses.size() > 100);

    for (size_t pulse = 0; pulse < pulses.size(); ++pulse)
    {
        VERIFY_IS_TRUE(Near(AtWith(heard, static_cast<int64_t>(pulse) * TicksPerQuarterNote / 24), pulses[pulse]));
    }

    // A MIDI 2.0 Set Tempo message goes just ahead of the first pulse at the new tempo.
    VERIFY_IS_TRUE(std::any_of(sent.begin(), sent.end(), [](Sent const& message)
    {
        return message.Endpoint == L"Clock" && (message.Word0 >> 28) == 0xD && message.Timestamp == At(Beat) - 1;
    }));

    // The notes keep to the beat at the new tempo.
    VERIFY_IS_TRUE(std::any_of(sent.begin(), sent.end(), [&heard](Sent const& message)
    {
        return IsNote(message, 0x9) && NoteNumber(message) == 62 && Near(AtWith(heard, Beat * 2), message.Timestamp);
    }));

    // Stop ends it all, and Double tempo stays on for the next Play.
    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());

    auto const stopped = f.Engine.LiveTempoState();
    VERIFY_IS_TRUE(TempoScale::Double == stopped.Scale);
    VERIFY_IS_TRUE(Near(240.0, stopped.BeatsPerMinute));

    f.Engine.SetTempoScale(TempoScale::Normal);
    VERIFY_IS_TRUE(Near(120.0, f.Engine.LiveTempoState().BeatsPerMinute));
}

void LiveTempoTests::TempoToRampsFromTheNextBarAndHolds()
{
    Fixture f{};
    f.Engine.SetSettings(WithClock());
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(8)));

    // Nothing to ramp while stopped.
    VERIFY_IS_FALSE(f.Engine.RampTempo(240.0, 2));

    f.Engine.Play(0);
    RunUntil(f, MusicStartsAt + 100000);

    auto const plan = f.Engine.PlanTempoRamp(2);
    VERIFY_IS_TRUE(plan.has_value());
    VERIFY_ARE_EQUAL(Bar, plan->StartTick);
    VERIFY_ARE_EQUAL(Bar * 3, plan->EndTick);
    VERIFY_IS_TRUE(Near(120.0, plan->FromBeatsPerMinute));

    VERIFY_IS_TRUE(f.Engine.RampTempo(240.0, 2));

    auto state = f.Engine.LiveTempoState();
    VERIFY_IS_TRUE(state.Live);
    VERIFY_IS_TRUE(state.Ramping);
    VERIFY_IS_TRUE(Near(240.0, state.TargetBeatsPerMinute));
    VERIFY_IS_TRUE(Near(120.0, state.BeatsPerMinute));

    std::vector<TempoPoint> heard{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Bar, 120.0, true }, TempoPoint{ Bar * 3, 240.0, false } };
    RunUntil(f, AtWith(heard, Bar * 5));

    state = f.Engine.LiveTempoState();
    VERIFY_IS_TRUE(state.Live);
    VERIFY_IS_FALSE(state.Ramping);
    VERIFY_IS_TRUE(Near(240.0, state.BeatsPerMinute));

    // Back to the song's tempo at the next bar line.
    VERIFY_IS_TRUE(f.Engine.ReturnToSongTempo());
    heard.push_back(TempoPoint{ Bar * 6, 120.0, false });
    RunUntil(f, AtWith(heard, Bar * 7));

    state = f.Engine.LiveTempoState();
    VERIFY_IS_FALSE(state.Live);
    VERIFY_IS_TRUE(Near(120.0, state.BeatsPerMinute));

    auto const pulses = Pulses(f.Output.All());

    for (size_t pulse = 0; pulse < pulses.size(); ++pulse)
    {
        VERIFY_IS_TRUE(Near(AtWith(heard, static_cast<int64_t>(pulse) * TicksPerQuarterNote / 24), pulses[pulse]));
    }

    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());
    VERIFY_IS_TRUE(Near(120.0, f.Engine.LiveTempoState().BeatsPerMinute));
}

void LiveTempoTests::ARecordedPerformanceKeepsTheTempoAsPlayed()
{
    Fixture f{};
    auto const tap = std::make_shared<PerformanceTap>();
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));
    f.Engine.SetPerformanceTap(tap);
    f.Engine.Play(0);

    // Double tempo from the second beat, then back down to 120 as heard over bar 2.
    RunUntil(f, MusicStartsAt + 100000);
    f.Engine.SetTempoScale(TempoScale::Double);
    RunUntil(f, At(Beat) + 100000);
    VERIFY_IS_TRUE(f.Engine.RampTempo(120.0, 1));

    std::vector<TempoPoint> const heard{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Beat, 240.0, false }, TempoPoint{ Bar, 240.0, true }, TempoPoint{ Bar * 2, 120.0, false } };
    RunUntil(f, AtWith(heard, Bar * 3));
    f.Engine.Stop();

    std::vector<PerformanceEvent> tempos{};

    for (auto& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Tempo)
        {
            tempos.push_back(std::move(event));
        }
    }

    VERIFY_IS_TRUE(tempos.size() > 10);
    VERIFY_IS_TRUE(Near(120.0, tempos.front().BeatsPerMinute));

    auto const doubled = std::find_if(tempos.begin(), tempos.end(), [](PerformanceEvent const& event) { return Near(240.0, event.BeatsPerMinute); });
    VERIFY_IS_TRUE(doubled != tempos.end());
    VERIFY_IS_TRUE(Near(At(Beat), doubled->Timestamp));

    // Steps down through the ramp, each slower than the one before, and 120 at its end.
    size_t steps{ 0 };

    for (size_t i = 1; i < tempos.size(); ++i)
    {
        if (tempos[i].Timestamp > AtWith(heard, Bar) && tempos[i].Timestamp < AtWith(heard, Bar * 2))
        {
            VERIFY_IS_TRUE(tempos[i].BeatsPerMinute < tempos[i - 1].BeatsPerMinute);
            ++steps;
        }
    }

    VERIFY_IS_TRUE(steps >= 10);
    VERIFY_IS_TRUE(Near(120.0, tempos.back().BeatsPerMinute));
    VERIFY_IS_TRUE(Near(AtWith(heard, Bar * 2), tempos.back().Timestamp));
}

void LiveTempoTests::ARampGoesRoundTheLoopAndNoNoteIsLeftOn()
{
    auto settings = WithClock();
    settings.LoopEnabled = true;
    settings.LoopStart = 0;
    settings.LoopEnd = Bar * 2;

    Fixture f{};
    f.Engine.SetSettings(settings);
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(2)));
    f.Engine.Play(0);

    // Down to 60 over four bars, from bar 2: the loop goes round twice on the way.
    RunUntil(f, MusicStartsAt + 100000);
    VERIFY_IS_TRUE(f.Engine.RampTempo(60.0, 4));
    RunUntil(f, MusicStartsAt + 20000000);

    auto const state = f.Engine.LiveTempoState();
    VERIFY_IS_FALSE(state.Ramping);
    VERIFY_IS_TRUE(Near(60.0, state.BeatsPerMinute));
    VERIFY_IS_TRUE(f.Engine.Counters().LoopPasses >= 3);

    // At 60 BPM a pulse is 1/24 of a second apart.
    auto const pulses = Pulses(f.Output.All());
    VERIFY_IS_TRUE(pulses.size() > 10);

    for (size_t i = pulses.size() - 6; i + 1 < pulses.size(); ++i)
    {
        VERIFY_IS_TRUE(Near(uint64_t{ 41667 }, pulses[i + 1] - pulses[i], 2));
    }

    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());
}

void LiveTempoTests::ASceneThenCountsBarsAtDoubleTempo()
{
    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

    for (size_t i = 0; i < 2; ++i)
    {
        Scene scene{};
        scene.Id = L"s" + std::to_wstring(i);
        sequence.Scenes.push_back(scene);
    }

    sequence.Scenes[0].Then.Action = SceneThenAction::Next;
    sequence.Scenes[0].Then.Bars = 2;

    Clip verse{};
    verse.Id = L"c-verse";
    verse.Length = Bar;
    verse.Loop = true;
    verse.Notes = { testdata::MakeNote(0, Beat * 2, 60) };

    Clip chorus = verse;
    chorus.Id = L"c-chorus";
    chorus.Notes = { testdata::MakeNote(0, Beat * 2, 64) };

    Track track{};
    track.Id = L"t-keys";
    track.Name = L"Keys";
    track.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
    track.Slots = { L"c-verse", L"c-chorus" };

    sequence.Clips = { verse, chorus };
    sequence.Tracks = { track };
    NormalizeSequence(sequence);

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));

    // Double tempo while stopped plays from the start at twice the tempo.
    f.Engine.SetTempoScale(TempoScale::Double);
    f.Engine.LaunchScene({ { L"t-keys", L"c-verse" } }, -1, 0, L"Verse");

    std::vector<TempoPoint> const heard{ TempoPoint{ 0, 240.0, false } };
    RunUntil(f, AtWith(heard, Bar * 4 - Beat));

    std::vector<Sent> ons{};

    for (auto const& message : f.Output.All())
    {
        if (IsNote(message, 0x9))
        {
            ons.push_back(message);
        }
    }

    // Two bars of the verse, then the chorus exactly on the bar line, at the doubled tempo.
    VERIFY_ARE_EQUAL(size_t{ 4 }, ons.size());
    VERIFY_ARE_EQUAL(uint32_t{ 64 }, NoteNumber(ons[2]));
    VERIFY_IS_TRUE(Near(AtWith(heard, Bar * 2), ons[2].Timestamp));
    VERIFY_IS_TRUE(Near(AtWith(heard, Bar * 3), ons[3].Timestamp));

    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());
}

// ---------------------------------------------------------------- the speed

void LiveTempoTests::SpeedStepsSnapAndStayInRange()
{
    VERIFY_ARE_EQUAL(10, MakeTempoScale(0).Percent);
    VERIFY_ARE_EQUAL(10, MakeTempoScale(-50).Percent);
    VERIFY_ARE_EQUAL(75, MakeTempoScale(75).Percent);
    VERIFY_ARE_EQUAL(400, MakeTempoScale(9999).Percent);

    // Half tempo and Double tempo are the 50% and 200% speeds, and Normal is 100%.
    VERIFY_ARE_EQUAL(100, TempoScale::Normal.Percent);
    VERIFY_ARE_EQUAL(50, TempoScale::Half.Percent);
    VERIFY_ARE_EQUAL(200, TempoScale::Double.Percent);
    VERIFY_IS_TRUE(MakeTempoScale(50) == TempoScale::Half);
    VERIFY_IS_TRUE(Near(0.75, TempoScaleFactor(MakeTempoScale(75))));
    VERIFY_IS_TRUE(Near(2.0, TempoScaleFactor(TempoScale::Double)));
    VERIFY_IS_TRUE(Near(0.1, TempoScaleFactor(MakeTempoScale(1))));

    VERIFY_ARE_EQUAL(100, SteppedTempoScale(TempoScale::Normal, 0).Percent);
    VERIFY_ARE_EQUAL(105, SteppedTempoScale(TempoScale::Normal, 1).Percent);
    VERIFY_ARE_EQUAL(95, SteppedTempoScale(TempoScale::Normal, -1).Percent);
    VERIFY_ARE_EQUAL(110, SteppedTempoScale(TempoScale::Normal, 2).Percent);

    // Off the 5% steps, the first step goes to the next one that way.
    VERIFY_ARE_EQUAL(75, SteppedTempoScale(MakeTempoScale(72), 1).Percent);
    VERIFY_ARE_EQUAL(70, SteppedTempoScale(MakeTempoScale(72), -1).Percent);
    VERIFY_ARE_EQUAL(65, SteppedTempoScale(MakeTempoScale(72), -2).Percent);

    // The ends hold, however many steps are asked for.
    VERIFY_ARE_EQUAL(400, SteppedTempoScale(MakeTempoScale(395), 5).Percent);
    VERIFY_ARE_EQUAL(400, SteppedTempoScale(TempoScale::Normal, std::numeric_limits<int32_t>::max()).Percent);
    VERIFY_ARE_EQUAL(10, SteppedTempoScale(MakeTempoScale(15), -9).Percent);
    VERIFY_ARE_EQUAL(10, SteppedTempoScale(TempoScale::Normal, std::numeric_limits<int32_t>::min()).Percent);
    VERIFY_ARE_EQUAL(395, SteppedTempoScale(MakeTempoScale(400), -1).Percent);
    VERIFY_ARE_EQUAL(15, SteppedTempoScale(MakeTempoScale(10), 1).Percent);

    // The engine keeps the speed in range too.
    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(1)));
    f.Engine.SetTempoScale(TempoScale{ 5000 });
    VERIFY_ARE_EQUAL(400, f.Engine.LiveTempoState().Scale.Percent);
    f.Engine.SetTempoScale(TempoScale{ 0 });
    VERIFY_ARE_EQUAL(10, f.Engine.LiveTempoState().Scale.Percent);
}

void LiveTempoTests::AnySpeedStartsAtTheNextBeatAndWhatWasSentStays()
{
    for (int32_t const percent : { 10, 75, 150, 400 })
    {
        auto const bpm = 120.0 * percent / 100.0;
        std::vector<TempoPoint> const heard{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Beat, bpm, false } };

        // The same song with no change, to hold what was already sent against.
        Fixture plain{};
        Fixture f{};

        for (auto* fixture : { &plain, &f })
        {
            fixture->Engine.SetSettings(WithClock());
            fixture->Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));
            fixture->Engine.Play(0);
            RunUntil(*fixture, MusicStartsAt + 100000);
        }

        f.Engine.SetTempoScale(MakeTempoScale(percent));
        VERIFY_ARE_EQUAL(percent, f.Engine.LiveTempoState().Scale.Percent);

        auto const until = AtWith(heard, Beat * 2) + 100000;
        RunUntil(plain, until);
        RunUntil(f, until);
        VERIFY_IS_TRUE(Near(bpm, f.Engine.LiveTempoState().BeatsPerMinute));

        // Everything due before the next beat, which was already sent, is just as it was. The MIDI
        // 2.0 tempo message for the new speed goes a microsecond ahead of that beat.
        auto const early = [](std::vector<Sent> sent)
        {
            std::erase_if(sent, [](Sent const& message) { return message.Timestamp >= At(Beat) - 1; });
            std::sort(sent.begin(), sent.end(), [](Sent const& a, Sent const& b)
            {
                return std::tie(a.Timestamp, a.Word0, a.Endpoint) < std::tie(b.Timestamp, b.Word0, b.Endpoint);
            });
            return sent;
        };

        auto const before = early(plain.Output.All());
        auto const kept = early(f.Output.All());
        VERIFY_IS_TRUE(before.size() > 24);
        VERIFY_ARE_EQUAL(before.size(), kept.size());

        for (size_t i = 0; i < before.size(); ++i)
        {
            VERIFY_IS_TRUE(before[i].Timestamp == kept[i].Timestamp && before[i].Word0 == kept[i].Word0 && before[i].Endpoint == kept[i].Endpoint);
        }

        // From the second beat the clock and the notes run at the new speed.
        auto const sent = f.Output.All();
        auto const pulses = Pulses(sent);
        VERIFY_IS_TRUE(pulses.size() > 40);

        for (size_t pulse = 0; pulse < pulses.size(); ++pulse)
        {
            VERIFY_IS_TRUE(Near(AtWith(heard, static_cast<int64_t>(pulse) * Beat / 24), pulses[pulse], 2));
        }

        VERIFY_IS_TRUE(std::any_of(sent.begin(), sent.end(), [&heard](Sent const& message)
        {
            return IsNote(message, 0x9) && NoteNumber(message) == 62 && Near(AtWith(heard, Beat * 2), message.Timestamp, 2);
        }));

        f.Engine.Stop();
        RunUntil(f, f.Now + 200000);
        VerifyEveryNoteEnded(f.Output.All());
    }
}

void LiveTempoTests::SpeedKeepsTheClockAndThePositionInStepWithTheSong()
{
    Fixture f{};
    f.Engine.SetSettings(WithClock());
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));

    // Stopped, the speed is the start's: bar 2 plays at 150% from its first beat.
    f.Engine.SetTempoScale(MakeTempoScale(150));
    f.Engine.Play(Bar);
    RunUntil(f, MusicStartsAt + 1000000);

    auto const sent = f.Output.All();

    // Song position counts the song's own ticks, not the speed: bar 2 is 16 sixteenths.
    auto const songPosition = [](uint32_t sixteenths)
    {
        return 0x10F20000u | ((sixteenths & 0x7Fu) << 8) | (sixteenths >> 7);
    };
    VERIFY_IS_TRUE(std::any_of(sent.begin(), sent.end(), [&](Sent const& message)
    {
        return message.Endpoint == L"Clock" && message.Word0 == songPosition(16);
    }));

    // 24 pulses a beat at 180 BPM: 72 a second.
    auto const pulses = Pulses(sent);
    VERIFY_IS_TRUE(pulses.size() > 60);

    for (size_t pulse = 0; pulse < pulses.size(); ++pulse)
    {
        VERIFY_IS_TRUE(Near(MusicStartsAt + static_cast<uint64_t>(std::llround(static_cast<double>(pulse) * 1000000.0 / 72.0)), pulses[pulse], 2));
    }

    // The place the music has reached is in the song's ticks too: a second is three beats on from bar 2.
    VERIFY_IS_TRUE(std::abs(f.Engine.PositionTick() - (Bar + Beat * 3)) <= 3);
    VERIFY_IS_TRUE(std::abs(f.Engine.TickAtTime(MusicStartsAt + 500000) - (Bar + Beat * 3 / 2)) <= 3);

    // A jump keeps the speed, and the song position it sends is the song's.
    f.Engine.Play(Bar * 2);
    RunUntil(f, f.Now + 500000);
    VERIFY_ARE_EQUAL(150, f.Engine.LiveTempoState().Scale.Percent);
    VERIFY_IS_TRUE(Near(180.0, f.Engine.LiveTempoState().BeatsPerMinute));

    auto const after = f.Output.All();
    VERIFY_IS_TRUE(std::any_of(after.begin(), after.end(), [&](Sent const& message)
    {
        return message.Endpoint == L"Clock" && message.Word0 == songPosition(32);
    }));

    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());
}

void LiveTempoTests::SpeedStaysThroughStopAndFollowingSwitchesItOff()
{
    Fixture f{};
    f.Engine.SetSettings(WithClock());
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));

    f.Engine.SetTempoScale(MakeTempoScale(75));
    auto const stopped = f.Engine.LiveTempoState();
    VERIFY_ARE_EQUAL(75, stopped.Scale.Percent);
    VERIFY_IS_TRUE(Near(90.0, stopped.BeatsPerMinute));

    // Playing from the start at that speed.
    f.Engine.Play(0);
    std::vector<TempoPoint> const heard{ TempoPoint{ 0, 90.0, false } };
    RunUntil(f, AtWith(heard, Beat * 2) + 50000);

    auto const sent = f.Output.All();
    VERIFY_IS_TRUE(std::any_of(sent.begin(), sent.end(), [&heard](Sent const& message)
    {
        return IsNote(message, 0x9) && NoteNumber(message) == 61 && Near(AtWith(heard, Beat), message.Timestamp, 2);
    }));

    // Stop doesn't change it, and the song's saved tempo isn't touched: the sequence still says 120.
    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());
    VERIFY_ARE_EQUAL(75, f.Engine.LiveTempoState().Scale.Percent);

    // Following another device's clock, that clock sets the tempo: the speed goes off and can't be set.
    f.Engine.SetFollowing(true);
    VERIFY_ARE_EQUAL(100, f.Engine.LiveTempoState().Scale.Percent);
    f.Engine.SetTempoScale(MakeTempoScale(150));
    VERIFY_ARE_EQUAL(100, f.Engine.LiveTempoState().Scale.Percent);
}

void LiveTempoTests::SpeedGoesRoundALoopAndAPerformanceRecordsIt()
{
    auto settings = WithClock();
    settings.LoopEnabled = true;
    settings.LoopStart = 0;
    settings.LoopEnd = Bar * 2;

    Fixture f{};
    f.Engine.SetSettings(settings);
    f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(2)));
    f.Engine.Play(0);

    // 150% from the second beat: eight beats a loop is under three seconds, so it goes round a few times.
    RunUntil(f, MusicStartsAt + 100000);
    f.Engine.SetTempoScale(MakeTempoScale(150));
    RunUntil(f, MusicStartsAt + 8000000);
    VERIFY_IS_TRUE(f.Engine.Counters().LoopPasses >= 2);
    VERIFY_ARE_EQUAL(150, f.Engine.LiveTempoState().Scale.Percent);

    // The pulses carry on at 72 a second through every turn of the loop.
    auto const pulses = Pulses(f.Output.All());
    VERIFY_IS_TRUE(pulses.size() > 100);

    for (size_t i = pulses.size() - 6; i + 1 < pulses.size(); ++i)
    {
        VERIFY_IS_TRUE(Near(uint64_t{ 13889 }, pulses[i + 1] - pulses[i], 2));
    }

    f.Engine.Stop();
    RunUntil(f, f.Now + 200000);
    VerifyEveryNoteEnded(f.Output.All());

    // A performance recording has the tempo as heard: 120, then 180 from the second beat.
    Fixture recorded{};
    auto const tap = std::make_shared<PerformanceTap>();
    recorded.Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));
    recorded.Engine.SetPerformanceTap(tap);
    recorded.Engine.Play(0);

    RunUntil(recorded, MusicStartsAt + 100000);
    recorded.Engine.SetTempoScale(MakeTempoScale(150));

    std::vector<TempoPoint> const heard{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Beat, 180.0, false } };
    RunUntil(recorded, AtWith(heard, Bar * 2));
    recorded.Engine.Stop();

    std::vector<PerformanceEvent> tempos{};

    for (auto& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Tempo)
        {
            tempos.push_back(std::move(event));
        }
    }

    VERIFY_IS_TRUE(tempos.size() >= 2);
    VERIFY_IS_TRUE(Near(120.0, tempos.front().BeatsPerMinute));

    auto const faster = std::find_if(tempos.begin(), tempos.end(), [](PerformanceEvent const& event) { return Near(180.0, event.BeatsPerMinute); });
    VERIFY_IS_TRUE(faster != tempos.end());
    VERIFY_IS_TRUE(Near(At(Beat), faster->Timestamp));
}

void LiveTempoTests::TimeCodeKeepsCountingWallTimeAtAnySpeed()
{
    for (int32_t const percent : { 75, 150 })
    {
        EngineSettings settings{};
        settings.TimeCodeOutputs = { TimeCodeOutput{ EndpointRef{ L"Lights", L"" }, 0, midiapp::MidiTimeCodeFrameRate::Frames25, midiapp::MidiTimeCodePosition{}, 0 } };

        Fixture f{};
        f.Engine.SetSettings(settings);
        f.Engine.SetSequence(std::make_shared<Sequence const>(Beats(4)));
        f.Engine.Play(0);

        RunUntil(f, MusicStartsAt + 100000);
        f.Engine.SetTempoScale(MakeTempoScale(percent));
        RunUntil(f, MusicStartsAt + 1500000);

        // 25 frames a second is a quarter frame every 10 ms: the speed doesn't change that, so time
        // code keeps showing the time on the wall, not the song's own time.
        std::vector<uint64_t> quarters{};

        for (auto const& message : f.Output.All())
        {
            if (message.Endpoint == L"Lights" && (message.Word0 & 0xFFFF0000u) == 0x10F10000u)
            {
                quarters.push_back(message.Timestamp);
            }
        }

        std::sort(quarters.begin(), quarters.end());
        VERIFY_IS_TRUE(quarters.size() > 100);

        for (size_t i = 0; i < quarters.size(); ++i)
        {
            VERIFY_IS_TRUE(Near(MusicStartsAt + static_cast<uint64_t>(i) * 10000, quarters[i]));
        }

        f.Engine.Stop();
        RunUntil(f, f.Now + 200000);
        VerifyEveryNoteEnded(f.Output.All());
    }
}
