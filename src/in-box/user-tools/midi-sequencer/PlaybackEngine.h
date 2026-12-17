// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The playback engine. It hands each message to the service with the time it's due, a short time
// ahead, and the service sends it then (section 8 of the design). A message handed over can't be
// taken back, so a mute or an edit is heard one look-ahead later.
//
// No XAML and no MIDI connections of its own: it sends through IEngineOutput and tells time
// through EngineClock, so the tests drive it with a fake clock and record what it sends.
//
// Threading: the UI thread calls Play, Stop, SetSequence and the setters. The engine's own thread
// calls Sweep. One lock guards the engine's state. While it's held, the engine calls into the app
// only through IEngineOutput::Send and the destination lookup, and neither may call back into the
// engine. Each time the lock is let go, the engine calls IEngineOutput::Flush, so the messages it
// sent while holding it leave together.

#include <sal.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "SequenceModel.h"
#include "SequenceArpeggiator.h"
#include "SequenceRender.h"
#include "GeneratorListen.h"
#include "LiveTranspose.h"
#include "LiveTempo.h"
#include "LiveChords.h"
#include "KeepPlayedNotes.h"
#include "PerformanceRecorder.h"
#include "SceneThen.h"
#include "GeneratorControls.h"
#include "HeardRecord.h"
#include "PerformanceEffects.h"

#include "ClockFollower.h"
#include "MidiTimeCode.h"

namespace midisequencer
{
    class IEngineOutput
    {
    public:
        virtual ~IEngineOutput() = default;

        // The group and channel are already in the words. A timestamp of 0 means now. The output
        // may keep a message until Flush, so it can send several at once, but it keeps their order.
        virtual void Send(
            _In_ EndpointRef const& endpoint,
            _In_ uint64_t timestamp,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount) noexcept = 0;

        // Sends whatever Send kept. The engine calls it after it lets go of its lock, never while
        // holding it.
        virtual void Flush() noexcept {}
    };

    // The engine's lock. Letting go of it flushes the output, so everything sent while it was held
    // leaves together, and nothing is left waiting. It works with std::scoped_lock.
    class EngineLock final
    {
    public:
        explicit EngineLock(_In_ IEngineOutput& output) noexcept :
            m_output(output)
        {
        }

        EngineLock(EngineLock const&) = delete;
        EngineLock& operator=(EngineLock const&) = delete;

        void lock() { m_mutex.lock(); }
        bool try_lock() { return m_mutex.try_lock(); }

        void unlock() noexcept
        {
            m_mutex.unlock();
            m_output.Flush();
        }

    private:
        std::mutex m_mutex{};
        IEngineOutput& m_output;
    };

    struct EngineClock
    {
        std::function<uint64_t()> Now{};
        uint64_t TicksPerSecond{ 10000000 };
    };

    // What the app knows about a destination: what it speaks, and how early to send to it (from
    // MIDI Settings, or worked out by the transport). The engine sends that much early itself,
    // because the in-box service doesn't.
    struct DestinationInfo
    {
        bool SpeaksMidi2{ true };
        uint32_t OffsetMicroseconds{ 0 };

        // How often a ramp may be sent to the device, from MIDI Settings. 0 when it has none.
        uint32_t AutomationIntervalMilliseconds{ 0 };
    };

    struct MetronomeSettings
    {
        bool Enabled{ false };
        EndpointRef Endpoint{};
        uint8_t Group{ 0 };
        uint8_t Channel{ 9 };       // counted from 0, so channel 10
        uint8_t Note{ 37 };         // General MIDI side stick
        uint16_t FirstBeatVelocity{ 0xFFFF };
        uint16_t OtherBeatVelocity{ 0xB332 };
    };

    struct ClockOutput
    {
        EndpointRef Endpoint{};
        uint8_t Group{ 0 };

        // Positive sends later, negative sends earlier, to line up a device that's slow or quick.
        int32_t OffsetMicroseconds{ 0 };

        // What it gets. A device that only wants some of it can go without the rest.
        bool SendClock{ true };
        bool SendStartStop{ true };
        bool SendSongPosition{ true };

        // A MIDI 2.0 Set Tempo message at each change, and on each beat of a ramp, so the device
        // knows the tempo before the pulses show it. Only sent to a destination that speaks MIDI 2.0.
        bool SendTempo{ false };
    };

    // MIDI Time Code, for video and lighting gear. It counts the time on the wall from the top of
    // the sequence, starting at Start, so tempo changes don't change it.
    struct TimeCodeOutput
    {
        EndpointRef Endpoint{};
        uint8_t Group{ 0 };
        midiapp::MidiTimeCodeFrameRate Rate{ midiapp::MidiTimeCodeFrameRate::Frames30 };
        midiapp::MidiTimeCodePosition Start{};

        // Positive sends later, negative sends earlier.
        int32_t OffsetMicroseconds{ 0 };
    };

    struct EngineSettings
    {
        uint32_t LookAheadMicroseconds{ 40000 };
        uint32_t SweepMicroseconds{ 5000 };
        MetronomeSettings Metronome{};
        std::vector<ClockOutput> ClockOutputs{};
        std::vector<TimeCodeOutput> TimeCodeOutputs{};

        // The timeline loop. Playback that reaches LoopEnd carries on from LoopStart.
        bool LoopEnabled{ false };
        int64_t LoopStart{ 0 };
        int64_t LoopEnd{ 0 };

        // While following another device's clock: when its pulses stop coming, keep playing at
        // the last tempo they set instead of stopping. Its Stop still stops playback.
        bool FollowKeepsPlaying{ false };
    };

    struct EngineCounters
    {
        uint64_t MessagesSent{ 0 };

        // Messages a MIDI 1.0 destination can't be sent.
        uint64_t MessagesDropped{ 0 };

        uint64_t Sweeps{ 0 };

        // Times the timeline loop went back to its start.
        uint64_t LoopPasses{ 0 };
    };

