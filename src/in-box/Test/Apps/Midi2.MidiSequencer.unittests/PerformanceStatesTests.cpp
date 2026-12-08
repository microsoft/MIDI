// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PerformanceStatesTests.h"
#include "SequenceTestData.h"

#include "PerformanceStates.h"
#include "PerformanceRecorder.h"
#include "PlaybackEngine.h"
#include "RemoteControl.h"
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

    bool IsNote(Sent const& message, uint32_t const status) noexcept
    {
        return (message.Words[0] >> 28) == 0x4 && ((message.Words[0] >> 20) & 0x0F) == status;
    }

    std::vector<Sent> NoteOnsFor(std::vector<Sent> const& sent, uint32_t number)
    {
        std::vector<Sent> ons{};
        std::copy_if(sent.begin(), sent.end(), std::back_inserter(ons), [number](Sent const& message) { return IsNote(message, 0x9) && ((message.Words[0] >> 8) & 0x7F) == number; });
        return ons;
    }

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

    ClipEvent Midi1Controller(uint8_t channel, uint8_t controller, uint8_t value)
    {
        ClipEvent message{};
        message.Words[0] = 0x20000000u | (0xBu << 20) | (static_cast<uint32_t>(channel) << 16) | (static_cast<uint32_t>(controller) << 8) | value;
        message.WordCount = 1;
        return message;
    }

    TrackState const* KeptTrack(PerformanceState const& state, std::wstring_view id)
    {
        auto const found = std::find_if(state.Tracks.begin(), state.Tracks.end(), [id](TrackState const& track) { return track.TrackId == id; });
        return found != state.Tracks.end() ? &*found : nullptr;
    }

    // Two tracks. Keys play note 60 in scene 1 (Verse) and 64 in scene 2 (Chorus); the pad plays
    // 48 in both. Scene 3 has no clips. "All" has both tracks on, "Quiet" mutes the keys.
    Sequence TwoTracks()
    {
        Sequence sequence{};
        sequence.Tempo = { TempoPoint{ 0, 120.0, false } };

        for (size_t i = 0; i < 3; ++i)
        {
            Scene scene{};
            scene.Id = L"s" + std::to_wstring(i);
            sequence.Scenes.push_back(scene);
        }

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

        Clip pad = verse;
        pad.Id = L"c-pad";
        pad.Notes = { testdata::MakeNote(Beat, Beat, 48) };

        Track keys{};
        keys.Id = L"t-keys";
        keys.Name = L"Keys";
        keys.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        keys.Slots = { L"c-verse", L"c-chorus", L"" };

        Track padTrack{};
        padTrack.Id = L"t-pad";
        padTrack.Name = L"Pad";
        padTrack.Destination.Endpoint = EndpointRef{ L"Synth", L"" };
        padTrack.Destination.Channel = 1;
        padTrack.Slots = { L"c-pad", L"c-pad", L"" };

        sequence.Clips = { verse, chorus, pad };
        sequence.Tracks = { keys, padTrack };

        sequence.States.push_back(CapturePerformanceState(sequence, 0, L"st-all", L"All"));
        sequence.Tracks[0].Muted = true;
        sequence.States.push_back(CapturePerformanceState(sequence, 0, L"st-quiet", L"Quiet"));
        sequence.Tracks[0].Muted = false;

        NormalizeSequence(sequence);
        return sequence;
    }

    std::vector<PlaybackEngine::SceneLaunch> LaunchesFor(Sequence const& sequence, size_t scene)
    {
        std::vector<PlaybackEngine::SceneLaunch> launches{};

        for (auto const& track : sequence.Tracks)
        {
            launches.push_back({ track.Id, track.Slots[scene] });
        }

        return launches;
    }

    // What the window does with each frame: watches the launches, and puts each recall in once
    // it's due.
    struct Window
    {
        Sequence Document{};
        SceneStateWatcher Watcher{};
        std::vector<PendingStateRecall> Waiting{};

        // Each state put in, with the unwrapped place the playhead was.
        std::vector<std::pair<std::wstring, int64_t>> Recalled{};

        void Recall(Fixture& f, std::wstring const& id)
        {
            auto const state = FindPerformanceState(Document, id);
            VERIFY_IS_NOT_NULL(state);

            // As the window does, the engine gets a new sequence only when something changed.
            std::vector<StateSend> sends{};

            if (ApplyPerformanceStateTracks(Document.Tracks, *state, sends))
            {
                f.Engine.SetSequence(std::make_shared<Sequence const>(Document));
            }

            f.Engine.MarkPerformanceState(state->Name);
            Recalled.emplace_back(id, f.Engine.UnwrappedPositionTick());
        }

        SceneStateWatcher::Step Frame(Fixture& f)
        {
            auto step = Watcher.Watch(Document, f.Engine.SceneThenState());

            if (step.CancelThen)
            {
                std::erase_if(Waiting, [](PendingStateRecall const& pending) { return pending.ForThen; });
            }

            for (auto const& recall : step.Recalls)
            {
                if (recall.AtUnwrapped.has_value())
                {
                    Waiting.push_back(PendingStateRecall{ recall.StateId, *recall.AtUnwrapped, recall.ForThen });
                }
                else
                {
                    Recall(f, recall.StateId);
                }
            }

            auto const position = f.Engine.UnwrappedPositionTick();
            auto const lead = f.Engine.StateRecallLead();

            for (auto it = Waiting.begin(); it != Waiting.end();)
            {
                if (StateRecallDue(*it, position, lead))
                {
                    auto const id = it->StateId;
                    it = Waiting.erase(it);
                    Recall(f, id);
                }
                else
                {
                    ++it;
                }
            }

            return step;
        }

        // The window looks every 15 ms or so; the engine sweeps every 5.
        void RunUntil(Fixture& f, uint64_t end)
        {
            for (int32_t i = 0; f.Now < end; f.Now += 5000, ++i)
            {
                f.Engine.Sweep();

                if (i % 3 == 0)
                {
                    Frame(f);
                }
            }
        }
    };
}

