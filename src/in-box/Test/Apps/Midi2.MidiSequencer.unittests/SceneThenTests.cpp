// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SceneThenTests.h"
#include "SequenceTestData.h"

#include "PlaybackEngine.h"
#include "PerformanceRecorder.h"
#include "SceneThen.h"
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

    std::vector<Sent> NoteOns(std::vector<Sent> const& sent)
    {
        std::vector<Sent> ons{};
        std::copy_if(sent.begin(), sent.end(), std::back_inserter(ons), [](Sent const& message) { return IsNote(message, 0x9); });
        return ons;
    }

    // Every note started was ended, on the same number, as often as it was started.
    void VerifyEveryNoteEnded(std::vector<Sent> const& sent)
    {
        std::map<uint32_t, int32_t> open{};

        for (auto const& message : sent)
        {
            auto const key = message.Words[0] & 0x0F0F7F00u;

            if (IsNote(message, 0x9))
            {
                ++open[key];
            }
            else if (IsNote(message, 0x8))
            {
                --open[key];
            }
        }

        for (auto const& [key, count] : open)
        {
            VERIFY_IS_TRUE(count <= 0);
        }
    }

    std::vector<Scene> Scenes(size_t count)
    {
        std::vector<Scene> scenes{};

        for (size_t i = 0; i < count; ++i)
        {
            Scene scene{};
            scene.Id = L"s" + std::to_wstring(i);
            scenes.push_back(scene);
        }

        return scenes;
    }

    SceneThenAction ActionOf(std::vector<Scene>& scenes, size_t scene, SceneThenAction action)
    {
        scenes[scene].Then.Action = action;
        return action;
    }

    // One track. Scene 0 plays note 60 every bar, scene 1 note 64, and scene 2 has no clip.
    Sequence ThreeScenes()
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };
        sequence.Scenes = Scenes(3);
        sequence.Scenes[0].Name = L"Verse";
        sequence.Scenes[1].Name = L"Chorus";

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
        track.Slots = { L"c-verse", L"c-chorus", L"" };

        sequence.Clips = { verse, chorus };
        sequence.Tracks = { track };
        NormalizeSequence(sequence);
        return sequence;
    }

    std::vector<PlaybackEngine::SceneLaunch> LaunchesFor(Sequence const& sequence, size_t scene)
    {
        return { { L"t-keys", sequence.Tracks[0].Slots[scene] } };
    }
}

void SceneThenTests::EachActionPicksTheRightScene()
{
    auto scenes = Scenes(4);

    ActionOf(scenes, 3, SceneThenAction::Next);
    auto target = SceneAfter(scenes, 3, 0);
    VERIFY_IS_TRUE(target.Launches);
    VERIFY_ARE_EQUAL(size_t{ 0 }, target.Scene);

    ActionOf(scenes, 0, SceneThenAction::Previous);
    target = SceneAfter(scenes, 0, 0);
    VERIFY_IS_TRUE(target.Launches);
    VERIFY_ARE_EQUAL(size_t{ 3 }, target.Scene);

    ActionOf(scenes, 2, SceneThenAction::First);
    VERIFY_ARE_EQUAL(size_t{ 0 }, SceneAfter(scenes, 2, 0).Scene);

    ActionOf(scenes, 1, SceneThenAction::Pick);
    scenes[1].Then.Scene = L"s2";
    target = SceneAfter(scenes, 1, 0);
    VERIFY_IS_TRUE(target.Launches);
    VERIFY_ARE_EQUAL(size_t{ 2 }, target.Scene);

    // A picked scene that's been deleted goes nowhere.
    scenes[1].Then.Scene = L"gone";
    target = SceneAfter(scenes, 1, 0);
    VERIFY_IS_FALSE(target.Launches);
    VERIFY_IS_FALSE(target.Stops);

    // Random can pick the scene playing; Random other never does.
    ActionOf(scenes, 1, SceneThenAction::Random);
    VERIFY_ARE_EQUAL(size_t{ 1 }, SceneAfter(scenes, 1, 5).Scene);

    ActionOf(scenes, 1, SceneThenAction::RandomOther);

    for (uint32_t draw = 0; draw < 12; ++draw)
    {
        target = SceneAfter(scenes, 1, draw);
        VERIFY_IS_TRUE(target.Launches);
        VERIFY_ARE_NOT_EQUAL(size_t{ 1 }, target.Scene);
        VERIFY_IS_TRUE(target.Scene < 4);
    }

    auto one = Scenes(1);
    ActionOf(one, 0, SceneThenAction::RandomOther);
    VERIFY_IS_FALSE(SceneAfter(one, 0, 7).Launches);

    ActionOf(scenes, 2, SceneThenAction::Stop);
    target = SceneAfter(scenes, 2, 0);
    VERIFY_IS_TRUE(target.Stops);
    VERIFY_IS_FALSE(target.Launches);

    ActionOf(scenes, 2, SceneThenAction::Nothing);
    target = SceneAfter(scenes, 2, 0);
    VERIFY_IS_FALSE(target.Stops);
    VERIFY_IS_FALSE(target.Launches);
}