    // What a track plays: its timeline, a clip launched from the launcher, or nothing.
    enum class TrackPlayMode : uint8_t
    {
        Timeline = 0,
        Clip = 1,
        Stopped = 2,
    };

    // Launch quantization: 0 is immediately, a positive value is a grid in ticks, and a negative
    // value is that many bars (so -1 is the next bar line, whatever the meter).
    using LaunchQuantize = int64_t;

    // What a track has been rendered to play. That runs ahead of what's heard, by up to the
    // look-ahead plus the device lead, so it's what launching, Freeze and stopping at the end of
    // the song follow, not what's drawn.
    struct TrackLaunchPlay
    {
        TrackPlayMode Mode{ TrackPlayMode::Timeline };
        std::wstring ClipId{};
        int32_t Slot{ -1 };
        bool Pending{ false };

        bool Plays(_In_ std::wstring const& clipId, _In_ size_t slot) const noexcept
        {
            return Mode == TrackPlayMode::Clip && !clipId.empty() && ClipId == clipId && (Slot < 0 || static_cast<size_t>(Slot) == slot);
        }
    };

    // One track's launcher state, for drawing: what's heard now. A launch already rendered but
    // not heard yet still shows as pending. Ticks are on the timeline.
    struct TrackLaunchView
    {
        std::wstring TrackId{};
        TrackPlayMode Mode{ TrackPlayMode::Timeline };
        std::wstring ClipId{};

        // The launcher slot the clip was launched from, or -1. A clip can sit in several slots.
        int32_t Slot{ -1 };

        // How far through its clip a launched clip is, 0 to 1.
        double Progress{ 0 };

        // How many times it has gone round since it was launched.
        uint64_t Pass{ 0 };

        bool Pending{ false };
        TrackPlayMode PendingMode{ TrackPlayMode::Timeline };
        std::wstring PendingClipId{};
        int32_t PendingSlot{ -1 };
        int64_t PendingTick{ 0 };

        // Whether the slot holding this clip is the one playing, or the one waiting to. A launch
        // that named no slot counts for every slot that holds the clip.
        bool Plays(_In_ std::wstring const& clipId, _In_ size_t slot) const noexcept
        {
            return Mode == TrackPlayMode::Clip && !clipId.empty() && ClipId == clipId && (Slot < 0 || static_cast<size_t>(Slot) == slot);
        }

        bool Queues(_In_ std::wstring const& clipId, _In_ size_t slot) const noexcept
        {
            return Pending && PendingMode == TrackPlayMode::Clip && !clipId.empty() && PendingClipId == clipId && (PendingSlot < 0 || static_cast<size_t>(PendingSlot) == slot);
        }

        TrackLaunchPlay Rendered{};
    };