void PerformanceStatesTests::AStatePutsTheMixBack()
{
    Track keys{};
    keys.Id = L"t-keys";
    keys.Transpose = true;
    keys.Destination.Channel = 2;
    keys.Startup = { Midi1Controller(2, 7, 100) };
    SetStartupControllerValue(keys, 10, 0x80000000u);

    // The drums play a volume lane, so their volume isn't sent when it changes.
    Track drums{};
    drums.Id = L"t-drums";
    drums.Destination.Channel = 9;
    SetStartupControllerValue(drums, 7, 0x40000000u);

    AutomationLane lane{};
    lane.Target = LaneTarget::Controller;
    lane.Number = 7;
    lane.Points = { LanePoint{ 0, 0x60000000u, false } };
    drums.Lanes = { lane };

    Track folder{};
    folder.Id = L"f-rhythm";
    folder.IsFolder = true;
    folder.Children = { drums };

    Sequence sequence{};
    sequence.Tracks = { keys, folder };
    sequence.LiveTranspose = false;
    sequence.Intensity = 120;
    sequence.Variation = 50;

    auto const state = CapturePerformanceState(sequence, 5, L"st-1", L"Chorus lift");
    VERIFY_IS_FALSE(state.LiveTranspose);
    VERIFY_ARE_EQUAL(int32_t{ 5 }, state.TransposeAmount);
    VERIFY_ARE_EQUAL(uint8_t{ 120 }, state.Intensity);
    VERIFY_ARE_EQUAL(uint8_t{ 50 }, state.Variation);
    VERIFY_ARE_EQUAL(size_t{ 3 }, state.Tracks.size());

    // Only the controllers the track set, as 32 bits, a MIDI 1.0 one scaled up.
    auto const keptKeys = KeptTrack(state, L"t-keys");
    VERIFY_IS_NOT_NULL(keptKeys);
    VERIFY_IS_TRUE(keptKeys->Transpose);
    VERIFY_ARE_EQUAL(size_t{ 2 }, keptKeys->Controllers.size());
    VERIFY_IS_TRUE((keptKeys->Controllers[0] == StateController{ 7, ScaleUp(100, 7, 32) }));
    VERIFY_IS_TRUE((keptKeys->Controllers[1] == StateController{ 10, 0x80000000u }));
    VERIFY_IS_TRUE(KeptTrack(state, L"f-rhythm")->Controllers.empty());

    // Played with: muted, T and I off, the volume down, expression set, the folder soloed, the
    // drums muted and louder. And a track added since.
    auto& playedKeys = sequence.Tracks[0];
    playedKeys.Muted = true;
    playedKeys.Transpose = false;
    playedKeys.FollowsIntensity = false;
    SetStartupControllerValue(playedKeys, 7, 0);
    SetStartupControllerValue(playedKeys, 11, 0x10000000u);
    sequence.Tracks[1].Soloed = true;
    sequence.Tracks[1].Children[0].Muted = true;
    SetStartupControllerValue(sequence.Tracks[1].Children[0], 7, 0xF0000000u);

    Track pad{};
    pad.Id = L"t-pad";
    pad.Muted = true;
    sequence.Tracks.push_back(pad);

    std::vector<StateSend> sends{};
    VERIFY_IS_TRUE(ApplyPerformanceStateTracks(sequence.Tracks, state, sends));

    auto const& back = sequence.Tracks[0];
    VERIFY_IS_FALSE(back.Muted);
    VERIFY_IS_TRUE(back.Transpose);
    VERIFY_IS_TRUE(back.FollowsIntensity);
    VERIFY_ARE_EQUAL(ScaleUp(100, 7, 32), *StartupControllerValue(back, 7));
    VERIFY_ARE_EQUAL(0x80000000u, *StartupControllerValue(back, 10));

    // A controller the state didn't keep is left as it is, and so is a track it doesn't know.
    VERIFY_ARE_EQUAL(0x10000000u, *StartupControllerValue(back, 11));
    VERIFY_IS_TRUE(sequence.Tracks[2].Muted);

    VERIFY_IS_FALSE(sequence.Tracks[1].Soloed);
    VERIFY_IS_FALSE(sequence.Tracks[1].Children[0].Muted);
    VERIFY_ARE_EQUAL(0x40000000u, *StartupControllerValue(sequence.Tracks[1].Children[0], 7));

    // Only the keys' volume is sent: the drums' lane plays over theirs.
    VERIFY_ARE_EQUAL(size_t{ 1 }, sends.size());
    VERIFY_IS_TRUE((sends[0] == StateSend{ L"t-keys", 7, ScaleUp(100, 7, 32) }));

    // Recalled again, nothing changes and nothing is sent.
    sends.clear();
    VERIFY_IS_FALSE(ApplyPerformanceStateTracks(sequence.Tracks, state, sends));
    VERIFY_IS_TRUE(sends.empty());
}