void SceneThenTests::BarsAreCountedAcrossMeterChanges()
{
    // Two bars of 4/4, then 3/4.
    std::vector<MeterChange> const meter{ MeterChange{ 0, 4, 4 }, MeterChange{ Bar * 2, 3, 4 } };
    SceneLoop const noLoop{};

    VERIFY_ARE_EQUAL(Bar * 2 + Beat * 3 * 2, TicksForBars(meter, 0, 4, noLoop));

    // Launched part way through a bar, that bar counts as the first.
    VERIFY_ARE_EQUAL(Beat * 3, TicksForBars(meter, Beat, 1, noLoop));
    VERIFY_ARE_EQUAL(Beat * 3 + Bar + Beat * 3, TicksForBars(meter, Beat, 3, noLoop));

    // Bars are kept between 1 and 64.
    VERIFY_ARE_EQUAL(TicksForBars(meter, 0, 1, noLoop), TicksForBars(meter, 0, 0, noLoop));
    VERIFY_ARE_EQUAL(TicksForBars(meter, 0, 64, noLoop), TicksForBars(meter, 0, 500, noLoop));

    // Bars to go, the one playing counted: a bar line exactly at the end isn't one to cross.
    VERIFY_ARE_EQUAL(int64_t{ 3 }, BarLinesBefore(meter, 0, Bar * 2 + Beat * 3 * 2, noLoop));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, BarLinesBefore(meter, Bar * 2 + Beat, Beat * 2, noLoop));
}

void SceneThenTests::BarsAreCountedAroundTheLoop()
{
    std::vector<MeterChange> const meter{ MeterChange{ 0, 4, 4 } };

    // A two-bar loop: from the second bar, three bars go to the loop's end and twice more.
    SceneLoop const twoBars{ true, 0, Bar * 2 };
    VERIFY_ARE_EQUAL(Bar * 3, TicksForBars(meter, Bar, 3, twoBars));

    // A loop a bar and a half long: its end counts as a bar line, so it makes a short bar.
    SceneLoop const barAndAHalf{ true, 0, Bar + Bar / 2 };
    VERIFY_ARE_EQUAL(Bar + Bar / 2 + Bar, TicksForBars(meter, 0, 3, barAndAHalf));

    // Past the loop's end, playback doesn't go round.
    VERIFY_ARE_EQUAL(Bar * 2, TicksForBars(meter, Bar * 4, 2, twoBars));
}

void SceneThenTests::TheLongestClipCanEndTheScene()
{
    auto sequence = ThreeScenes();
    FindClip(sequence, L"c-chorus")->Length = Bar * 2 + Beat;

    sequence.Scenes[1].Then.Bars = 1;
    sequence.Scenes[1].Then.AfterLongestClip = true;
    VERIFY_ARE_EQUAL(Bar * 2 + Beat, SceneThenTicks(sequence, 1, Beat, SceneLoop{}));

    // A scene with no clips counts its bars.
    sequence.Scenes[2].Then.Bars = 2;
    sequence.Scenes[2].Then.AfterLongestClip = true;
    VERIFY_ARE_EQUAL(Bar * 2, SceneThenTicks(sequence, 2, 0, SceneLoop{}));
}

