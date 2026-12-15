// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Turns a track's timeline into the messages it plays, at absolute ticks. Playback and every
// export use this one path, so a file always holds what you heard.

#include <sal.h>

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

#include "LiveChords.h"
#include "SequenceModel.h"

namespace midisequencer
{
    struct ArpeggiatorInput;
    class FrozenPasses;

    enum class RenderedKind : uint8_t
    {
        // At one tick: note offs go first, so a note repeated on the same tick restarts instead
        // of being cut off by its own end. Then other messages, then note ons.
        NoteOff = 0,
        Other = 1,
        NoteOn = 2,
    };

    // Where a rendered message came from, for the few things that treat a source differently.
    // Every producer but the one below is Legacy, and plays and sorts exactly as it always did.
    enum class RenderedOrigin : uint8_t
    {
        Legacy = 0,

        // A step of a pattern's event lane (SequencePatternEvents.h). Playback leaves it out of
        // chase, so a jump into the middle of a pattern only plays event steps still to come, and
        // it goes after the other messages at its tick but before the note ons.
        PatternEventStep = 1,

        // A step lock of a pattern's note lane (SequencePatternLocks.h): it goes after an event
        // step at its tick, so the lock wins, and still before the note ons. A lock put back at a
        // note's end goes after the note off. Chase treats it as Legacy.
        PatternStepLock = 2,
    };

    struct RenderedMessage
    {
        int64_t Tick{ 0 };
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };
        RenderedKind Kind{ RenderedKind::Other };
        RenderedOrigin Origin{ RenderedOrigin::Legacy };

        // Played by an arpeggiator from the keys held, which recording keeps instead of the keys.
        bool Arpeggiated{ false };

        // Live transpose leaves it alone (design section 66): a generator made it from the Key and
        // chords row already moved by RenderOptions::HarmonyShift, or it's what a player holds.
        bool SkipsLiveTranspose{ false };