void PerformanceStatesTests::StatesAreSavedReadBackAndCapped()
{
    // Nothing is written for a sequence with no states, so older files stay as they were.
    auto const plain = WriteSequenceJson(Sequence{});
    VERIFY_IS_TRUE(plain.find(L"performanceStates") == std::wstring::npos);

    auto sequence = TwoTracks();
    sequence.Scenes[1].State = L"st-quiet";
    sequence.States[0].TransposeAmount = -3;
    sequence.States[1].Unknown = L"\"glow\": true";

    auto const text = WriteSequenceJson(sequence);
    VERIFY_IS_TRUE(text.find(L"\"performanceStates\"") != std::wstring::npos);
    VERIFY_IS_TRUE(text.find(L"\"state\": \"st-quiet\"") != std::wstring::npos);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 2 }, read.States.size());
    VERIFY_IS_TRUE(read.States[0] == sequence.States[0]);
    VERIFY_IS_TRUE(read.States[1] == sequence.States[1]);
    VERIFY_ARE_EQUAL(std::wstring{ L"st-quiet" }, read.Scenes[1].State);
    VERIFY_IS_TRUE(read.Scenes[0].State.empty());

    // A newer version's key on a state is written back as it was.
    VERIFY_IS_TRUE(WriteSequenceJson(read).find(L"\"glow\": true") != std::wstring::npos);

    // A hostile file: values out of range are capped, and what can't be used is left out. A
    // scene that names a state that isn't there names none.
    std::wstring const longName(200, L'x');
    std::wstring const hostile =
        L"\"performanceStates\": [ { \"id\": \"a\", \"name\": \"" + longName + L"\", \"intensity\": 999, \"variation\": -5, \"transpose\": 500, "
        L"\"tracks\": [ { \"track\": \"t-keys\", \"mute\": 3, \"controllers\": [ { \"number\": 200, \"value\": 1 }, { \"number\": 7, \"value\": 1e12 }, "
        L"{ \"number\": 7, \"value\": 5 }, { \"number\": 7, \"value\": 6 }, \"loud\" ] }, { \"track\": \"\" }, 5, { \"track\": \"t-keys\" } ] }, "
        L"{ \"id\": \"a\" }, { \"name\": \"no id\" }, \"text\" ], ";

    auto base = TwoTracks();
    base.States.clear();

    auto file = WriteSequenceJson(base);
    file.insert(file.find(L'{') + 1, L" " + hostile);

    auto const sceneId = file.find(L"\"id\": \"s1\"");
    VERIFY_IS_TRUE(sceneId != std::wstring::npos);
    file.insert(sceneId, L"\"state\": \"gone\", ");

    Sequence capped{};
    auto const result = ReadSequenceJson(file, capped);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 1 }, capped.States.size());

    auto const& state = capped.States[0];
    VERIFY_ARE_EQUAL(MaximumPerformanceStateName, state.Name.size());
    VERIFY_ARE_EQUAL(uint8_t{ 150 }, state.Intensity);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, state.Variation);
    VERIFY_ARE_EQUAL(int32_t{ 127 }, state.TransposeAmount);
    VERIFY_ARE_EQUAL(size_t{ 1 }, state.Tracks.size());
    VERIFY_IS_FALSE(state.Tracks[0].Muted);
    VERIFY_ARE_EQUAL(size_t{ 1 }, state.Tracks[0].Controllers.size());
    VERIFY_IS_TRUE((state.Tracks[0].Controllers[0] == StateController{ 7, 5 }));
    VERIFY_IS_TRUE(capped.Scenes[1].State.empty());
    VERIFY_IS_TRUE(result.SkippedItems >= 8);
}