void SceneThenTests::TheNextSceneStartsExactlyOnTheBar()
{
    auto sequence = ThreeScenes();
    sequence.Scenes[0].Then.Action = SceneThenAction::Next;
    sequence.Scenes[0].Then.Bars = 2;

    Fixture f{};
    auto const tap = std::make_shared<PerformanceTap>();
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.SetPerformanceTap(tap);

    // Launched while stopped, the scene starts playback and its count starts with it.
    f.Engine.LaunchScene(LaunchesFor(sequence, 0), -1, 0, L"Verse");

    auto view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 0 }, view.Scene);
    VERIFY_IS_TRUE(view.Counting);
    VERIFY_ARE_EQUAL(int32_t{ 1 }, view.NextScene);
    VERIFY_ARE_EQUAL(int64_t{ 2 }, view.BarsLeft);

    RunUntil(f, At(Bar + Beat * 2));
    view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int64_t{ 1 }, view.BarsLeft);
    VERIFY_IS_TRUE(std::abs(view.Progress - 0.75) < 0.02);

    RunUntil(f, At(Bar * 4 - Beat));

    // Note 60 in bars 1 and 2, then note 64 from bar 3, starting exactly on its bar line.
    auto const ons = NoteOns(f.Output.All());
    VERIFY_ARE_EQUAL(size_t{ 4 }, ons.size());
    VERIFY_ARE_EQUAL(uint32_t{ 60 }, NoteNumber(ons[1]));
    VERIFY_ARE_EQUAL(uint32_t{ 64 }, NoteNumber(ons[2]));
    VERIFY_ARE_EQUAL(At(Bar * 2), ons[2].Timestamp);
    VERIFY_ARE_EQUAL(At(Bar * 3), ons[3].Timestamp);

    auto const state = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, state.size());
    VERIFY_IS_TRUE(state[0].Plays(L"c-chorus", 1));

    // The chorus does nothing after, so nothing counts.
    view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 1 }, view.Scene);
    VERIFY_IS_FALSE(view.Counting);

    f.Engine.Stop();
    VerifyEveryNoteEnded(f.Output.All());

    // A recorded performance marks both scenes where they took over, by hand and by the Then.
    std::vector<PerformanceEvent> scenes{};

    for (auto& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Marker && event.Marker == PerformanceMarkerKind::Scene)
        {
            scenes.push_back(std::move(event));
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 2 }, scenes.size());
    VERIFY_ARE_EQUAL(int32_t{ 0 }, scenes[0].Amount);
    VERIFY_ARE_EQUAL(int32_t{ 1 }, scenes[1].Amount);
    VERIFY_ARE_EQUAL(std::wstring{ L"Chorus" }, scenes[1].Text);
    VERIFY_ARE_EQUAL(At(Bar * 2), scenes[1].Timestamp);
}

void SceneThenTests::ALaunchByHandReplacesTheWaitingThen()
{
    auto sequence = ThreeScenes();
    sequence.Scenes[0].Then.Action = SceneThenAction::Next;
    sequence.Scenes[0].Then.Bars = 2;

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.LaunchScene(LaunchesFor(sequence, 0), -1, 0);
    RunUntil(f, At(Beat));

    // Scene 3, with no clip and no Then, at the next bar.
    f.Engine.LaunchScene(LaunchesFor(sequence, 2), -1, 2);
    RunUntil(f, At(Bar * 4));

    auto const ons = NoteOns(f.Output.All());
    VERIFY_ARE_EQUAL(size_t{ 1 }, ons.size());
    VERIFY_ARE_EQUAL(uint32_t{ 60 }, NoteNumber(ons[0]));

    auto const view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 2 }, view.Scene);
    VERIFY_IS_FALSE(view.Counting);

    f.Engine.Stop();
    VerifyEveryNoteEnded(f.Output.All());
}

void SceneThenTests::StopEndsEveryTrackAndTheCount()
{
    auto sequence = ThreeScenes();
    sequence.Scenes[0].Then.Action = SceneThenAction::Stop;
    sequence.Scenes[0].Then.Bars = 1;

    // A note held across the bar line ends there, and the clip doesn't come round again.
    FindClip(sequence, L"c-verse")->Notes = { testdata::MakeNote(Beat * 2, Beat * 4, 60) };

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.LaunchScene(LaunchesFor(sequence, 0), -1, 0);

    auto view = f.Engine.SceneThenState();
    VERIFY_IS_TRUE(view.Counting);
    VERIFY_IS_TRUE(view.Stops);

    RunUntil(f, At(Bar * 3));

    auto const sent = f.Output.All();
    auto const ons = NoteOns(sent);
    VERIFY_ARE_EQUAL(size_t{ 1 }, ons.size());

    auto const off = std::find_if(sent.begin(), sent.end(), [](Sent const& message) { return IsNote(message, 0x8); });
    VERIFY_IS_TRUE(off != sent.end());
    VERIFY_ARE_EQUAL(At(Bar), off->Timestamp);

    // Playback runs on with nothing playing and nothing counting.
    VERIFY_IS_TRUE(f.Engine.IsPlaying());
    view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ -1 }, view.Scene);
    VERIFY_IS_FALSE(view.Counting);

    f.Engine.Stop();
    VerifyEveryNoteEnded(f.Output.All());
}

