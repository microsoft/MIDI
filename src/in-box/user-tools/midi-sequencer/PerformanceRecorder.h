// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Record performance (design section 68): everything the sequencer sends for its tracks while it
// plays, kept as it was heard and written as a MIDI file when playback stops.
//
//   PlaybackEngine ──► PerformanceTap ──► (window, on its own thread) ──► PerformanceRecorder
//   echo, mixer ─────┘                                                     │
//                                                     working file ◄───────┤ about every second
//                                                     MIDI file ◄──────────┘ at Stop
//
// The engine and the MIDI input threads only add to the tap, which holds its lock just long enough
// to add or to hand over what it has. Everything else happens on the window's thread or a worker.
//
// Times are the engine's clock ticks, each message at its beat: the moment it's meant to sound,
// before a device's offset or a track's Playback offset moved it. Jumps, the loop and launches
// don't break a recording up: the clock just keeps going, so the file is unrolled the way it was
// heard. The tempo map in the file is made from the tempo as it played, so the file's ticks land at
// the same times.
//
// No XAML, so the tests compile it. The working file is read back after a crash, so everything in
// it is treated as untrusted: every count and size is capped, and a file that ends early keeps
// what was read.

#include <sal.h>

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    enum class PerformanceEventKind : uint8_t
    {
        // Playback started. The recording's time 0. Not kept in the recording itself.
        Start = 0,

        // A message sent for a track: a channel voice message, a lyric, a start-up message.
        Message = 1,

        Tempo = 2,
        Meter = 3,
        Key = 4,
        Marker = 5,

        // Playback stopped. Not kept in the recording itself.
        Stop = 6,
    };

    enum class PerformanceMarkerKind : uint8_t
    {
        Text = 0,
        Scene = 1,          // Text is the scene's name
        Transpose = 2,      // Amount is the semitones
        Tag = 3,            // Text is the tag's text
        Jump = 4,           // the playhead jumped: every note still held ends here
        Chord = 5,          // a chord from the keyboard (design section 69): Text is its name, empty back to the row
        TransposeSteps = 6, // Amount is the steps of the song's scale (design section 70)
        Effect = 7,         // a performance effect started (design section 74): Amount is its PerformanceEffect
        State = 8,          // a performance state recalled (design section 80): Text is its name
    };

    struct PerformanceEvent
    {
        PerformanceEventKind Kind{ PerformanceEventKind::Message };

        // The engine's clock ticks, at the beat.
        uint64_t Timestamp{ 0 };

        // Message: the track it was sent for, and the words as sent, group and channel included.
        std::wstring TrackId{};
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };

        // Tempo.
        double BeatsPerMinute{ 120.0 };

        // Meter. Its tick isn't used.
        MeterChange Meter{};

        // Key, as written on the Key and chords row. Its tick isn't used.
        KeyChange Key{};

        // Marker. The window turns Scene, Transpose, Jump and Chord into their words before the
        // recorder gets them, so Text is what the file says.
        PerformanceMarkerKind Marker{ PerformanceMarkerKind::Text };
        int32_t Amount{ 0 };
        std::wstring Text{};
    };

    // Where the engine and the input threads put what they send. Any thread.
    class PerformanceTap
    {
    public:
        // About a minute of very busy playback, if the window stops taking.
        static constexpr size_t MaximumWaiting = 262144;

        // Never throws. Past the cap a message is dropped and counted; Start and Stop never are.
        void Add(_In_ PerformanceEvent&& event) noexcept;

        std::vector<PerformanceEvent> Take();

        uint64_t Dropped() const noexcept;

    private:
        mutable std::mutex m_lock{};
        std::vector<PerformanceEvent> m_events{};
        uint64_t m_dropped{ 0 };
    };

    enum class PerformanceFileFormat : uint8_t
    {
        StandardMidiFile = 0,
        ClipFile = 1,
    };

    struct PerformanceTrack
    {
        std::wstring Id{};
        std::wstring Name{};

        // The device it played to, for the file's device name (meta event 9).
        std::wstring DeviceName{};
    };

    // The local time playback started, for the file's name.
    struct PerformanceTime
    {
        uint16_t Year{ 2026 };
        uint16_t Month{ 1 };
        uint16_t Day{ 1 };
        uint16_t Hour{ 0 };
        uint16_t Minute{ 0 };
        uint16_t Second{ 0 };
    };

    // A message, kept small: a long set holds millions of them.
    struct PerformanceMessage
    {
        uint64_t Timestamp{ 0 };
        uint32_t Track{ 0 };            // in PerformanceRecording::Tracks
        uint8_t WordCount{ 0 };
        std::array<uint32_t, 4> Words{};
    };

    struct PerformanceRecording
    {
        std::wstring SequenceName{};
        PerformanceFileFormat Format{ PerformanceFileFormat::StandardMidiFile };
        uint64_t TicksPerSecond{ 10000000 };
        uint64_t StartTimestamp{ 0 };
        PerformanceTime StartedAt{};

        std::vector<PerformanceTrack> Tracks{};
        std::vector<PerformanceMessage> Messages{};

        // Tempo, meter, key and markers, in the order they came.
        std::vector<PerformanceEvent> Events{};

        // Missing when the app stopped before playback did.
        std::optional<uint64_t> StopTimestamp{};
    };

    inline constexpr size_t MaximumPerformanceMessages = 4000000;
    inline constexpr size_t MaximumPerformanceEvents = 200000;
    inline constexpr size_t MaximumPerformanceTracks = 4096;
    inline constexpr size_t MaximumPerformanceText = 4096;
    inline constexpr uint64_t MaximumPerformanceWorkingFileBytes = 512ull * 1024 * 1024;

    // One recording, from Start to Stop. The window's thread only.
    class PerformanceRecorder
    {
    public:
        void Begin(_In_ PerformanceRecording header);
        bool IsRecording() const noexcept { return m_recording; }

        // A track's name and device. A track the recorder hasn't been told about gets its id as
        // its name.
        bool HasTrack(_In_ std::wstring const& id) const noexcept;
        void AddTrack(_In_ PerformanceTrack const& track);

        // Messages, tempo, meter, key and markers. Ignored before Begin, after End, past the caps,
        // or before the recording started.
        void Add(_In_ PerformanceEvent const& event);

        void End(_In_ uint64_t stopTimestamp);

        // How many messages were left out because the recording was full.
        uint64_t Skipped() const noexcept { return m_skipped; }

        PerformanceRecording const& Recording() const noexcept { return m_data; }

        // Hands over the recording and starts again empty.
        PerformanceRecording Take();

        // What the working file doesn't have yet: its start the first time, then each track and
        // event added since, then the end once there is one.
        std::vector<uint8_t> TakeWorkingBytes();

    private:
        uint32_t TrackIndex(_In_ std::wstring const& id);

        PerformanceRecording m_data{};
        std::unordered_map<std::wstring, uint32_t> m_trackIndex{};
        bool m_recording{ false };
        bool m_begun{ false };
        uint64_t m_skipped{ 0 };

        bool m_headerWritten{ false };
        size_t m_tracksWritten{ 0 };
        size_t m_messagesWritten{ 0 };
        size_t m_eventsWritten{ 0 };
        bool m_endWritten{ false };
    };

    // A working file left by a recording that didn't finish, or nothing when it isn't one.
    // Untrusted: a file that ends part way keeps what was read.
    std::optional<PerformanceRecording> ReadPerformanceWorkingFile(_In_ std::span<uint8_t const> bytes);

    // ---- the file ----

    struct PerformanceTimedMessage
    {
        int64_t Tick{ 0 };
        uint32_t Track{ 0 };
        uint8_t WordCount{ 0 };
        std::array<uint32_t, 4> Words{};
    };

    struct PerformanceTimedText
    {
        int64_t Tick{ 0 };
        std::wstring Text{};
    };

    // The recording in the file's ticks, 960 to a quarter note: the tempo as played, each message
    // where it played, and a note off at Stop, or at a jump, for each note still held then.
    struct PerformanceTimeline
    {
        // Microseconds per quarter note at each tick, first at 0.
        std::vector<std::pair<int64_t, uint32_t>> Tempo{};
        std::vector<MeterChange> Meter{};
        std::vector<KeyChange> Keys{};
        std::vector<PerformanceTimedText> Markers{};

        // In playing order, a note's end ahead of a new note at the same tick.
        std::vector<PerformanceTimedMessage> Messages{};

        int64_t EndTick{ 0 };
    };

    PerformanceTimeline BuildPerformanceTimeline(_In_ PerformanceRecording const& recording);

    struct PerformanceFile
    {
        std::vector<uint8_t> Bytes{};
        bool Succeeded{ false };

        // Messages a Standard MIDI File has no way to hold, such as per-note controllers.
        uint32_t SkippedMessages{ 0 };
    };

    // A Standard MIDI File, type 1: a first track with the tempo, meter, key and markers, then one
    // track for each sequencer track that played, named, with its device. MIDI 2.0 messages are
    // translated to MIDI 1.0 the way the sequencer sends them to a MIDI 1.0 device.
    PerformanceFile WritePerformanceStandardMidiFile(_In_ PerformanceRecording const& recording);

    // A MIDI 2.0 clip file: every track in one stream, with its groups, MIDI 2.0 resolution and
    // per-note messages.
    PerformanceFile WritePerformanceClipFile(_In_ PerformanceRecording const& recording);

    PerformanceFile WritePerformanceFile(_In_ PerformanceRecording const& recording);

    // "Midnight drive 2026-12-07 21.14.05.mid", with characters a file name can't have replaced.
    // A sequence with no name that works uses the untitled name.
    std::wstring PerformanceFileName(_In_ std::wstring const& sequenceName, _In_ std::wstring const& untitledName, _In_ PerformanceTime const& startedAt, _In_ PerformanceFileFormat format);
}