void PerformanceStatesTests::AThenRecallsItsScenesStateOnTheBar()
{
    Window window{};
    window.Document = TwoTracks();
    window.Document.Scenes[0].State = L"st-all";
    window.Document.Scenes[0].Then.Action = SceneThenAction::Next;
    window.Document.Scenes[0].Then.Bars = 2;
    window.Document.Scenes[1].State = L"st-quiet";

    Fixture f{};
    auto const tap = std::make_shared<PerformanceTap>();
    f.Engine.SetSequence(std::make_shared<Sequence const>(window.Document));
    f.Engine.SetPerformanceTap(tap);
    window.Frame(f);

    // The verse starts playback; its state is recalled where it starts, and the chorus's is
    // planned for the Then's bar as soon as the Then counts.
    f.Engine.LaunchScene(LaunchesFor(window.Document, 0), -1, 0, L"Verse");
    auto const first = window.Frame(f);
    VERIFY_IS_FALSE(first.CancelThen);
    VERIFY_ARE_EQUAL(size_t{ 2 }, first.Recalls.size());
    VERIFY_IS_TRUE((first.Recalls[0] == SceneStateRecall{ L"st-all", int64_t{ 0 }, false }));
    VERIFY_IS_TRUE((first.Recalls[1] == SceneStateRecall{ L"st-quiet", Bar * 2, true }));

    window.RunUntil(f, At(Bar * 4 - Beat));

    // The chorus's state went in just before its bar, once, and the Then's own launch didn't
    // recall it again.
    VERIFY_ARE_EQUAL(size_t{ 2 }, window.Recalled.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"st-quiet" }, window.Recalled[1].first);
    VERIFY_IS_TRUE(window.Recalled[1].second < Bar * 2);
    VERIFY_IS_TRUE(window.Recalled[1].second > Bar * 2 - Beat);
    VERIFY_IS_TRUE(window.Waiting.empty());
    VERIFY_ARE_EQUAL(int32_t{ 1 }, f.Engine.SceneThenState().Scene);

    // The keys played the verse in bars 1 and 2, and were quiet for the chorus; the pad played on.
    auto const sent = f.Output.All();
    VERIFY_ARE_EQUAL(size_t{ 2 }, NoteOnsFor(sent, 60).size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, NoteOnsFor(sent, 64).size());

    // On its beat: a new sequence while playing keeps the music where it is, to the tick.
    auto const pad = NoteOnsFor(sent, 48);
    VERIFY_ARE_EQUAL(size_t{ 4 }, pad.size());
    VERIFY_IS_TRUE(std::llabs(static_cast<long long>(pad[2].Timestamp) - static_cast<long long>(At(Bar * 2 + Beat))) < 1000);

    f.Engine.Stop();
    VerifyEveryNoteEnded(f.Output.All());

    // A recorded performance marks each state where it went in.
    std::vector<PerformanceEvent> states{};

    for (auto& event : tap->Take())
    {
        if (event.Kind == PerformanceEventKind::Marker && event.Marker == PerformanceMarkerKind::State)
        {
            states.push_back(std::move(event));
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 2 }, states.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Quiet" }, states[1].Text);
    VERIFY_IS_TRUE(states[1].Timestamp > At(Bar * 2 - Beat));
    VERIFY_IS_TRUE(states[1].Timestamp <= At(Bar * 2));
}