    // A note an arpeggiator played from the keys held, as it was handed over: what recording and
    // Capture keep, instead of the keys. The words are as rendered, before the destination.
    struct ArpeggiatedNote
    {
        std::wstring TrackId{};
        uint64_t Timestamp{ 0 };
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };
    };

    // The live tempo now (design section 77), for the tempo display and the stage view. Tempos are
    // as heard, with the tempo scale (Half tempo, Double tempo, the speed) in them.
    struct LiveTempoView
    {
        // The latest one asked for, which may wait for the next beat.
        TempoScale Scale{ TempoScale::Normal };

        // A tempo of its own plays now, or is about to, in place of the song's.
        bool Live{ false };

        // A ramp, or a tempo that starts at the next bar, still to come, and where it ends up.
        bool Ramping{ false };
        double TargetBeatsPerMinute{ 0 };

        double BeatsPerMinute{ 120.0 };
    };

    // Where Tempo to… would ramp: from the next bar line that hasn't been handed over (or the one at
    // or after the playhead while stopped) to that many bars on, on the timeline, starting from the
    // tempo playing there in the song's terms. Factor is Half tempo's or Double tempo's there.
    struct TempoRampPlan
    {
        int64_t StartTick{ 0 };
        int64_t EndTick{ 0 };
        double FromBeatsPerMinute{ 120.0 };
        double Factor{ 1.0 };
    };

    class PlaybackEngine
    {
    public:
        PlaybackEngine(_In_ IEngineOutput& output, _In_ EngineClock clock);
        ~PlaybackEngine();

        PlaybackEngine(PlaybackEngine const&) = delete;
        PlaybackEngine& operator=(PlaybackEngine const&) = delete;

        // The engine plays a snapshot. The app publishes a new one after each edit.
        void SetSequence(_In_ std::shared_ptr<Sequence const> sequence);
        void SetSettings(_In_ EngineSettings const& settings);

        // What a destination speaks on a group, and how early to send to it. A track's own
        // protocol choice overrides what this says.
        void SetDestinationLookup(_In_ std::function<DestinationInfo(EndpointRef const&, uint8_t group)> lookup);

        // Sends each track's start-up messages and, part way in, the program, controllers and
        // pitch bend each channel would have by then, then starts.
        void Play(_In_ int64_t fromTick);

        // Ends every note it started and sends sustain off and all notes off on each channel it
        // used, now and again one look-ahead later, for the notes already handed over.
        void Stop();

        // Where playback starts next while stopped, so it follows the playhead. A clip launched
        // while stopped starts from here too. Does nothing while playing or following a clock.
        void Locate(_In_ int64_t tick);

        bool IsPlaying() const;
        int64_t PositionTick() const;

        // Where on the timeline a moment was, for recording: a message's timestamp, worked out
        // with the tempo map and any loop the playback went round. -1 when not playing.
        int64_t TickAtTime(_In_ uint64_t timestamp) const;

        // The launcher. A launch or a stop waits for the next quantize point that hasn't been
        // handed over yet. Launching while stopped starts playback with the clip.
        void LaunchClip(_In_ std::wstring const& trackId, _In_ std::wstring const& clipId, _In_ LaunchQuantize quantize, _In_ int32_t slot = -1);
        void StopTrack(_In_ std::wstring const& trackId, _In_ LaunchQuantize quantize);

        // A scene: a clip for each track, or none to stop it, all at once. Launched while
        // stopped, the scene starts playback and every clip in it starts together.
        struct SceneLaunch
        {
            std::wstring TrackId{};
            std::wstring ClipId{};
        };

        // The scene's name goes into a performance being recorded, where the scene takes over.
        // The scene's Then (design section 71) starts counting where it takes over, or at Play,
        // in place of the last scene's.
        void LaunchScene(_In_ std::vector<SceneLaunch> const& launches, _In_ LaunchQuantize quantize, _In_ int32_t slot, _In_ std::wstring const& sceneName = {});

        // The scene launched last and its Then: where it goes, in how many bars, and how far
        // through. A Then launches its scene exactly where it's due, as a launch by hand
        // quantized to that point would, and the new scene's Then takes over from there. Back to
        // timeline for every track ends it; Stop pauses it, and Play or a jump starts it again
        // with the launched clips. Any thread.
        //
        // SceneThenState is what's heard, for the screen: a Then takes over in the render a
        // little before anyone hears it, so until it's heard this is still the scene before it,
        // counting down to where the Then takes over. RenderedSceneThenState is what the render
        // has done already, for planning ahead (performance states). PlaybackEngineLaunchHeard.cpp.
        SceneThenView SceneThenState() const;
        SceneThenView RenderedSceneThenState() const;

        // Performance states (design section 80, PlaybackEngineSceneThen.cpp). Where the playhead
        // is as an unwrapped tick (where Play starts, while stopped); how many ticks ahead of it a
        // change to the sequence has to be made to be heard from a place: what's handed over
        // already and 50 ms more for the window's next look (0 while stopped); and the first bar
        // line nothing has been handed over at yet, unwrapped, the loop's end counting as one
        // (where Play starts, while stopped). Any thread.
        int64_t UnwrappedPositionTick() const;
        int64_t StateRecallLead() const;
        int64_t NextUnplayedBar() const;

        // A "State" marker with the state's name in a performance being recorded, at the first
        // place nothing has been handed over at yet. Nothing while stopped.
        void MarkPerformanceState(_In_ std::wstring const& name);

        // Back to the timeline at the next quantize point. An empty id means every track.
        void ReturnToTimeline(_In_ std::wstring const& trackId, _In_ LaunchQuantize quantize);

        std::vector<TrackLaunchView> LaunchState() const;

        // The same at an exact place, for recording into a slot. Places here are unwrapped ticks,
        // which keep counting when the timeline loop goes round. A place already handed over moves
        // to the first one that isn't.
        int64_t NextLaunchPoint(_In_ LaunchQuantize quantize) const;
        void LaunchClipAt(_In_ std::wstring const& trackId, _In_ std::wstring const& clipId, _In_ int64_t unwrappedTick, _In_ int32_t slot = -1);
        void StopTrackAt(_In_ std::wstring const& trackId, _In_ int64_t unwrappedTick);

        // Where on the unwrapped timeline a moment was. -1 when not playing.
        int64_t UnwrappedTickAtTime(_In_ uint64_t timestamp) const;

        // Following another device's clock. While it's on, the app hands over what that device
        // sends, with the time each message arrived: its pulses set the tempo, and its Start,
        // Continue, Stop and song position run the transport. Play does nothing then, the loop is
        // off, and playback stops when the pulses stop coming, unless FollowKeepsPlaying is set.
        void SetFollowing(_In_ bool following);
        bool IsFollowing() const;
        void FollowPulse(_In_ uint64_t timestamp);
        void FollowStart(_In_ uint64_t timestamp);
        void FollowContinue(_In_ uint64_t timestamp);
        void FollowStop(_In_ uint64_t timestamp);
        void FollowSongPosition(_In_ uint64_t timestamp, _In_ uint32_t sixteenths);

        // The tempo of the clock being followed, or 0 while it isn't sending.
        double FollowedBeatsPerMinute() const;

        // The tempo playback keeps to after the followed clock stopped coming, or 0 while it
        // isn't doing that.
        double KeptBeatsPerMinute() const;

        // Keys played on the source of a track, for an arpeggiator on it that plays what's held.
        // Any thread. Stopping playback ends what was latched.
        void PressKey(_In_ std::wstring const& trackId, _In_ uint8_t number, _In_ uint16_t velocity);
        void ReleaseKey(_In_ std::wstring const& trackId, _In_ uint8_t number);

        // For a track that stopped listening, so a key that went up unheard doesn't stay down.
        void ForgetKeys(_In_ std::wstring const& trackId);

        // The keys held down on a track's source now, in the order they went down, or the ones
        // latched (kept after they went up). The arpeggiator's panel draws them. Any thread.
        std::vector<HeldNote> KeysHeld(_In_ std::wstring const& trackId, _In_ bool latched) const;

        // Whether an arpeggiator that plays held keys was playing on the track at the last sweep,
        // so what's played on its source goes to the arpeggiator, not straight out. Any thread.
        bool IsArpeggiating(_In_ std::wstring const& trackId) const;

        // What arpeggiators played since the last call, oldest first. Any thread.
        std::vector<ArpeggiatedNote> TakeArpeggiated();

        // Tracks being recorded: what each plays from a launched clip, a generator's notes as it
        // makes them included, is kept for its take, merged with what comes in on its source. Its
        // timeline isn't kept: that's already in the sequence. Any thread.
        void SetRecordedTracks(_In_ std::unordered_set<std::wstring> trackIds);

        // What those tracks played since the last call, oldest first, as rendered for their
        // destinations. One with no words marks where a launch or a stop cut the track's launched
        // clip off (RecordingTake::CutPlayed). Any thread.
        std::vector<ArpeggiatedNote> TakePlayed();

        // How hard each track's notes play between two times: the highest velocity, from 0 to 1,
        // of the notes it holds then, timed as the device gets them. A note counts from its note
        // on to its note off and no longer: how long the sound rings on is up to the device, and
        // nothing here knows it. Tracks holding nothing aren't listed. Any thread.
        std::vector<std::pair<std::wstring, float>> HeldNoteLevels(_In_ uint64_t from, _In_ uint64_t to) const;

        // Hands over everything due before now plus the look-ahead.
        void Sweep();

        // Live transpose (design section 66). A key on the transpose keyboard, with the time it
        // was pressed, sets how many semitones tracks with Transpose on are moved, while the
        // sequence's live transpose switch is on. It takes effect as the settings say: right away,
        // at the next beat or at the next bar, unless rightAway asks for now (Back to no
        // transpose). While stopped, it's the amount the next Play starts with. Stop goes back to
        // 0. Notes already sounding keep their pitch, and each note's end goes to the note it
        // started. Any thread; a timestamp of 0 means now.
        void SetTransposeAmount(_In_ uint64_t timestamp, _In_ int32_t amount, _In_ bool rightAway = false);
        void SetTransposeSettings(_In_ LiveTransposeSettings const& settings);

        // The amount in effect now while playing, or the one waiting for Play while stopped.
        int32_t TransposeAmount() const;

        // Chords from the keyboard (design section 69). A chord played on the transpose keyboard
        // in Chords, with the time it was played, replaces the Key and chords row's chord for
        // every track while playing; nothing goes back to the row. It takes effect as the
        // transpose settings say, or right away when rightAway asks, but never inside what's
        // already been handed over. Notes made from the chord before it end where it takes
        // over. While stopped, it's the chord the next Play starts with. Stop goes back to the
        // row. Any thread; a timestamp of 0 means now.
        void SetLiveChord(_In_ uint64_t timestamp, _In_ std::optional<KeyboardChord> const& chord, _In_ bool rightAway = false);

        // The chord in effect now while playing, or the one waiting for Play while stopped.
        std::optional<KeyboardChord> LiveChord() const;

        // Keep played notes in (design section 78): the key and the chord where a note played at
        // timestamp lands, with the chord from the keyboard, as written and as live transpose
        // moves them. While stopped, where the next Play starts. Any thread; 0 means now.
        PlayedHarmony PlayedHarmonyAt(_In_ uint64_t timestamp) const;

        // Record performance (design section 68). While a tap is set, everything sent for a track
        // goes into it too, at its beat, with the tempo, meter, key and tags as they play, scene
        // launches, transpose changes and jumps as markers, and Start and Stop. Set while playing,
        // it starts with a Start now and what each channel has by now; taken away while playing,
        // the old one gets a Stop. Clock, time code and the metronome never go in. Any thread.
        void SetPerformanceTap(_In_ std::shared_ptr<PerformanceTap> tap);

        // Freeze (design section 72, PlaybackEngineFreeze.cpp). A frozen generator clip keeps
        // playing the pass it's on, on every track that plays it, until it's thawed. Frozen while
        // stopped, it keeps the first pass it plays. Stop doesn't thaw it. Any thread.
        void SetGeneratorFrozen(_In_ std::wstring const& clipId, _In_ bool frozen);
        bool IsGeneratorFrozen(_In_ std::wstring const& clipId) const;

        // The pass a frozen clip keeps playing, once it has played one.
        std::optional<uint64_t> FrozenPass(_In_ std::wstring const& clipId) const;

        void ThawAllGenerators();

        // What a track's listener hears at a clock timestamp, or now when it's 0, for the clip
        // editor's previews while playing (HeardRecord.h, PlaybackEngineHeard.cpp): the clip, the
        // live transpose, the chord from the keyboard, Fill and the frozen passes it was rendered
        // with. Only stretches since the last start, jump or stop count. Never waits on playback.
        // Any thread.
        HeardLookup HeardAt(_In_ std::wstring const& trackId, _In_ uint64_t timestamp = 0) const noexcept;

        // Performance effects (design section 74, PlaybackEngineEffects.cpp): what the effect
        // buttons held now ask for. Repeat starts at the next slice on the grid and plays the last
        // slice each track with Effects on played, again and again; Half time starts at the next beat
        // and plays those tracks at half speed; letting go goes back to the music where it is now,
        // at the next sixteenth note. Fill plays every pattern's fill steps from the next
        // sixteenth note, on the same tracks. Nothing already handed over changes, and each note's end
        // goes to its start. While stopped, only Fill is kept, for the next Play. Any thread.
        void SetPerformanceEffects(_In_ EffectsNow const& effects);

        // Intensity (design section 75): the percent, 0 to 150, the velocity of every note on is
        // scaled by as it's sent, on tracks that follow Intensity. SetSequence takes the
        // sequence's; this changes it in between, from the next message sent. Any thread.
        void SetIntensity(_In_ int32_t percent);

        // Live tempo (design section 77, PlaybackEngineLiveTempo.cpp). Tempo to… ramps to a tempo
        // as heard over a number of bars, from the next bar line that hasn't been handed over, and
        // holds it there; Back to song tempo goes back to the song's own at the next bar line. The
        // tempo scale (Half tempo and Double tempo are 50 and 200 percent of it, and the speed
        // control picks 10 to 400 percent) plays the whole song at that share of its tempo from the
        // next beat (or right away while stopped). None of it changes the sequence. The clock
        // outputs and a performance being recorded follow it; time code keeps counting the time on
        // the wall. A jump carries the tempo and a ramp under way along, Stop goes back to the
        // song's tempo, and the scale stays until it's put back to 100 percent. Each does nothing
        // while following another device's clock; Tempo to… and Back to song tempo do nothing while
        // stopped, and return false then. Any thread.
        bool RampTempo(_In_ double beatsPerMinute, _In_ int32_t bars);
        bool ReturnToSongTempo();
        void SetTempoScale(_In_ TempoScale scale);
        LiveTempoView LiveTempoState() const;

        // Where Tempo to… would ramp. Nothing while following another device's clock.
        std::optional<TempoRampPlan> PlanTempoRamp(_In_ int32_t bars) const;

        // Starts and stops the engine's own thread, which calls Sweep every few milliseconds.
        void StartThread();
        void StopThread() noexcept;

        EngineCounters Counters() const;

    private:
        // A note that's been started. Its end goes to the service only once it's due within the
        // look-ahead: a message handed over can't be taken back, and an end sent early would cut
        // the next note of the same pitch after a restart or a launch.
        struct SoundingNote
        {
            std::wstring TrackId{};
            EndpointRef Endpoint{};
            uint32_t OffWords[2]{};
            uint8_t WordCount{ 2 };
            uint64_t OnTimestamp{ 0 };
            uint64_t OffTimestamp{ 0 };

            // How much earlier than its beat it was sent, in clock ticks, already taken off both
            // timestamps: the device's offset, less the track's playback offset. Negative when the
            // track plays later than the beat.
            int64_t Lead{ 0 };

            // How hard it was played, 0 to 65535, for the mixer's meter.
            uint16_t Velocity{ 0 };

            bool HandedOver{ false };

            // Made from a chord the Key and chords row has: a chord from the keyboard ends it.
            bool ReadsChords{ false };
        };

        struct ChannelKey
        {
            EndpointRef Endpoint{};
            uint8_t Group{ 0 };
            uint8_t Channel{ 0 };
            bool Midi2{ true };
        };

        // A stretch of playback with one mapping from ticks to time. Playback starts one, and each
        // time the loop goes round another begins at the loop start. Unwrapped ticks keep counting
        // across loops, which is what launched clips use so they don't jump when the loop does.
        struct Segment
        {
            int64_t StartTick{ 0 };
            uint64_t StartTimestamp{ 0 };
            double StartSeconds{ 0 };
            int64_t UnwrappedStart{ 0 };

            // The tempo map it played with, once it's in the history: a live tempo can give each
            // stretch its own (design section 77). Empty for the stretch playing now.
            std::shared_ptr<TempoMap const> Tempo{};
        };

        struct TrackLaunch
        {
            TrackPlayMode Mode{ TrackPlayMode::Timeline };
            std::wstring ClipId{};
            int32_t Slot{ -1 };
            int64_t ClipStartUnwrapped{ 0 };

            bool Pending{ false };
            TrackPlayMode PendingMode{ TrackPlayMode::Timeline };
            std::wstring PendingClipId{};
            int32_t PendingSlot{ -1 };
            int64_t PendingAtUnwrapped{ 0 };

            // What played before the last switch the render made, for the screen until the
            // switch is heard (PlaybackEngineLaunchHeard.cpp).
            bool Replaced{ false };
            int64_t ReplacedAtUnwrapped{ 0 };
            TrackPlayMode HeardMode{ TrackPlayMode::Timeline };
            std::wstring HeardClipId{};
            int32_t HeardSlot{ -1 };
            int64_t HeardClipStartUnwrapped{ 0 };
        };

        uint64_t TimestampAtTick(_In_ int64_t tick) const noexcept;
        uint64_t EarlierBy(_In_ uint64_t timestamp, _In_ int64_t microseconds) const noexcept;
        int64_t ClockLeadMicroseconds(_In_ ClockOutput const& output) const;
        int64_t TimeCodeLeadMicroseconds(_In_ TimeCodeOutput const& output) const;
        uint64_t LongestLeadMicroseconds() const;
        int64_t TickAtTimestamp(_In_ uint64_t timestamp) const noexcept;
        double SecondsAtTimestamp(_In_ uint64_t timestamp) const noexcept;
        int64_t TickAtTimeLocked(_In_ uint64_t timestamp) const;
        int64_t Unwrap(_In_ int64_t tick) const noexcept { return m_segment.UnwrappedStart + (tick - m_segment.StartTick); }
        int64_t Wrap(_In_ int64_t unwrapped) const noexcept { return m_segment.StartTick + (unwrapped - m_segment.UnwrappedStart); }
        int64_t SegmentEnd() const noexcept;
        int64_t QuantizePoint(_In_ LaunchQuantize quantize) const;
        int64_t FurthestRendered() const noexcept;
        void QueueLaunch(_In_ std::wstring const& trackId, _In_ TrackPlayMode mode, _In_ std::wstring const& clipId, _In_ LaunchQuantize quantize, _In_ int32_t slot);
        void QueueLaunchAt(_In_ std::wstring const& trackId, _In_ TrackPlayMode mode, _In_ std::wstring const& clipId, _In_ int64_t unwrappedTick, _In_ int32_t slot);
        void KeepHeardLaunchLocked(_Inout_ TrackLaunch& state, _In_ int64_t switchUnwrapped, _In_ uint64_t now) noexcept;

        DestinationInfo LookupDestination(_In_ TrackDestination const& destination) const;
        DestinationInfo LookupDestination(_In_ EndpointRef const& endpoint, _In_ uint8_t group) const;

        // How much earlier than the beat a track's messages go: its device's offset, less the
        // track's playback offset. Negative means later.
        static int64_t TrackLeadMicroseconds(_In_ Track const& track, _In_ DestinationInfo const& info) noexcept;
        bool IsAudible(_In_ Track const& track, _In_ bool anySolo, _In_ bool insideSoloedFolder, _In_ bool insideMutedFolder) const noexcept;

        void SendTo(_In_ EndpointRef const& endpoint, _In_ bool midi2, _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount);
        void RememberChannel(_In_ EndpointRef const& endpoint, _In_ bool midi2, _In_ uint32_t word0);
        // The beat is the time a performance being recorded keeps them at. Not sending only records.
        void SendStartup(_In_ Track const& track, _In_ uint64_t timestamp, _In_ uint64_t beat, _In_ bool send = true);
        void SendChase(_In_ Track const& track, _In_ int64_t fromTick, _In_ uint64_t timestamp, _In_ uint64_t beat, _Inout_opt_ size_t* passesLeft = nullptr, _In_ bool send = true);
        void SweepTracks(_In_ std::vector<Track> const& tracks, _In_ uint64_t now, _In_ bool anySolo, _In_ bool insideSoloedFolder, _In_ bool insideMutedFolder);
        void SweepTrack(_In_ Track const& track, _In_ uint64_t now, _In_ bool audible);
        void RenderMode(_In_ Track const& track, _In_ TrackLaunch const& state, _In_ int64_t fromUnwrapped, _In_ int64_t toUnwrapped, _In_ RenderOptions const& options, _Inout_ std::vector<RenderedMessage>& messages);

        // What a track plays now during [fromUnwrapped, toUnwrapped): its timeline or the clip
        // launched on it. And a number for what's launched and where the loop has got to.
        void HearLive(_In_ Track const& track, _In_ int64_t fromUnwrapped, _In_ int64_t toUnwrapped, _Inout_ std::vector<Note>& heard);
        uint64_t HearingEpoch() const noexcept;
        void SendRendered(_In_ Track const& track, _In_ DestinationInfo const& info, _In_ int64_t clampOffsAt, _In_ uint64_t now, _Inout_ std::vector<RenderedMessage>& messages);

        // Live transpose. The amount at an unwrapped tick, the first change after one (or until
        // when there's none), whether a track is moved, and the move itself, made once, just
        // before what a track rendered is recorded and sent.
        int32_t TransposeAt(_In_ int64_t unwrapped) const noexcept;
        int64_t NextTransposeChange(_In_ int64_t afterUnwrapped, _In_ int64_t until) const noexcept;
        bool TransposesTrack(_In_ Track const& track) const noexcept;
        void MoveForLiveTranspose(_In_ std::wstring const& trackId, _In_ bool transposes, _In_ int32_t amount, _Inout_ std::vector<RenderedMessage>& messages);
        void ResetTransposeLocked(_In_ int32_t amount);

        // A transpose marker for a performance being recorded: the semitones, or by scale steps
        // (design section 70) the steps in the scale at a tick.
        PerformanceEvent TransposeMarker(_In_ int32_t amount, _In_ int64_t tick) const;

        // Chords from the keyboard. A chord and the unwrapped tick it takes effect at; the one in
        // effect at a tick; where the next change after one is (or until); the options a piece
        // of a track is rendered with; and ending the notes made from the old chord.
        struct LiveChordChange
        {
            int64_t AtUnwrapped{ 0 };
            std::optional<KeyboardChord> Chord{};
        };

        LiveChordChange const& LiveChordAt(_In_ int64_t unwrapped) const noexcept;
        int64_t NextLiveChordChange(_In_ int64_t afterUnwrapped, _In_ int64_t until) const noexcept;
        void SetLiveChordOptions(_In_ int64_t pieceUnwrapped, _Inout_ RenderOptions& options) const;
        void EndChordNotesAt(_In_ int64_t unwrapped);
        void ResetLiveChordLocked(_In_ std::optional<KeyboardChord> chord);
        PerformanceEvent LiveChordMarker(_In_ std::optional<KeyboardChord> const& chord, _In_ int64_t tick) const;

        // A scene's Then (PlaybackEngineSceneThen.cpp). The scene launched last, by id so an edit
        // that moves it doesn't lose it, where it started (unwrapped and on the timeline), the
        // random number Random uses, and the plan worked out from them: where it goes and the
        // unwrapped tick it goes there.
        struct SceneFollow
        {
            std::wstring SceneId{};
            int32_t Slot{ -1 };
            bool Started{ false };
            int64_t StartUnwrapped{ 0 };
            int64_t StartTick{ 0 };
            uint32_t Draw{ 0 };
            bool Counting{ false };
            SceneThenTarget Target{};
            int64_t AtUnwrapped{ 0 };
        };

        void FollowSceneLocked(_In_ int32_t slot, _In_ bool started, _In_ int64_t startUnwrapped);
        void RestartSceneThenLocked();
        void PlanSceneThenLocked();
        void FireSceneThenIfDue(_In_ uint64_t now);
        SceneLoop PlaybackLoop() const noexcept;

        // What the screen shows of a scene's Then (PlaybackEngineLaunchHeard.cpp): the scene
        // followed before the last Then the render made, counting to where that Then takes over,
        // until it's heard. A launch by hand, Back to timeline, Play, a jump and Stop show at
        // once, as before.
        struct SceneFollowHeard
        {
            bool Replaced{ false };
            int64_t AtUnwrapped{ 0 };
            SceneFollow Follow{};
            uint64_t Launches{ 0 };
            bool ByThen{ false };
        };

        void KeepHeardSceneLocked(_In_ int64_t switchUnwrapped, _In_ uint64_t now);
        SceneThenView SceneThenViewLocked(_In_ SceneFollow const& follow, _In_ uint64_t launches, _In_ bool byThen) const;

        // Performance states: the place, wrapped, a change made now is heard from at the earliest.
        int64_t StateRecallHorizonLocked() const;

        // A tick on the timeline for an unwrapped one at or a little past the loop's end.
        int64_t WrapAhead(_In_ int64_t unwrapped) const noexcept;

        // Performance effects (PlaybackEngineEffects.cpp). A change of time effect at the unwrapped
        // tick it takes effect; what one track with Effects on is doing (its anchor is where it started
        // on that track, and a repeat keeps the slice it plays); and what it played lately, which
        // a repeat takes its slice from.
        struct TimeEffectChange
        {
            int64_t AtUnwrapped{ std::numeric_limits<int64_t>::min() };
            TimeEffect Time{ TimeEffect::None };
        };

        struct TrackEffectRun
        {
            TimeEffect Time{ TimeEffect::None };
            int64_t Start{ std::numeric_limits<int64_t>::min() };
            int64_t Anchor{ 0 };
            int64_t SliceLength{ 0 };
            std::vector<RenderedMessage> Slice{};
        };

        bool EffectsTrack(_In_ Track const& track) const noexcept;
        TimeEffectChange const& TimeEffectAt(_In_ int64_t unwrapped) const noexcept;
        int64_t NextTimeEffectChange(_In_ int64_t afterUnwrapped, _In_ int64_t until) const noexcept;
        bool FillAt(_In_ int64_t unwrapped) const noexcept;
        int64_t NextFillChange(_In_ int64_t afterUnwrapped, _In_ int64_t until) const noexcept;
        bool StartEffectRunIfDue(_In_ Track const& track, _In_ int64_t unwrapped, _In_ int64_t leadMicroseconds);
        void ReanchorEffect(_In_ std::wstring const& trackId, _In_ int64_t unwrapped);
        void RenderEffect(_In_ Track const& track, _In_ TrackLaunch const& state, _In_ int64_t fromUnwrapped, _In_ int64_t toUnwrapped, _In_ RenderOptions const& options, _Inout_ std::vector<RenderedMessage>& messages);
        void RenderUnwrapped(_In_ Track const& track, _In_ TrackLaunch const& state, _In_ int64_t fromUnwrapped, _In_ int64_t toUnwrapped, _In_ RenderOptions const& options, _Inout_ std::vector<RenderedMessage>& messages);
        void KeepEffectPlayed(_In_ Track const& track, _In_ std::vector<RenderedMessage> const& messages, _In_ int64_t untilUnwrapped);
        void EndTrackNotesAt(_In_ std::wstring const& trackId, _In_ uint64_t timestamp);
        void ResetEffectsLocked();
        PerformanceEvent EffectMarker(_In_ PerformanceEffect effect) const;

        // Live tempo (PlaybackEngineLiveTempo.cpp). The tempo map this stretch of playback plays,
        // made again whenever the live tempo, the sequence or the stretch changes; the first tick a
        // change of tempo can start at; the next bar line and beat from a tick; and folding a long
        // list of changes into one point.
        void RebuildTempoLocked();
        int64_t LiveTempoEarliestLocked() const;
        int64_t NextBarLocked(_In_ int64_t tick) const;
        int64_t NextBeatLocked(_In_ int64_t tick) const;
        TempoRampPlan PlanTempoRampLocked(_In_ int32_t bars, _Out_ int64_t& startUnwrapped) const;
        void FoldLiveTempoIfLongLocked();

        void QueueNoteOff(
            _In_ std::wstring const& trackId,
            _In_ EndpointRef const& endpoint,
            _In_ bool midi2,
            _In_ uint64_t onTimestamp,
            _In_ uint64_t offTimestamp,
            _In_ int64_t lead,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount,
            _In_ uint64_t limit,
            _In_ uint16_t velocity = 0,
            _In_ bool readsChords = false);
        void SendDueNoteOffs(_In_ uint64_t limit);
        uint64_t LookAheadTicks() const noexcept;

        // Record performance. A message for a track, a note's end as it's handed over, anything
        // else, and the tempo, meter and key in effect at a tick. SweepPerformance adds what the
        // music passes up to the look-ahead: tempo changes, meter, key, tags and waiting markers.
        void TapMessage(_In_ Track const& track, _In_ uint64_t beat, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount);
        void TapNoteOff(_In_ SoundingNote const& note);
        void TapEvent(_In_ PerformanceEvent&& event);
        void TapStateAt(_In_ int64_t tick, _In_ uint64_t timestamp);
        void TapAllChannels(_In_ uint64_t timestamp);
        void SweepPerformance(_In_ uint64_t now);
        void SweepMetronome(_In_ uint64_t now);
        void SweepClockOutputs(_In_ uint64_t now);
        void SendTempoChanges(_In_ int64_t fromTick, _In_ int64_t toTick, _In_ std::vector<int64_t> const& leads);
        void LocateTimeCode(_In_ uint64_t timestamp);
        void SendFullFrame(_In_ TimeCodeOutput const& output, _In_ uint64_t timestamp, _In_ double seconds);
        void SweepTimeCodeOutputs(_In_ uint64_t now);
        void WrapLoopIfDue(_In_ uint64_t now);
        void SendSilence(_In_ uint64_t timestamp);
        bool StartLocked(_In_ int64_t fromTick, _In_ uint64_t startTimestamp, _In_ bool jumping);
        void StopLocked();
        bool StartFollowedLocked(_In_ int64_t tick, _In_ uint64_t timestamp, _In_ bool jumping);
        uint64_t FollowedPulseInterval(_In_ int64_t tick) const noexcept;
        uint64_t FollowPatience() const noexcept;
        uint64_t PlanUntil(_In_ uint64_t horizon) const noexcept;
        void ThreadMain() noexcept;

        IEngineOutput& m_output;
        EngineClock m_clock{};

        // After m_output, which it flushes.
        mutable EngineLock m_lock{ m_output };

        std::shared_ptr<Sequence const> m_sequence{};
        TempoMap m_tempo{};
        double m_fastestTempo{ 120.0 };
        EngineSettings m_settings{};
        std::function<DestinationInfo(EndpointRef const&, uint8_t)> m_lookup{};

        bool m_playing{ false };
        Segment m_segment{};

        // The segments before this one, newest last, so a message recorded just before the loop
        // went round still lands where it was played.
        std::vector<Segment> m_history{};

        // How far each track, the metronome and the clock outputs have been handed over.
        std::unordered_map<std::wstring, int64_t> m_renderedUntil{};
        int64_t m_metronomeUntil{ 0 };
        int64_t m_clockUntil{ 0 };

        // The tempo the clock outputs were last told, or not a number when they haven't been.
        double m_tempoSent{ std::numeric_limits<double>::quiet_NaN() };

        // The next quarter frame each time code output sends, counted from the top of the
        // sequence, so the same place always gets the same time code. Empty means each output
        // has to be told where it is first.
        std::vector<uint64_t> m_timeCodeNext{};

        std::unordered_map<std::wstring, TrackLaunch> m_launch{};

        // How a generator that listens to a track hears it while playing (HearLive), asked in
        // the timeline's ticks or a launched clip's own.
        TrackHearing m_hearTimeline{};
        TrackHearing m_hearLaunched{};

        // Lanes send where they are again after an edit made while playing, and when a muted
        // track is heard again: each counts edits, and a track remembers the last one it saw.
        uint64_t m_editCount{ 0 };
        std::unordered_map<std::wstring, uint64_t> m_editsSeen{};
        std::unordered_set<std::wstring> m_inaudible{};

        std::vector<SoundingNote> m_sounding{};
        std::vector<ChannelKey> m_channelsUsed{};

        // Keys held on each track's source, and the tracks whose arpeggiator played them in the
        // last sweep.
        std::unordered_map<std::wstring, ArpeggiatorInput> m_keys{};
        std::unordered_set<std::wstring> m_arpeggiating{};
        std::vector<ArpeggiatedNote> m_arpeggiated{};

        // Tracks being recorded, and what they played from launched clips (SetRecordedTracks).
        std::unordered_set<std::wstring> m_recorded{};
        std::vector<ArpeggiatedNote> m_played{};

        // Live transpose: the amount playback started with (or that waits for Play), then each
        // change at the unwrapped tick it takes effect, oldest first.
        int32_t m_transposeBase{ 0 };
        std::vector<std::pair<int64_t, int32_t>> m_transposeChanges{};
        LiveTransposeSettings m_transposeSettings{};

        // For each track, the number each note was last started as, by group, channel and the
        // number it was written with, so a per-note message lands on the note that's sounding. At
        // most 16 groups by 16 channels by 128 notes a track.
        std::unordered_map<std::wstring, std::unordered_map<uint32_t, uint8_t>> m_transposedNotes{};

        // Chords from the keyboard: the chord playback started with (or that waits for Play) and
        // where it began, then each change at the unwrapped tick it takes effect, oldest first.
        LiveChordChange m_liveChordBase{};
        std::vector<LiveChordChange> m_liveChordChanges{};

        // A scene's Then, and plain random numbers for Random and Random other.
        SceneFollow m_sceneFollow{};

        // Every scene launch counted, and whether the last was a Then's (SceneThenView).
        uint64_t m_sceneLaunches{ 0 };
        bool m_sceneLaunchByThen{ false };
        SceneFollowHeard m_sceneHeard{};
        std::minstd_rand m_sceneRandom{ static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) };

        // Generators frozen on a pass, which every render while playing is given.
        FrozenPasses m_frozen{};

        // The heard record (PlaybackEngineHeard.cpp): a ring per track, by track ID, in a book
        // made on the thread that hands over the song, and only when the tracks change, so the
        // sweep never makes one. The sweep reads m_heardBook under m_lock. Readers take
        // m_heardShared under m_heardShareLock, which the sweep never takes, and hold the book,
        // so a ring can't go away under them. The run goes up at each start, jump and stop.
        struct HeardBook
        {
            std::unordered_map<std::wstring, std::shared_ptr<HeardRing>> Rings{};
        };

        void UpdateHeardBookLocked() noexcept;
        HeardRing* HeardRingLocked(_In_ std::wstring const& trackId) const noexcept;
        void WriteHeardLocked(_In_opt_ HeardRing* ring, _In_ TrackLaunch const& state, _In_ int64_t fromUnwrapped, _In_ int64_t toUnwrapped,
            _In_ bool transposes, _In_ RenderOptions const& options) noexcept;

        std::shared_ptr<HeardBook const> m_heardBook{};
        mutable std::mutex m_heardShareLock{};
        std::shared_ptr<HeardBook const> m_heardShared{};
        HeardPins m_heardPins{};
        std::atomic<uint32_t> m_heardRun{ 0 };

        // Intensity, in percent.
        int32_t m_intensity{ 100 };

        // Live tempo: what's played in place of the song's tempo, and the tempo map this stretch
        // of playback plays, the song's with the live tempo over it (m_tempo is made from it).
        LiveTempo m_liveTempo{};
        std::vector<TempoPoint> m_tempoPoints{ TempoPoint{} };

        // Performance effects: what the buttons ask for, the time effect playback started with and
        // each change after it, oldest first, the same for Fill, what each track with Effects on is
        // doing, and what it played lately (unwrapped ticks, before live transpose).
        EffectsNow m_effectsWanted{};
        TimeEffectChange m_timeEffectBase{};
        std::vector<TimeEffectChange> m_timeEffectChanges{};
        bool m_fillBase{ false };
        std::vector<std::pair<int64_t, bool>> m_fillChanges{};
        std::unordered_map<std::wstring, TrackEffectRun> m_effectRuns{};
        std::unordered_map<std::wstring, std::vector<RenderedMessage>> m_effectPlayed{};

        // Record performance: where everything goes, how far through this stretch of playback the
        // tempo, meter, key and tags have gone in, markers waiting for the unwrapped tick they
        // happen at (a launched scene, a transpose change), and the followed clock's tempo last put in.
        std::shared_ptr<PerformanceTap> m_tap{};
        int64_t m_tapUntil{ 0 };
        std::vector<std::pair<int64_t, PerformanceEvent>> m_tapWaiting{};
        double m_tapFollowedBeatsPerMinute{ 0 };
        uint64_t m_tapFollowedPulse{ 0 };

        // Following another device's clock: the pace of its pulses, whether it's running, the
        // number of its next pulse counted from the top (24 a quarter note), and when its last
        // pulse came. The music is anchored at that pulse and moves on at the pace.
        bool m_following{ false };
        midiapp::ClockFollower m_followPace{};
        bool m_followRunning{ false };
        uint64_t m_followNextPulse{ 0 };
        uint64_t m_followLastPulse{ 0 };
        uint64_t m_followLastHeard{ 0 };
        double m_followTicksPerSecond{ 0 };

        // Whether a pulse has placed the music since Start, Continue or a song position.
        bool m_followAnchored{ false };

        // With FollowKeepsPlaying: the next pulse is late, so planning isn't held back to it
        // (until a pulse comes), and the pulses have stopped coming, so playback keeps the pace
        // they last set (until one comes again, or Stop).
        bool m_followFreeRunning{ false };
        bool m_followKeepingOn{ false };

        EngineCounters m_counters{};

        std::thread m_thread{};
        std::atomic<bool> m_threadRunning{ false };
    };
}