void SceneThenTests::TheScreenShowsAThenOnceItsHeard()
{
    auto sequence = ThreeScenes();
    sequence.Scenes[0].Then.Action = SceneThenAction::Next;
    sequence.Scenes[0].Then.Bars = 2;

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.LaunchScene(LaunchesFor(sequence, 0), -1, 0);
    auto const launched = f.Engine.SceneThenState().Launches;

    // 10 ms before bar 3 the chorus is handed over already, which performance states plan from.
    RunUntil(f, At(Bar * 2) - 10000);

    auto const rendered = f.Engine.RenderedSceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 1 }, rendered.Scene);
    VERIFY_IS_TRUE(rendered.ByThen);
    VERIFY_ARE_EQUAL(launched + 1, rendered.Launches);
    VERIFY_ARE_EQUAL(Bar * 2, rendered.StartsAt);

    // But the verse is still heard, in its last bar, with the chorus next.
    auto view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 0 }, view.Scene);
    VERIFY_IS_TRUE(view.Counting);
    VERIFY_IS_FALSE(view.Stops);
    VERIFY_ARE_EQUAL(int32_t{ 1 }, view.NextScene);
    VERIFY_ARE_EQUAL(Bar * 2, view.NextAt);
    VERIFY_ARE_EQUAL(int64_t{ 1 }, view.BarsLeft);
    VERIFY_IS_TRUE(view.Progress > 0.99 && view.Progress < 1.0);
    VERIFY_ARE_EQUAL(launched, view.Launches);
    VERIFY_IS_FALSE(view.ByThen);

    // The launcher agrees: the verse plays, and the chorus waits.
    auto const launch = f.Engine.LaunchState();
    VERIFY_ARE_EQUAL(size_t{ 1 }, launch.size());
    VERIFY_IS_TRUE(launch[0].Plays(L"c-verse", 0));
    VERIFY_IS_TRUE(launch[0].Pending);
    VERIFY_ARE_EQUAL(int32_t{ 1 }, launch[0].PendingSlot);

    // Once it's heard, the chorus, which does nothing after.
    f.Now = At(Bar * 2) + 1000;
    view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 1 }, view.Scene);
    VERIFY_IS_TRUE(view.ByThen);
    VERIFY_ARE_EQUAL(launched + 1, view.Launches);
    VERIFY_IS_FALSE(view.Counting);

    f.Engine.Stop();
}

void SceneThenTests::AThenThatStopsShowsOnceItsHeard()
{
    auto sequence = ThreeScenes();
    sequence.Scenes[0].Then.Action = SceneThenAction::Stop;
    sequence.Scenes[0].Then.Bars = 1;

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(sequence));
    f.Engine.LaunchScene(LaunchesFor(sequence, 0), -1, 0);
    RunUntil(f, At(Bar) - 10000);

    VERIFY_ARE_EQUAL(int32_t{ -1 }, f.Engine.RenderedSceneThenState().Scene);

    auto view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ 0 }, view.Scene);
    VERIFY_IS_TRUE(view.Counting);
    VERIFY_IS_TRUE(view.Stops);
    VERIFY_ARE_EQUAL(int64_t{ 1 }, view.BarsLeft);

    f.Now = At(Bar) + 1000;
    view = f.Engine.SceneThenState();
    VERIFY_ARE_EQUAL(int32_t{ -1 }, view.Scene);
    VERIFY_IS_FALSE(view.Counting);

    f.Engine.Stop();
}

void SceneThenTests::ThenIsSavedAndReadBack()
{
    auto sequence = ThreeScenes();
    sequence.Scenes[0].Then.Action = SceneThenAction::Pick;
    sequence.Scenes[0].Then.Scene = sequence.Scenes[2].Id;
    sequence.Scenes[0].Then.Bars = 16;
    sequence.Scenes[1].Then.Action = SceneThenAction::RandomOther;
    sequence.Scenes[1].Then.AfterLongestClip = true;

    auto const text = WriteSequenceJson(sequence);

    // Left out where it does nothing: the third scene has none.
    size_t thens{ 0 };

    for (auto at = text.find(L"\"then\":"); at != std::wstring::npos; at = text.find(L"\"then\":", at + 1))
    {
        ++thens;
    }

    VERIFY_ARE_EQUAL(size_t{ 2 }, thens);
    VERIFY_IS_TRUE(text.find(L"\"thenBars\": 16") != std::wstring::npos);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 3 }, read.Scenes.size());
    VERIFY_IS_TRUE(read.Scenes[0].Then == sequence.Scenes[0].Then);
    VERIFY_IS_TRUE(read.Scenes[1].Then == sequence.Scenes[1].Then);
    VERIFY_IS_TRUE(read.Scenes[2].Then == SceneThen{});

    // A Then from a newer version does nothing here, and is written back as it was.
    auto newer = text;
    auto const at = newer.find(L"\"randomOther\"");
    VERIFY_IS_TRUE(at != std::wstring::npos);
    newer.replace(at, 13, L"\"somethingNew\"");

    Sequence fromNewer{};
    VERIFY_IS_TRUE(ReadSequenceJson(newer, fromNewer).Succeeded());
    VERIFY_IS_TRUE(fromNewer.Scenes[1].Then.Action == SceneThenAction::Nothing);
    VERIFY_IS_TRUE(WriteSequenceJson(fromNewer).find(L"\"then\": \"somethingNew\"") != std::wstring::npos);
}