void PerformanceStatesTests::ALaunchByHandRecallsWhereTheSceneTakesOver()
{
    Window window{};
    window.Document = TwoTracks();
    window.Document.Scenes[0].Then.Action = SceneThenAction::Next;
    window.Document.Scenes[0].Then.Bars = 2;
    window.Document.Scenes[1].State = L"st-quiet";
    window.Document.Scenes[2].State = L"st-all";

    Fixture f{};
    f.Engine.SetSequence(std::make_shared<Sequence const>(window.Document));
    window.Frame(f);

    // The verse has no state of its own; the chorus's is planned for its Then.
    f.Engine.LaunchScene(LaunchesFor(window.Document, 0), -1, 0);
    auto const planned = window.Frame(f);
    VERIFY_ARE_EQUAL(size_t{ 1 }, planned.Recalls.size());
    VERIFY_IS_TRUE(planned.Recalls[0].ForThen);
    window.RunUntil(f, At(Beat));

    // Scene 3 by hand at the next bar replaces the Then: the chorus's recall is dropped, and
    // scene 3's waits for the bar where it takes over.
    f.Engine.LaunchScene(LaunchesFor(window.Document, 2), -1, 2);
    auto const step = window.Frame(f);
    VERIFY_IS_TRUE(step.CancelThen);
    VERIFY_ARE_EQUAL(size_t{ 1 }, step.Recalls.size());
    VERIFY_IS_TRUE((step.Recalls[0] == SceneStateRecall{ L"st-all", Bar, false }));
    VERIFY_ARE_EQUAL(size_t{ 1 }, window.Waiting.size());

    // Not due a beat before the bar; due once the music up to the bar is about to be handed over.
    VERIFY_IS_FALSE(StateRecallDue(window.Waiting[0], Bar - Beat, f.Engine.StateRecallLead()));
    VERIFY_IS_TRUE(StateRecallDue(window.Waiting[0], Bar - 10, f.Engine.StateRecallLead()));

    window.RunUntil(f, At(Bar * 3));
    VERIFY_ARE_EQUAL(size_t{ 1 }, window.Recalled.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"st-all" }, window.Recalled[0].first);
    VERIFY_IS_TRUE(window.Recalled[0].second < Bar);

    // Stopped, nothing counts and nothing more is recalled.
    f.Engine.Stop();
    auto const stopped = window.Frame(f);
    VERIFY_IS_TRUE(stopped.Recalls.empty());
    VerifyEveryNoteEnded(f.Output.All());
}

void PerformanceStatesTests::RemoteNotesRecallStates()
{
    auto const parse = [](uint8_t group, uint8_t status, uint8_t channel, uint8_t note, uint8_t velocity)
    {
        uint32_t const word = 0x20000000u | (static_cast<uint32_t>(group) << 24) | (static_cast<uint32_t>(status) << 20) |
            (static_cast<uint32_t>(channel) << 16) | (static_cast<uint32_t>(note) << 8) | velocity;
        return ParseRemoteMessage(&word, 1);
    };

    // Notes 110 to 117 on the sequence's channel recall states 1 to 8, on note on.
    auto const first = parse(0, 0x9, RemoteSequenceChannel, 110, 100);
    VERIFY_IS_TRUE(first.has_value());
    VERIFY_IS_TRUE(first->Action == RemoteAction::RecallState);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, first->State);

    auto const last = parse(0, 0x9, RemoteSequenceChannel, 117, 1);
    VERIFY_IS_TRUE(last.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, last->State);

    VERIFY_IS_FALSE(parse(0, 0x9, RemoteSequenceChannel, 118, 100).has_value());
    VERIFY_IS_FALSE(parse(0, 0x8, RemoteSequenceChannel, 110, 0).has_value());
    VERIFY_IS_FALSE(parse(0, 0x9, RemoteSequenceChannel, 110, 0).has_value());
    VERIFY_IS_FALSE(parse(0, 0x9, 0, 110, 100).has_value());

    // The setlist's notes are still the setlist's.
    VERIFY_IS_TRUE(parse(0, 0x9, RemoteSequenceChannel, RemoteNoteSetlistPrevious, 100)->Action == RemoteAction::SetlistPrevious);
}