        // Made from the chords the Key and chords row has, by the Strum, Block chords or the
        // arpeggiator: a new chord from the keyboard ends it early (design section 69).
        bool ReadsChords{ false };
    };

    // The order messages are sent in at one tick: by tick, then note offs, other messages and note
    // ons, and among the other messages the legacy ones before a pattern's event steps. Equal
    // messages keep the order they were rendered in, so sort with a stable sort.
    inline bool RenderedBefore(RenderedMessage const& a, RenderedMessage const& b) noexcept
    {
        if (a.Tick != b.Tick)
        {
            return a.Tick < b.Tick;
        }

        return a.Kind != b.Kind ? a.Kind < b.Kind : a.Origin < b.Origin;
    }

    // A file can place a one-tick looping clip for a billion ticks. One render stops here rather
    // than running the PC out of memory; real sequences are far below it.
    inline constexpr size_t MaximumRenderedMessages = 4000000;

    // How often a ramp is sent when a device has no automation interval in MIDI Settings.
    inline constexpr uint32_t DefaultLaneIntervalMilliseconds = 10;

    // About 10 ms at 120 BPM.
    inline constexpr int64_t DefaultLaneStepTicks = 20;

    // A file can loop a one-tick clip with nothing in it for billions of ticks, which renders
    // nothing and would take minutes. A render stops after this many passes through looping
    // clips; a real song loops a short clip a few thousand times.
    inline constexpr size_t MaximumRenderedPasses = 4000000;

    struct RenderOptions
    {
        // A lane value that doesn't change at the destination's resolution isn't sent again.
        bool Midi2{ true };

        // How far apart a ramp's steps are, in ticks. Steps sit on multiples of this on the
        // timeline, so a ramp rendered in pieces comes out the same as one rendered whole.
        int64_t LaneStepTicks{ DefaultLaneStepTicks };

        // Each lane's value at fromTick as well, for a start, a jump or the loop going round.
        bool LaneStartValues{ false };

        // Whether lanes play at all. Chase leaves them out and asks for start values instead.
        bool Lanes{ true };

        // Whether the track that sings sends the lyrics as Lyric Data. Only playback and clip
        // files ask, and only for MIDI 2.0.
        bool Lyrics{ false };

        // The keys held on the track's source, which an arpeggiator that plays them steps
        // through. Only playback has them; it's left out everywhere else.
        ArpeggiatorInput* Arpeggiator{ nullptr };

        // How a generator that listens to a track hears it (design section 29): playback hears
        // what the track actually played. Left out, a track is heard from its timeline.
        std::function<void(Track const&, int64_t, int64_t, std::vector<Note>&)> const* HearTrack{ nullptr };

        // What playback has launched and where its loop has got to, as a number, for keeping
        // what's heard live. 0 without playback.
        uint64_t HearEpoch{ 0 };

        // Where a rendered tick is in the song, for the Key and chords row. A launched clip renders
        // on its own clock, past the timeline's loop; playback maps its ticks back. Left out, a
        // tick is where it is.
        std::function<int64_t(int64_t)> const* SongTick{ nullptr };

        // Live transpose (design section 66): semitones the Key and chords row is moved by for the
        // generators that read it (Strum, Block chords, the arpeggiator's Chords source, and
        // generators with Song key). They voice what they read and mark their notes
        // SkipsLiveTranspose, so the engine doesn't move them again. 0 everywhere but playback.
        int32_t HarmonyShift{ 0 };

        // HarmonyShift counted in steps of the song's scale from the no-transpose key (design
        // section 70). Chords are read moved by degree, the key isn't moved, and a generator that
        // reads only the key is moved by the engine like any other track.
        bool HarmonyShiftInScaleSteps{ false };
        uint8_t NoTransposeKey{ 60 };

        // Chords from the keyboard (design section 69): the chord played on the transpose
        // keyboard, which replaces the Key and chords row's chord for every track, the song tick
        // where it started, and where the next one takes over (LiveHarmony in LiveChords.h).
        // Nothing everywhere but playback.
        std::optional<KeyboardChord> LiveChord{};
        int64_t LiveChordStart{ std::numeric_limits<int64_t>::min() };
        int64_t ChordsEndBy{ std::numeric_limits<int64_t>::max() };

        // Freeze (design section 72): a frozen generator plays the pass it was frozen on, however
        // often it goes round. Only playback has it.
        FrozenPasses* Frozen{ nullptr };

        // The Fill performance effect (design section 74): patterns play every pass as a fill
        // pass. Only playback sets it.
        bool Fill{ false };

        size_t MaximumMessages{ MaximumRenderedMessages };

        // The passes through looping clips left for renders that share this count, so a file
        // can't multiply the limit by its tracks. Left out, each render has MaximumRenderedPasses.
        size_t* PassesLeft{ nullptr };
    };

    // Every message from the track's placements with a time in [fromTick, toTick), sorted. Notes
    // come out as MIDI 2.0 note on and note off messages. Groups and channels are as stored; the
    // destination is applied by ApplyDestination.
    //
    // A note that would run past the end of its placement, or past the loop point of a looping
    // clip, ends there. The track's lanes play everywhere except inside a placement whose clip has
    // a lane for the same target, and pick up again at its end.
    void RenderTrack(
        _In_ Sequence const& sequence,
        _In_ Track const& track,
        _In_ int64_t fromTick,
        _In_ int64_t toTick,
        _Inout_ std::vector<RenderedMessage>& messages,
        _In_ RenderOptions const& options);

    inline void RenderTrack(
        _In_ Sequence const& sequence,
        _In_ Track const& track,
        _In_ int64_t fromTick,
        _In_ int64_t toTick,
        _Inout_ std::vector<RenderedMessage>& messages,
        _In_ size_t maximumMessages = MaximumRenderedMessages)
    {
        RenderOptions options{};
        options.MaximumMessages = maximumMessages;
        RenderTrack(sequence, track, fromTick, toTick, messages, options);
    }

    // The fastest tempo in a tempo map, which decides how close a ramp's steps may be.
    double FastestTempo(_In_ std::vector<TempoPoint> const& tempo) noexcept;

    // Ticks between a ramp's steps, so that even at the fastest tempo they're no closer together
    // than the device's automation interval. An interval of 0 means the device has none.
    int64_t LaneStepTicks(_In_ double fastestBeatsPerMinute, _In_ uint32_t intervalMilliseconds) noexcept;

    // The MIDI 2.0 message that sets a lane to a value, on group 0 and the lane's channel.
    void BuildLaneMessage(_In_ AutomationLane const& lane, _In_ uint32_t value, _Out_writes_(2) uint32_t* words) noexcept;

    // The same for any target: a controller or a parameter's number, a channel and a 32-bit value.
    // A program's value is the scaled-up one, and goes out as 7 bits.
    void BuildTargetMessage(
        _In_ LaneTarget target,
        _In_ uint16_t number,
        _In_ uint8_t channelNumber,
        _In_ uint32_t value,
        _Out_writes_(2) uint32_t* words) noexcept;

    // Where the track's last placement ends. 0 for a track with nothing on its timeline.
    int64_t TrackEndTick(_In_ Sequence const& sequence, _In_ Track const& track) noexcept;

    // Where the last placement of any track ends.
    int64_t SequenceEndTick(_In_ Sequence const& sequence) noexcept;

    // How far the arrangement reaches: the last placement, or the end of the Key and chords row
    // when it's shown and goes further. The timeline scrolls and fits to this, so the last chord
    // can be seen and looped. The song's end (End, Stop at the end of the song, where Play starts
    // again) is still SequenceEndTick. A hidden row neither shows nor plays its chords.
    int64_t ArrangementEndTick(_In_ Sequence const& sequence) noexcept;

    // Rewrites a message for the track's destination: its group, and its channel when the
    // destination sets one. Messages without a group or channel pass through unchanged.
    void ApplyDestination(
        _In_ TrackDestination const& destination,
        _Inout_ std::array<uint32_t, 4>& words,
        _In_ uint8_t wordCount) noexcept;

    // A MIDI 2.0 note message, message type 4. Two words.
    void BuildNoteOn(_In_ Note const& note, _In_ uint8_t group, _Out_writes_(2) uint32_t* words) noexcept;
    void BuildNoteOff(_In_ Note const& note, _In_ uint8_t group, _Out_writes_(2) uint32_t* words) noexcept;
}
