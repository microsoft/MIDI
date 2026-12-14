// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The sequence a window edits and plays: tracks, folders, scenes, clips, tags, tempo and meter.
//
// Deliberately free of pch.h and XAML, so the unit tests compile it unchanged. JSON objects appear
// only to carry keys a newer build wrote, so a file opened here and saved again loses nothing.

#include <sal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Json.h>

#include "ChordTheory.h"
#include "ContentProvenance.h"

namespace midisequencer
{
    // Every position is in ticks at this resolution. 960 divides evenly into halves, thirds,
    // quarters, fifths, sixths and eighths of a beat, which covers every grid the editors offer.
    inline constexpr int64_t TicksPerQuarterNote = 960;

    // File versions. A file is written at the version its content needs, not at the newest this
    // build knows, so a song that uses nothing new stays readable by older builds.
    //
    // Every feature that changes what a file can hold takes the next number when it lands, in the
    // order the features land, and its use is added to MinimumFileVersion (SequenceModel.cpp). A
    // build that reads version N holds every feature up to N. MaximumReadableFileVersion is the
    // newest version this build holds: a file above it is "from a newer version".
    inline constexpr uint32_t BaseFileVersion = 1;

    // Typed events on a pattern's event lanes (PatternSettings::EventLanes).
    inline constexpr uint32_t PatternEventLanesFileVersion = 2;

    inline constexpr uint32_t TrackScriptFileVersion = 3;
    // More than one set of words (LyricsTrack::Streams), or a named main set.
    inline constexpr uint32_t LyricStreamsFileVersion = 4;
    inline constexpr uint32_t StoredNoteCurvesFileVersion = 5;
    // Step locks on a pattern's steps (PatternStep::Locks, SequencePatternLocks.h).
    inline constexpr uint32_t PatternStepLocksFileVersion = 6;
    inline constexpr uint32_t MaximumReadableFileVersion = PatternStepLocksFileVersion;

    // How tall a track's or folder's row can be made (Track::Height), in pixels at 100% scaling.
    // The shortest is one line of the track's name: a compact track.
    inline constexpr uint16_t MinimumTrackRowHeight = 24;
    inline constexpr uint16_t MaximumTrackRowHeight = 480;

    // A track's playback offset, either way.
    inline constexpr int16_t MaximumPlaybackOffsetMs = 250;

    // A typed playback offset as a track keeps it: whole milliseconds, inside the limits. Nothing
    // for a box that was cleared or doesn't hold a number.
    inline std::optional<int16_t> TypedPlaybackOffset(double const typed) noexcept
    {
        if (!std::isfinite(typed))
        {
            return std::nullopt;
        }

        auto const limit = static_cast<double>(MaximumPlaybackOffsetMs);
        return static_cast<int16_t>(std::lround(std::clamp(typed, -limit, limit)));
    }

    // Ceilings for a file that arrives from anywhere. Far above anything a person builds.
    struct SequenceLimits
    {
        size_t MaximumTracks{ 4096 };
        size_t MaximumFolderDepth{ 16 };
        size_t MaximumScenes{ 1024 };
        size_t MaximumClips{ 65536 };
        size_t MaximumNotesPerClip{ 2000000 };
        size_t MaximumEventsPerClip{ 2000000 };
        size_t MaximumNotesInSequence{ 8000000 };
        size_t MaximumPlacementsPerTrack{ 100000 };
        size_t MaximumTags{ 100000 };
        size_t MaximumTempoPoints{ 100000 };
        size_t MaximumTextLength{ 1024 };
        size_t MaximumLanesPerOwner{ 512 };
        size_t MaximumPointsPerLane{ 1000000 };
        size_t MaximumLanePointsInSequence{ 8000000 };
        size_t MaximumLyrics{ 100000 };
        int64_t MaximumTick{ 0x7FFFFFFF };
    };

    // DAWproject curves without a playable MIDI equivalent travel with their note through edits.
    struct StoredCurvePoint
    {
        int64_t Tick{}; // relative to the note
        double Value{};
        bool Hold{ true };
        bool operator==(_In_ StoredCurvePoint const&) const = default;
    };

    struct StoredNoteCurve
    {
        bool Gain{}; // otherwise formant
        std::wstring Unit{};
        std::vector<StoredCurvePoint> Points{};
        bool operator==(_In_ StoredNoteCurve const&) const = default;
    };

    inline bool IsStoredCurveUnit(_In_ std::wstring_view unit) noexcept
    {
        return unit.empty() || unit == L"normalized" || unit == L"percent" || unit == L"linear" || unit == L"decibel" ||
            unit == L"hertz" || unit == L"semitones" || unit == L"seconds" || unit == L"beats" || unit == L"bpm";
    }

    struct StoredNoteCurves
    {
        // Ordinary notes allocate nothing. Copying a note during playback must not copy points.
        std::shared_ptr<std::vector<StoredNoteCurve> const> Data{};
        bool operator==(_In_ StoredNoteCurves const& other) const
        {
            return Data == other.Data || (Data && other.Data && *Data == *other.Data);
        }
    };

    // A note at MIDI 2.0 resolution. Per-note pitch bend and per-note controllers are ordinary
    // events in the clip, because that is what they are on the wire: messages that name a note
    // number, which apply to whichever note with that number is sounding.
    struct Note
    {
        int64_t Tick{ 0 };              // from the start of the clip
        int64_t Length{ 0 };
        uint8_t Channel{ 0 };           // 0 to 15
        uint8_t Number{ 0 };            // 0 to 127
        uint16_t Velocity{ 0 };         // 0 to 65535
        uint16_t ReleaseVelocity{ 0 };
        uint8_t AttributeType{ 0 };     // 0 when the note has no attribute
        uint16_t AttributeData{ 0 };
        uint8_t Chance{ 100 };          // percent

        // How far the piano roll's Strum moved the note's start, in ticks. Strum keeps the end where
        // it was, so Remove strum puts both back exactly. 0 for a note that isn't strummed.
        int32_t StrumOffset{ 0 };
        StoredNoteCurves StoredCurves{};

        bool operator==(Note const&) const = default;
    };

    // Any other message, as the Universal MIDI Packet it was recorded or drawn as. The group in
    // the first word is ignored: the destination decides the group.
    struct ClipEvent
    {
        int64_t Tick{ 0 };
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };

        bool operator==(ClipEvent const&) const = default;
    };

    enum class ClipKind : uint8_t
    {
        Notes = 0,
        Pattern = 1,
        Generator = 2,
    };

    // How a clip came to be, which is what lets the app suggest how a whole sequence was made.
    enum class ClipOrigin : uint8_t
    {
        Unknown = 0,
        Recorded = 1,
        Drawn = 2,
        Generated = 3,
        Imported = 4,
        Assistant = 5,
    };

    // What an automation lane changes.
    enum class LaneTarget : uint8_t
    {
        Controller = 0,         // Number is the controller, 0 to 127
        PitchBend = 1,
        ChannelPressure = 2,
        Program = 3,
        Registered = 4,         // RPN. Number is bank * 128 + index
        Assignable = 5,         // NRPN. Number is bank * 128 + index
    };

    // A lane's value at a moment. Every target keeps 32 bits; a program lane's value is scaled to
    // 7 bits when it's sent, and always holds until the next point.
    struct LanePoint
    {
        int64_t Tick{ 0 };
        uint32_t Value{ 0 };

        // Stay at this value until the next point, rather than a straight line to it.
        bool Hold{ false };

        bool operator==(LanePoint const&) const = default;
    };

    // Automation: a controller, pitch bend, pressure or program drawn over time. On a track, ticks
    // are on the timeline. In a clip they're from the clip's start, and loop with it.
    struct AutomationLane
    {
        std::wstring Id{};

        // Empty uses the target's own name, such as "Controller 74".
        std::wstring Name{};

        LaneTarget Target{ LaneTarget::Controller };
        uint16_t Number{ 0 };

        // 0 to 15. A destination that sets a channel overrides it, as it does for notes.
        uint8_t Channel{ 0 };

        // Sorted by tick. Two points at one tick make a jump: the line arrives at the first and
        // leaves from the second.
        std::vector<LanePoint> Points{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    // ---- pattern clips ----

    enum class PatternMode : uint8_t
    {
        Drums = 0,      // a lane for each drum, each playing its own note
        Melodic = 1,    // one line of notes: each step has its own note, accent and slide
    };

    // Which passes a step plays on, counted through its own lane.
    enum class StepCondition : uint8_t
    {
        Always = 0,
        Every = 1,          // pass Of of every Every passes: 1 of 2 is the first of each two
        FirstPass = 2,
        NotFirstPass = 3,
        Fill = 4,           // the last pass of every FillEvery passes of the clip
        NotFill = 5,        // every pass but those
    };

    enum class RatchetShape : uint8_t
    {
        Even = 0,
        Softer = 1,         // each repeat a little softer than the one before
        Louder = 2,         // each repeat a little louder
    };

    // How a step's ratchet repeats are spaced in time, apart from how loud they are (design
    // section 39).
    enum class RatchetTiming : uint8_t
    {
        Even = 0,
        SpeedingUp = 1,     // the gaps get shorter
        SlowingDown = 2,    // the gaps get longer
    };

    // Softer hits just before a step, the way a drummer plays a flam or a drag.
    enum class StepGrace : uint8_t
    {
        None = 0,
        Flam = 1,           // one grace hit
        Drag = 2,           // two grace hits
    };

    // Which steps swing moves later.
    enum class SwingGrid : uint8_t
    {
        Steps = 0,          // every second step, whatever the step size
        Eighths = 1,        // the eighth notes between the beats
        Sixteenths = 2,     // the sixteenth notes between the eighths
    };

    // How a melodic pattern's slide plays (SequencePatternSlide.h).
    enum class PatternSlide : uint8_t
    {
        Overlap = 0,        // the sliding note runs on into the next, for synths that glide on overlap
        Portamento = 1,     // Portamento On/Off (CC 65) and Portamento Time (CC 5)
        PerNoteBend = 2,    // MIDI 2.0 Per-Note Pitch Bend from the note before
    };

    // A feel applied to a pattern as it plays, without changing its steps.
    enum class GrooveKind : uint8_t
    {
        None = 0,
        Swing54 = 1,        // sixteenth swing, in the percentages drum machines use
        Swing58 = 2,
        Swing62 = 3,
        Swing66 = 4,
        Swing71 = 5,
        TripletShuffle = 6, // the eighths between the beats played as triplets
        LaidBack = 7,       // beats 2 and 4 a little late
        Pushed = 8,         // the notes between the beats a little early
        FromClip = 9,       // the feel of another clip
    };

    // A step lock (SequencePatternLocks.h): a controller value for one step only. Kept in a fixed
    // array on the step, so copying a pattern while it plays allocates nothing for them.
    inline constexpr uint8_t MaximumStepLocks = 4;

    struct StepLock
    {
        // Controller: the channel's controller (Number 0 to 127), sent just before the step's note
        // on and put back after it. Registered and Assignable: a MIDI 2.0 Registered or Assignable
        // Per-Note Controller (Number 0 to 255) for just the step's note. Nothing else is a lock.
        LaneTarget Target{ LaneTarget::Controller };
        uint8_t Number{ 0 };
        uint32_t Value{ 0x80000000u };      // 32 bits like a lane point

        bool operator==(StepLock const&) const = default;
    };

    // What a pattern puts a channel controller back to after a lock, when none of its event lanes
    // is holding a value for it. Only the ones changed from DefaultLockRestore are kept.
    struct LockRestore
    {
        uint8_t Controller{ 0 };
        uint32_t Value{ 0 };

        bool operator==(LockRestore const&) const = default;
    };

    // A step that plays. Steps that don't play aren't stored.
    struct PatternStep
    {
        uint16_t Index{ 0 };                // which step of its lane, from 0
        uint16_t Velocity{ 51400 };         // 100 of 127, scaled up
        uint8_t Chance{ 100 };              // percent
        uint8_t Ratchet{ 1 };               // how many hits inside the step, 1 to 8
        RatchetShape Shape{ RatchetShape::Even };
        StepCondition Condition{ StepCondition::Always };
        uint8_t Every{ 2 };                 // 2 to 16
        uint8_t Of{ 1 };                    // 1 to Every
        int16_t Nudge{ 0 };                 // ticks early (negative) or late, at most half a step
        uint16_t Length{ 50 };              // percent of a step, 1 to 1600
        uint8_t Note{ 48 };                 // melodic mode. A drum lane plays the lane's note.
        bool Accent{ false };               // melodic mode: plays at full velocity
        bool Slide{ false };                // melodic mode: runs on into the next step
        StepGrace Grace{ StepGrace::None };
        RatchetTiming Timing{ RatchetTiming::Even };
        bool Ghost{ false };                // plays softly (SequencePatternDynamics.h). Never with Accent.

        // The first LockCount are in use, at most one per target and number. The rest stay at
        // their defaults, so two steps with the same locks compare equal.
        std::array<StepLock, MaximumStepLocks> Locks{};
        uint8_t LockCount{ 0 };

        bool operator==(PatternStep const&) const = default;
    };

    struct PatternLane
    {
        std::wstring Id{};

        // Empty uses the drum's name, or the note's.
        std::wstring Name{};

        uint8_t Note{ 36 };

        // How many steps before the lane starts again, when lanes keep their own length.
        uint16_t StepCount{ 16 };

        bool Muted{ false };
        bool Soloed{ false };

        // The whole lane plays early (negative) or late, in milliseconds, or in ticks when
        // PushInTicks is set (SequencePatternTiming.h).
        int16_t Push{ 0 };
        bool PushInTicks{ false };

        // 0 follows the pattern's swing. 50 to 75 is the lane's own.
        uint8_t Swing{ 0 };

        // 0 uses the pattern's step size. Otherwise the lane's own, so triplet hi-hats can run
        // over a straight kick. A lane with its own step size keeps its own number of steps.
        int64_t StepTicks{ 0 };

        // Sorted by index, one per step.
        std::vector<PatternStep> Steps{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    // ---- pattern event lanes ----

    // A step of an event lane that plays. It sends its lane's message once, with Value, at the
    // step's time; nothing sustains, ratchets or ends. Steps that don't play aren't stored.
    struct PatternEventStep
    {
        uint16_t Index{ 0 };                // which step of its lane, from 0
        uint32_t Value{ 0 };                // 32 bits like a lane point. A program is scaled up from 7 bits.
        uint8_t Chance{ 100 };              // percent
        StepCondition Condition{ StepCondition::Always };
        uint8_t Every{ 2 };                 // 2 to 16
        uint8_t Of{ 1 };                    // 1 to Every
        int16_t Nudge{ 0 };                 // ticks early (negative) or late, at most half a step

        bool operator==(PatternEventStep const&) const = default;
    };

    // A row of a pattern that sends a controller, pitch bend, pressure, program or parameter
    // message instead of a note. It keeps its own steps and timing, and is separate from the
    // note lanes: they play exactly as they would without it.
    struct PatternEventLane
    {
        std::wstring Id{};

        // Empty uses the target's own name, such as "Controller 74".
        std::wstring Name{};

        LaneTarget Target{ LaneTarget::Controller };
        uint16_t Number{ 0 };               // as an AutomationLane's

        // 0 to 15. A destination that sets a channel overrides it, as it does for notes.
        uint8_t Channel{ 0 };

        // How many steps before the lane starts again, when lanes keep their own length.
        uint16_t StepCount{ 16 };

        bool Muted{ false };

        // The lane's timing, as a note lane's is (SequencePatternTiming.h).
        int16_t Push{ 0 };
        bool PushInTicks{ false };
        uint8_t Swing{ 0 };
        int64_t StepTicks{ 0 };

        // Sorted by index, one per step.
        std::vector<PatternEventStep> Steps{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    // ---- humanize ----

    // How loose a pattern's or a generator's notes are (Pete, November 28 2026: "This controls how
    // sloppy the generated notes timings are"). Each note moves by up to TimingMs either way and
    // plays up to VelocityPercent louder or softer, the same way every time for the same seed and
    // pass (SequenceHumanize.h).
    inline constexpr uint8_t MaximumHumanizeMs = 50;
    inline constexpr uint8_t MaximumHumanizeVelocity = 50;

    struct HumanizeAmount
    {
        uint8_t TimingMs{ 0 };              // 0 is off
        uint8_t VelocityPercent{ 0 };       // of the note's own velocity, 0 is off
        bool TighterOnBeat{ true };         // notes on a beat move about a third as much

        bool operator==(HumanizeAmount const&) const noexcept = default;
        bool Any() const noexcept { return TimingMs > 0 || VelocityPercent > 0; }
    };

    struct PatternSettings
    {
        PatternMode Mode{ PatternMode::Drums };

        // Steps in one pass of the clip, 1 to 64. The clip's length is this many steps.
        uint16_t StepCount{ 16 };
        int64_t StepTicks{ TicksPerQuarterNote / 4 };

        // Where every second step starts, as a percent of two steps: 50 is straight, up to 75.
        uint8_t Swing{ 50 };

        // Each lane runs its own number of steps, so a 12-step lane drifts against a 16-step one.
        // Off, every lane runs the pattern's StepCount.
        bool LanesKeepLength{ true };

        // 0 to 15. A destination that sets a channel overrides it, as it does for notes.
        uint8_t Channel{ 9 };

        HumanizeAmount Humanize{};

        // Timing (SequencePatternTiming.h): which steps swing, how far before a step its flam or
        // drag plays and how loud, and a groove played over the steps.
        SwingGrid SwingEvery{ SwingGrid::Steps };
        uint8_t GraceMs{ 30 };
        uint8_t GraceVelocity{ 50 };        // percent of the step's own velocity
        GrooveKind Groove{ GrooveKind::None };
        uint8_t GrooveAmount{ 100 };        // percent
        std::wstring GrooveClipId{};        // the clip whose feel FromClip plays

        // Dynamics (SequencePatternDynamics.h): how soft a ghost step plays, how much louder an
        // accent and the accent row make a step, and how many passes make a fill cycle.
        uint8_t GhostVelocity{ 25 };        // percent of the step's own velocity
        uint8_t AccentAmount{ 100 };        // percent of the way from the step's velocity to full
        uint8_t AccentRowAmount{ 50 };      // the same, for every drum lane on a marked step
        uint8_t FillEvery{ 4 };             // 2 to 16
        std::vector<uint16_t> AccentRow{};  // drum patterns: the marked steps, sorted

        // Slide (SequencePatternSlide.h), melodic patterns only: how a slide plays, how long it
        // takes, and the instrument's per-note bend range for PerNoteBend.
        PatternSlide SlideStyle{ PatternSlide::Overlap };
        uint16_t SlideMs{ 60 };
        uint8_t SlideBendRange{ 12 };       // semitones each way

        std::vector<PatternLane> Lanes{};

        // Separate rows that send typed messages (controllers, pitch bend, pressure, programs and
        // parameters) on their own steps. Absent in a file written before the feature, which is
        // what the note-only path plays; never part of a pattern's notes or note seeds.
        std::vector<PatternEventLane> EventLanes{};

        // Step locks (SequencePatternLocks.h): what each channel controller a lock sets goes back
        // to, when it isn't DefaultLockRestore. Sorted by controller, one each.
        std::vector<LockRestore> LockRestores{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    // Matched by name, the way MIDI Glass and MIDI Patchbay do it, so a sequence moves between
    // PCs. The id is a hint for the PC that saved it.
    struct EndpointRef
    {
        std::wstring Name{};
        std::wstring Id{};

        bool IsEmpty() const noexcept { return Name.empty() && Id.empty(); }

        bool operator==(EndpointRef const&) const = default;
    };

    // A controller learned for a setting (design section 72): a knob or slider that moves the
    // setting while the music plays. Target names the setting (GeneratorControls.h for a
    // generator's). The controller comes from a device, matched by name like a track's source, or
    // from the sequencer's own remote control endpoint.
    struct ControllerMapping
    {
        std::wstring Target{};
        bool Remote{ false };
        EndpointRef Endpoint{};
        uint8_t Group{ 0 };             // 0 to 15
        uint8_t Channel{ 0 };           // 0 to 15
        uint8_t Controller{ 0 };        // 0 to 127

        bool operator==(ControllerMapping const&) const = default;
    };

    // ---- generator clips ----

    enum class GeneratorType : uint8_t
    {
        Euclidean = 0,
        ChanceMelody = 1,
        Arpeggiator = 2,

        // Design section 28. Each works out a pass from its settings, the seed and the pass number.
        Life = 3,               // the Game of Life on a board of steps and notes, a generation a pass
        LifeDrums = 4,          // the same, with a row for each drum
        Learn = 5,              // a Markov chain learned from a tune, a clip or words
        Words = 6,              // words spelled as notes
        Evolve = 7,             // each pass the best of several changed copies of the pass before
        Infinity = 8,           // Per Nørgård's infinity series
        LSystem = 9,            // a rewrite rule, grown like a plant and read as a melody
        ChangeRinging = 10,     // bell ringers' methods

        // Strum (Pete, November 5 2026): the chords on the Key and chords row, or another track's,
        // voiced for an instrument and played on a pattern of strokes.
        Strum = 11,

        // Block chords (Pete, November 27 2026): the chords on the Key and chords row, or another
        // track's, played as they are on a rhythm, whole or a note at a time.
        BlockChords = 12,
    };

    // Which cells are born and which stay, as a Life rule's neighbor counts.
    enum class LifeRule : uint8_t
    {
        Life = 0,               // born with 3, stays with 2 or 3 (Conway)
        HighLife = 1,           // born with 3 or 6, stays with 2 or 3
        Seeds = 2,              // born with 2, never stays
    };

    // Which of a step's live cells a Life melody plays.
    enum class LifeVoice : uint8_t
    {
        Lowest = 0,
        Highest = 1,
        All = 2,
    };

    enum class LifeBirths : uint8_t
    {
        Plain = 0,              // a cell born this pass plays like any other
        Accent = 1,             // older files' "louder": plays like Plain, and VelocityBy Age makes new cells loudest
        Only = 2,               // only cells born this pass play
    };

    // What a Life board does once it stops changing.
    enum class LifeSettled : uint8_t
    {
        StartAgain = 0,
        AddCells = 1,
        Hold = 2,
    };

    // A cell of a Life board: Column is the step, Row counts up from the bottom row.
    struct LifeCell
    {
        uint16_t Column{ 0 };
        uint16_t Row{ 0 };

        auto operator<=>(LifeCell const&) const = default;
    };

    enum class LearnSource : uint8_t
    {
        Tune = 0,               // one of the tunes built in
        Clip = 1,               // a clip or a track in the sequence (ListenTo says which), kept in Learned
        Words = 2,              // the words in Text, spelled
    };

    // What a generator listens to (design section 29): another clip, heard side by side as if
    // both started together, or a track, heard where the generator plays.
    enum class ListenKind : uint8_t
    {
        None = 0,
        Clip = 1,
        Track = 2,
    };

    // A note of what a Learn generator learned, in steps of the scale it was in.
    struct LearnedNote
    {
        int8_t Position{ 0 };   // scale steps from the key note, 7 to an octave
        uint8_t Gap{ 1 };       // steps until the next note, 1 to 16
        uint8_t Hold{ 1 };      // steps it lasts, 1 to Gap
        uint8_t Level{ 0 };     // how loud, 1 (softest) to 5, or 0 when the source didn't say

        bool operator==(LearnedNote const&) const = default;
    };

    // A rewrite rule of an L-system: each Symbol becomes Replacement on the next generation.
    struct GrammarRule
    {
        wchar_t Symbol{ L'F' };
        std::wstring Replacement{};

        bool operator==(GrammarRule const&) const = default;
    };

    enum class RingingMethod : uint8_t
    {
        PlainHunt = 0,
        PlainBob = 1,
        Grandsire = 2,
    };

    // Where an arpeggiator gets the notes it plays.
    enum class ArpeggiatorSource : uint8_t
    {
        Held = 0,           // the keys held on the track's source, as they're played
        Track = 1,          // the notes another track's timeline plays
        Chords = 2,         // the chords on the Key and chords row
    };

    enum class ArpeggiatorOrder : uint8_t
    {
        Up = 0,
        Down = 1,
        UpAndDown = 2,
        AsHeld = 3,         // the order the keys went down, or the notes started
        Random = 4,
    };

    // What a Strum generator voices its chords for. As written plays the chord's notes as they
    // are: the Key and chords row's close position, or the other track's own notes.
    enum class StrumInstrument : uint8_t
    {
        Guitar = 0,
        Ukulele = 1,
        Piano = 2,
        AsWritten = 3,
        Harp = 4,           // the chord's notes over four octaves, as a harp with its pedals set to the chord
    };

    // How the time between the notes of a strum changes from the first note to the last, as a
    // hand does: Speeding up leaves less time between later notes.
    enum class StrumShape : uint8_t
    {
        Even = 0,
        SpeedingUp = 1,
        SlowingDown = 2,
        Ease = 3,           // slow, then quick, then slow
        Rake = 4,           // a slow drag over the first strings, then the rest at once
    };

    // Which note of a strum lands on the beat. Players start a strum a little early, so its
    // middle lands on time.
    enum class StrumLands : uint8_t
    {
        First = 0,
        Middle = 1,
        Last = 2,
    };

    // How a muted stroke (x in a pattern) plays: short and quiet, which works on anything, or
    // with a key switch for an instrument that has a muted sound.
    enum class StrumMuting : uint8_t
    {
        Short = 0,
        KeySwitch = 1,
    };

    // When a Block chords generator plays.
    enum class BlockRhythm : uint8_t
    {
        ChordChange = 0,    // once as each chord starts
        Beat = 1,
        Bar = 2,
        Step = 3,           // every step
        Pattern = 4,        // BlockPattern, a character a step
    };

    // What a Block chords generator plays of each chord. Highest and lowest are taken after the
    // voicing and the transpose.
    enum class BlockPlay : uint8_t
    {
        FullChord = 0,
        Root = 1,
        Highest = 2,
        Lowest = 3,
        Random = 4,         // one note, picked from the seed
        RootAndFifth = 5,
        Bass = 6,           // a slash chord's bass, or the root
        Third = 7,
        WithoutRoot = 8,
        EachInTurn = 9,     // one note a hit, low to high, starting again with each chord
    };

    // How a Block chords generator stacks a chord's notes. As written is how the Key and chords
    // row plays it (close from middle C, the bass an octave below), or the other track's notes.
    enum class BlockVoicing : uint8_t
    {
        AsWritten = 0,
        Close = 1,
        Open = 2,           // every other note of the close stack up an octave
        Drop2 = 3,          // the second note from the top down an octave
    };

    // A ring of a Euclidean rhythm: Pulses spread as evenly as they go over Steps, turned by
    // Rotate. Each ring runs its own number of steps, like a pattern lane.
    struct EuclidRing
    {
        uint8_t Note{ 36 };
        uint8_t Pulses{ 4 };
        uint8_t Steps{ 16 };                // 1 to 64
        uint8_t Rotate{ 0 };                // 0 to Steps - 1
        uint16_t Velocity{ 51400 };
        uint8_t Chance{ 100 };              // percent

        bool operator==(EuclidRing const&) const = default;
    };

    using ScaleKind = midiapp::ScaleKind;

    // How a generator of design section 28 sets each note's velocity, inside VelocityLow to
    // VelocityHigh. The first four work the same for every generator. The rest are each
    // generator's own ideas, and only that generator offers them.
    enum class VelocityShape : uint8_t
    {
        Steady = 0,         // every note the middle of the range
        Beat = 1,           // the first step of a bar loudest, then each beat, then the rest
        Swell = 2,          // soft at the start and end of a pass, loudest in the middle
        Random = 3,         // from the seed, so a pass plays the same each time
        Age = 4,            // Life: a cell born this pass loudest, softer as it lives on
        Crowding = 5,       // Life: the more live neighbors a cell has, the louder
        Surprise = 6,       // Learn: the rarer the move it made, the louder
        Learned = 7,        // Learn: as loud as the clip it learned from was there
        Speech = 8,         // Words: first letters, capitals and "!" stressed, rising to a sentence's end
        Evolved = 9,        // Evolve: loud and soft change with the notes, copy by copy
        Fourths = 10,       // Infinity: every fourth note, where the series repeats itself, louder
        Distance = 11,      // Infinity: the farther from the middle of the series, the louder
        Climb = 12,         // L-system: louder as the turtle climbs, softer as it falls
        Depth = 13,         // L-system: the trunk loudest, each branch softer
        Lead = 14,          // Change ringing: the bell leading each row
        Strokes = 15,       // Change ringing: handstrokes louder than backstrokes
        Treble = 16,        // Change ringing: the treble's line
    };

    struct GeneratorSettings
    {
        GeneratorType Type{ GeneratorType::Euclidean };
        int64_t StepTicks{ TicksPerQuarterNote / 4 };

        // Off, every pass plays what the first one did. On, chance and choices are made again on
        // each pass, from the seed and the pass number.
        bool ChangesEachPass{ false };

        // 0 to 15. A destination that sets a channel overrides it, as it does for notes.
        uint8_t Channel{ 0 };

        // How long each note lasts, as a percent of a step.
        uint16_t NoteLength{ 50 };

        // Euclidean rhythm
        std::vector<EuclidRing> Rings{};

        // Chance melody: notes from a scale inside a range, on about Busy percent of the steps. When
        // it changes each pass, Keep percent of the steps play what they played the pass before.
        uint8_t ScaleRoot{ 4 };             // 0 is C, 4 is E
        ScaleKind Scale{ ScaleKind::MinorPentatonic };
        uint8_t LowNote{ 52 };
        uint8_t HighNote{ 64 };
        uint8_t Busy{ 50 };
        uint8_t Keep{ 75 };
        uint16_t VelocityLow{ 32768 };
        uint16_t VelocityHigh{ 62258 };

        // Design section 28's generators play velocities in the range above too, set this way.
        VelocityShape VelocityBy{ VelocityShape::Steady };

        // Arpeggiator: one note a step from what it's given, in an order, over some octaves. Each
        // note keeps the velocity it was played or written with.
        ArpeggiatorSource ArpSource{ ArpeggiatorSource::Held };
        std::wstring ArpTrackId{};          // the track it plays the notes of, for Track
        ArpeggiatorOrder ArpOrder{ ArpeggiatorOrder::Up };
        uint8_t ArpOctaves{ 1 };            // 1 to 4
        bool ArpLatch{ false };             // keeps playing the last keys held after they go up

        // Key and range rules (design section 28), for the chance melody and Learn: no jump bigger
        // than LargestJump semitones (0 for any), and a pass that starts and ends on the root.
        // Every melodic generator uses the key, the scale and the range above.
        uint8_t LargestJump{ 0 };
        bool RootEnds{ false };

        // Key and chords row (proposal revision 2, section 3). SongKey plays in the song's key
        // where the row has one, in place of ScaleRoot and Scale, which stay for when it doesn't.
        // ChordTones moves the notes that start on a beat to the nearest note of the chord playing.
        bool SongKey{ false };
        bool ChordTones{ false };

        // Life: a board with a column for each step and a row for each note of the key and range
        // (or for each drum), a generation a pass. The edges wrap.
        LifeRule Rule{ LifeRule::Life };
        bool Scatter{ true };               // start from cells the seed scatters, not LifeCells
        uint8_t Density{ 25 };              // percent of the cells a scatter fills
        std::vector<LifeCell> LifeCells{};  // the start drawn, sorted
        LifeVoice Voice{ LifeVoice::Highest };
        LifeBirths Births{ LifeBirths::Plain };
        bool Join{ true };                  // cells side by side in a row play one longer note
        LifeSettled Settled{ LifeSettled::AddCells };
        uint16_t RestartEvery{ 0 };         // passes, 0 for never
        std::vector<uint8_t> DrumRows{};    // Life drums: each row's drum, from the bottom up

        // Learn: a Markov chain of the notes it learned, Order notes back, walked again each pass.
        // Keep, above, is the chance a pass plays the one before it again.
        LearnSource LearnFrom{ LearnSource::Tune };
        uint8_t Tune{ 0 };
        uint8_t Order{ 2 };                 // 1 to 3
        std::vector<LearnedNote> Learned{}; // from a clip or a track; a tune or words are learned as needed
        std::wstring LearnedFrom{};         // the clip's or the track's name when it learned it

        // Listening (design section 29): the clip or the track Learn, Life, Evolve and change
        // ringing take notes from. Learned, above, keeps what it learned last. With KeepListening,
        // each pass learns again from what the source played during the pass before.
        ListenKind ListenTo{ ListenKind::None };
        std::wstring ListenId{};
        bool KeepListening{ false };

        // Words, and Learn from words.
        std::wstring Text{};

        // Evolve: how much each rule counts, 0 to 100: small steps, a shape that rises and falls,
        // syncopation, a motif that comes back, and ending on the root. Busy, above, is how much
        // of the pass plays.
        std::array<uint8_t, 5> Weights{ 60, 40, 20, 50, 60 };
        uint8_t Mutations{ 2 };             // changes to each copy, 1 to 4

        // Evolve with a source to listen to: how much sounding like it counts, 0 to 100.
        uint8_t SoundsLike{ 70 };

        // The infinity series: scale steps for each of its steps, and how many voices play it,
        // each at half the speed of the one before and an octave lower. Busy is how much plays.
        uint8_t Interval{ 1 };              // 1 to 3
        uint8_t Voices{ 1 };                // 1 to 3

        // L-system: the start, its rules, and the angle the drawing turns by.
        std::wstring Axiom{};
        std::vector<GrammarRule> Grammar{};
        uint8_t Angle{ 90 };

        // Change ringing.
        uint8_t Bells{ 6 };                 // 4 to 8
        RingingMethod Method{ RingingMethod::PlainBob };
        bool HandstrokeGap{ true };         // a step's rest before every other row, as towers ring

        // Strum (SequenceStrum.h): chords from the Key and chords row or another track (ArpSource
        // and ArpTrackId), voiced for Instrument and played on StrumPattern, a character a step:
        // D down, U up, d and u softer, x muted, R a rasgueado, T tremolo, B the thumb on the bass,
        // 1 to 4 a finger on a string from the top, P a pinch, G and g a glissando up and down, and
        // - to let it ring. Held plays the keys held on the track's source, as the arpeggiator can.
        // Normal strokes play at VelocityHigh and soft ones at VelocityLow.
        StrumInstrument Instrument{ StrumInstrument::Guitar };
        std::wstring StrumPattern{ L"D-DU-UDU" };
        uint16_t StrumSpreadMs{ 35 };       // first note to last, 0 to 500
        bool StrumInTicks{ false };         // spread in ticks, so it changes with the tempo
        uint16_t StrumSpreadTicks{ 60 };    // 0 to 960
        StrumShape StrumCurve{ StrumShape::SpeedingUp };
        uint8_t StrumBend{ 50 };            // how strongly the shape bends, 0 to 100
        StrumLands StrumLand{ StrumLands::First };
        bool StrumKeepBass{ false };        // the lowest note on the beat, as a pianist's left hand
        bool StrumRing{ true };             // a string sounds until something stops it
        int8_t StrumTilt{ 10 };             // -50 to 50: positive makes the first strings louder
        uint8_t StrumHand{ 20 };            // 0 to 100: small timing and velocity drift
        uint8_t StrumBurst{ 4 };            // strokes in an R or a T, 2 to 12
        StrumShape StrumBurstCurve{ StrumShape::SpeedingUp };
        StrumMuting StrumMute{ StrumMuting::Short };
        uint8_t StrumMuteKey{ 24 };         // the key switches, for KeySwitch
        uint8_t StrumOpenKey{ 26 };
        uint8_t StrumCapo{ 0 };             // frets, 0 to 9, for a guitar or a ukulele
        uint8_t StrumPosition{ 0 };         // the fret shapes stay near, 0 for as low as they go

        // Block chords (SequenceBlockChords.h): chords from the Key and chords row or another track
        // (ArpSource and ArpTrackId), on a rhythm. Hits play at VelocityHigh, soft ones (x in a
        // pattern) at VelocityLow. Notes last NoteLength percent of a hit, or with BlockHold until
        // the next hit or the next chord.
        BlockRhythm BlockHits{ BlockRhythm::ChordChange };
        std::wstring BlockPattern{ L"X-x-" };
        BlockPlay BlockNotes{ BlockPlay::FullChord };
        BlockVoicing BlockVoice{ BlockVoicing::AsWritten };
        bool BlockOnChange{ false };        // a new chord also plays as it starts, between hits
        bool BlockHold{ false };

        // Strum and Block chords: semitones, -48 to 48, after the voicing. A note pushed past 0 or
        // 127 comes back by octaves.
        int8_t Transpose{ 0 };

        // Block chords and the Arpeggiator: every other hit (a chord's second, fourth...) or step
        // plays an octave higher, for the octave-bouncing bass of 8-bit game music (Pete, December
        // 2 2026). Block chords counts from each new chord, so a chord always starts low.
        bool OctaveBounce{ false };

        // Every type: how loose its timing and velocity are.
        HumanizeAmount Humanize{};

        // Controllers learned for its settings (design section 72), at most one for each setting.
        std::vector<ControllerMapping> Controllers{};

        // Keys this version doesn't know, kept as written.
        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };

        // The sequence's Variation (design section 75) scales how busy it is, its density or its
        // rings' chance while it plays. Off leaves it as set.
        bool FollowsVariation{ true };
    };

    struct Clip
    {
        std::wstring Id{};
        ClipKind Kind{ ClipKind::Notes };
        std::wstring Name{};
        std::optional<uint32_t> Color{};        // 0xRRGGBB, or the track's color
        int64_t Length{ TicksPerQuarterNote * 4 };
        bool Loop{ true };

        // Sorted by tick, then by note number, so playback and drawing never search.
        std::vector<Note> Notes{};

        // Sorted by tick. Messages at one tick keep the order they were written in, because that
        // order is often the difference between a bank select landing before or after its
        // program change.
        std::vector<ClipEvent> Events{};

        // The seed for chance, patterns and generators. Saved, so playback is the same every time.
        uint32_t Seed{ 0 };

        // The words the seed was made from, when it was typed as words (design section 28). Shown
        // in place of the number. Empty when the seed is just a number.
        std::wstring SeedWords{};

        ClipOrigin Origin{ ClipOrigin::Unknown };

        // Follow key (Key and chords proposal, section 3), for notes clips and melodic patterns:
        // the notes were written in WrittenRoot and WrittenScale, and play moved by scale steps
        // into the song's key wherever the Key and chords row has a different one. Notes never
        // change to fit chords.
        bool FollowKey{ false };
        uint8_t WrittenRoot{ 0 };
        ScaleKind WrittenScale{ ScaleKind::Major };

        // The file it was imported from, or the device it was recorded from.
        std::wstring OriginDetail{};

        // Settings of a clip kind this version doesn't know, kept exactly as written.
        winrt::Windows::Data::Json::JsonObject Settings{ nullptr };

        // A pattern clip's steps. Its notes are worked out from them (see RefreshPatternPreview),
        // so drawing a pattern is drawing notes, and they aren't saved.
        std::optional<PatternSettings> Pattern{};

        // A generator clip's settings. Like a pattern, its notes are worked out, not saved.
        std::optional<GeneratorSettings> Generator{};

        // Inside a placement of this clip, and while it's launched, a lane here wins over the
        // track's lane for the same target.
        std::vector<AutomationLane> Lanes{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    // Text at a moment. Never sent to a device.
    struct Tag
    {
        int64_t Tick{ 0 };
        std::wstring Text{};
        std::optional<uint32_t> Color{};

        bool operator==(Tag const&) const = default;
    };

    enum class ProtocolChoice : uint8_t
    {
        // What the destination's function block, or group terminal block, says it speaks.
        Automatic = 0,
        Midi1 = 1,
        Midi2 = 2,
    };

    inline constexpr uint16_t AllChannels = 0xFFFF;

    // What a track records, one bit each. System exclusive has its own switch because it's off
    // unless asked for.
    inline constexpr uint8_t RecordNotes = 0x01;
    inline constexpr uint8_t RecordControllers = 0x02;
    inline constexpr uint8_t RecordPitchBend = 0x04;
    inline constexpr uint8_t RecordPressure = 0x08;
    inline constexpr uint8_t RecordProgram = 0x10;
    inline constexpr uint8_t RecordEverything = 0x1F;

    // Keep played notes in (design section 78): notes played live on an armed track's source move
    // to the nearest note of the song's key, or of the chord playing, before they're echoed,
    // recorded or reach the track's arpeggiator. Saved in the file, so only add.
    enum class KeepNotesIn : uint8_t
    {
        Off = 0,
        Key = 1,
        Chord = 2,
    };

    struct TrackSource
    {
        EndpointRef Endpoint{};
        int8_t Group{ -1 };                     // -1 is any group
        uint16_t Channels{ AllChannels };       // one bit per channel
        bool SystemExclusive{ false };
        uint8_t Record{ RecordEverything };

        // What's played on the source goes straight to the destination while the track is armed.
        bool Echo{ true };

        KeepNotesIn KeepNotes{ KeepNotesIn::Off };

        bool operator==(TrackSource const&) const = default;
    };

    struct TrackDestination
    {
        EndpointRef Endpoint{};
        uint8_t Group{ 0 };
        int8_t Channel{ 0 };                    // -1 keeps each message's own channel
        ProtocolChoice Protocol{ ProtocolChoice::Automatic };

        bool operator==(TrackDestination const&) const = default;
    };

    // Which placement this is while the sequence is open (PlacementIdentity.h). 0 is none yet.
    using PlacementId = uint64_t;
    inline constexpr PlacementId NoPlacementId{ 0 };

    // A clip placed on the timeline. The same clip can be placed many times: it's one clip, so an
    // edit reaches every placement.
    struct Placement
    {
        std::wstring ClipId{};
        int64_t Tick{ 0 };

        // How long it plays, which can be longer than the clip when the clip loops. 0 is the
        // clip's own length.
        int64_t Length{ 0 };

        // Never saved, and not part of the placement's value: two placements of the same clip at
        // the same tick are equal whatever their ids. Code that copies a placement to make another
        // one sets this back to NoPlacementId, so the new one gets an id of its own.
        PlacementId RuntimeId{ NoPlacementId };

        bool operator==(Placement const& other) const noexcept
        {
            return ClipId == other.ClipId && Tick == other.Tick && Length == other.Length;
        }
    };

    // How a score writes a track's notes (MusicXmlExport.h). Notation only: what the track plays,
    // its channel and its playback don't change.
    enum class TrackNotation : uint8_t
    {
        // Drums when the track's notes all go to channel 10, the General MIDI drum channel.
        // Pitched notes otherwise.
        Auto = 0,
        Pitched = 1,
        Percussion = 2,
    };

    struct TrackScript
    {
        std::wstring File{};
        // Immutable so undo and playback snapshots need not copy the same source text.
        // Null means the file is missing, distinct from an empty script.
        std::shared_ptr<std::string const> Bytes{};
        bool Enabled{ true };
        bool PassThroughOnError{ false };
        bool ChangedOutside{ false };
    };

    struct Track
    {
        std::wstring Id{};
        bool IsFolder{ false };
        std::wstring Name{};
        uint32_t Color{ 0x9E9E9E };
        bool Pinned{ false };
        bool Muted{ false };
        bool Soloed{ false };

        // Live transpose (design section 66): while playing, the transpose keyboard moves what
        // the track plays. Never on a folder. Off for new tracks, because drums moved by a fifth
        // play the wrong drums.
        bool Transpose{ false };

        // Folders only. Kept in the file so a sequence opens the way it was left.
        bool Open{ true };

        // How tall the row is, in pixels at 100% scaling. 0 is the standard height for its kind.
        // Kept in the file like Open, but changing it isn't an edit to undo.
        uint16_t Height{ 0 };

        TrackSource Source{};
        TrackDestination Destination{};

        // Plays the track's messages this many milliseconds later (positive) or earlier
        // (negative), to line up a device that sounds early or late. Only playback moves: the
        // notes stay where they are, and exports don't change. On top of the offset MIDI Settings
        // gives the device.
        int16_t PlaybackOffsetMs{ 0 };

        // Sent before the first note. Their ticks are ignored.
        std::vector<ClipEvent> Startup{};

        // The name of the sound the start-up program change picks, as it was picked: from the
        // device's own list or General MIDI's. Empty for a number typed in that's in neither.
        std::wstring SoundName{};

        std::vector<Placement> Timeline{};

        // One per scene. Empty is a slot with no clip.
        std::vector<std::wstring> Slots{};

        std::vector<Tag> Tags{};

        // Automation on the timeline, drawn under the track while LanesOpen.
        std::vector<AutomationLane> Lanes{};
        bool LanesOpen{ true };

        // Folders only.
        std::vector<Track> Children{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };

        // The sequence's Intensity (design section 75) scales the velocity of the notes the track
        // plays. On for every track, since only notes are changed.
        bool FollowsIntensity{ true };

        // Repeat and Half time (design section 74) act on the track. On for every track; turned
        // off, the track plays straight through them. Not for folders.
        bool Effects{ true };

        // Mute group (design section 76): 1 to 8 for A to H, 0 for none. Unmuting a track in a
        // group mutes the other tracks in it (MuteGroups.h).
        uint8_t MuteGroup{ 0 };

        // Whether a score writes the notes as pitches or as drums. Never on a folder.
        TrackNotation Notation{ TrackNotation::Auto };
        std::optional<TrackScript> Script{};
    };

    // What a scene does by itself once it has played a while (design section 71): launch
    // another scene, or stop every track.
    enum class SceneThenAction : uint8_t
    {
        Nothing = 0,
        Next = 1,           // the last scene goes round to the first
        Previous = 2,       // the first goes round to the last
        First = 3,
        Pick = 4,           // the scene SceneThen::Scene names
        Random = 5,         // any scene, this one too
        RandomOther = 6,    // any scene but this one
        Stop = 7,           // every track stops, and playback runs on
    };

    inline constexpr int32_t MinimumSceneThenBars = 1;
    inline constexpr int32_t MaximumSceneThenBars = 64;
    inline constexpr int32_t DefaultSceneThenBars = 8;

    struct SceneThen
    {
        SceneThenAction Action{ SceneThenAction::Nothing };

        // Pick: the id of the scene to launch.
        std::wstring Scene{};

        // After this many bars, counted in bar lines, so a scene launched part way through a bar
        // counts that bar as its first. Or, when AfterLongestClip, once its longest clip has
        // played through once (a scene with no clips counts bars).
        int32_t Bars{ DefaultSceneThenBars };
        bool AfterLongestClip{ false };

        bool operator==(SceneThen const&) const = default;
    };

    struct Scene
    {
        std::wstring Id{};
        std::wstring Name{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };

        // After Unknown, so scenes made as { id, name, unknown } stay as they were.
        SceneThen Then{};

        // The performance state (design section 80) the scene recalls when it launches, by id.
        // Empty for none.
        std::wstring State{};
    };

    // ---- performance states (design section 80, PerformanceStates.h) ----

    inline constexpr size_t MaximumPerformanceStates = 64;
    inline constexpr size_t MaximumPerformanceStateName = 100;

    // The mixer strip's controllers a state keeps: volume, pan, expression, reverb, chorus and
    // delay (MixerSlots.h).
    inline constexpr std::array<uint8_t, 6> PerformanceStateControllers{ 7, 10, 11, 91, 93, 94 };

    struct StateController
    {
        uint8_t Number{ 0 };

        // As the track's start-up message keeps it: 32 bits.
        uint32_t Value{ 0 };

        bool operator==(StateController const&) const = default;
    };

    // One track as a state keeps it. A folder keeps only its mute and solo.
    struct TrackState
    {
        std::wstring TrackId{};
        bool Muted{ false };
        bool Soloed{ false };
        bool Transpose{ false };
        bool FollowsIntensity{ true };
        bool Effects{ true };

        // Only the mixer controllers the track set. One it never set is left alone on recall.
        std::vector<StateController> Controllers{};

        // Members a newer version wrote, as JSON text ("key": value, ...), written back as they were.
        std::wstring Unknown{};

        bool operator==(TrackState const&) const = default;
    };

    // A named snapshot of the mixer, the T switches, the live transpose button and amount, and
    // Intensity and Variation. Not the live tempo: a state is the mix, and a tempo change is a
    // move from one place to another, with its own timing.
    struct PerformanceState
    {
        std::wstring Id{};
        std::wstring Name{};
        std::vector<TrackState> Tracks{};

        // The sequence's live transpose button, and the amount the transpose keyboard set, in
        // semitones from the no-transpose key, as the engine keeps it.
        bool LiveTranspose{ true };
        int32_t TransposeAmount{ 0 };

        uint8_t Intensity{ 100 };
        uint8_t Variation{ 100 };

        // Members a newer version wrote, as JSON text, written back as they were.
        std::wstring Unknown{};

        bool operator==(PerformanceState const&) const = default;
    };

    struct TempoPoint
    {
        int64_t Tick{ 0 };
        double BeatsPerMinute{ 120.0 };

        // A straight line in beats per minute from here to the next point.
        bool RampToNext{ false };

        bool operator==(TempoPoint const&) const = default;
    };

    inline constexpr double MinimumBeatsPerMinute = 10.0;
    inline constexpr double MaximumBeatsPerMinute = 999.0;

    struct MeterChange
    {
        int64_t Tick{ 0 };                      // always at the start of a bar
        uint8_t Numerator{ 4 };                 // 1 to 32
        uint8_t Denominator{ 4 };               // 1, 2, 4, 8, 16 or 32

        bool operator==(MeterChange const&) const = default;
    };

    // What follows a syllable, as RP-017 and the MIDI 2.0 Lyric Data message mark it: a space, a
    // carriage return, or a carriage return and line feed.
    enum class LyricEnd : uint8_t
    {
        None = 0,           // the word goes on in the next syllable
        Word = 1,
        Line = 2,
        Paragraph = 3,
    };

    // One sung syllable, at the tick its note starts. No text is a melisma: the syllable before
    // keeps being sung.
    struct Lyric
    {
        int64_t Tick{ 0 };
        std::wstring Text{};
        LyricEnd End{ LyricEnd::None };

        // How to read the syllable, shown in small type above it, like the kana over a kanji.
        // RP-026 and MIDI 2.0 call it ruby. Empty for none.
        std::wstring Ruby{};

        bool operator==(Lyric const&) const = default;
    };

    // How many sets of words a song can hold, counting the main one. Every syllable in every set
    // counts against SequenceLimits::MaximumLyrics.
    inline constexpr size_t MaximumLyricStreams = 16;
    inline constexpr size_t MaximumLyricStreamIdLength = 64;
    inline constexpr size_t MaximumLyricStreamNameLength = 128;

    // Another set of words sung with the song, usually in another language. Its syllables and line
    // breaks have their own timing.
    struct LyricStream
    {
        // Made once and never changed: not from the language, the words or the place in the list.
        std::wstring Id{};

        // What the person calls it. Empty shows the language.
        std::wstring Name{};

        // BCP 47. Empty when no one said.
        std::wstring Language{};
        std::vector<Lyric> Syllables{};
        std::wstring RubyLanguage{};

        // The track that sings these words. Empty, or a track that's gone, means the main words'
        // singer.
        std::wstring TrackId{};

        // The MIDI 2.0 channel these words are sent on, 0 to 15. None doesn't send them.
        std::optional<uint8_t> Channel{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    // The optional lyrics track (design section 23).
    struct LyricsTrack
    {
        // BCP 47, such as "en" or "ja". Empty when no one said.
        std::wstring Language{};

        // The track that sings the words: its notes place them, and it sends them as it plays.
        std::wstring TrackId{};

        // Sorted by tick.
        std::vector<Lyric> Syllables{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };

        // The language of the ruby, also BCP 47. Empty when no one said.
        std::wstring RubyLanguage{};

        // The other sets of words, in the order they're shown. Up to MaximumLyricStreams - 1.
        std::vector<LyricStream> Streams{};

        // The main words' ID and name, as a stream has. The ID is given when there are other
        // streams, so it survives being swapped with one.
        std::wstring Id{};
        std::wstring Name{};

        // The channel the main words are sent on once another stream sends: 0 when none.
        std::optional<uint8_t> Channel{};
    };

    // ---- key and chords (#1326 follow-up, Pete's proposal of November 1 2026) ----

    // A chord's name is its root, spelled in the key, then the suffix for its type. The chord types
    // and scales live in midi-app-shared\ChordTheory.h, so the Windows MIDI Multitool spells,
    // reads and voices a chord the same way.
    using ChordType = midiapp::ChordType;

    // Where a key starts. It lasts until the next one.
    struct KeyChange
    {
        int64_t Tick{ 0 };
        uint8_t Root{ 0 };                      // 0 is C
        ScaleKind Scale{ ScaleKind::Major };

        bool operator==(KeyChange const&) const = default;
    };

    // A chord on the Key and chords row. Like a clip, it has a start and a length.
    struct ChordEvent
    {
        int64_t Tick{ 0 };
        int64_t Length{ TicksPerQuarterNote * 4 };
        uint8_t Root{ 0 };                      // 0 is C
        ChordType Type{ ChordType::Major };
        std::optional<uint8_t> Bass{};          // a note other than the root, as in C/E

        bool operator==(ChordEvent const&) const = default;
    };

    // The optional Key and chords row, pinned under Tempo and meter.
    struct HarmonyTrack
    {
        // Sorted by tick. Empty: no key yet.
        std::vector<KeyChange> Keys{};

        // Sorted by tick. They don't overlap.
        std::vector<ChordEvent> Chords{};

        // Hidden keeps the keys and chords; the row just isn't shown.
        bool Hidden{ false };

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };
    };

    struct Sequence
    {
        // The version a file was read at, kept so a save never lowers it. A new sequence starts at
        // the base: a save writes the greater of this and what the content needs.
        uint32_t FileVersion{ BaseFileVersion };

        // The name exports carry. Starts out as the file name.
        std::wstring Name{};

        // The copyright notice exports carry, as the person wrote it.
        std::wstring Copyright{};

        std::optional<midiapp::ContentProvenance> Provenance{};

        // Sorted by tick, and always starting at tick 0.
        std::vector<TempoPoint> Tempo{ TempoPoint{} };
        std::vector<MeterChange> Meter{ MeterChange{} };

        // How tall the Tempo and meter row is, in pixels at 100% scaling. 0 is the standard
        // height. Kept in the file like a track's height, and not an edit to undo either.
        uint16_t TempoRowHeight{ 0 };

        // The Meter row under Tempo and meter, with a flag for each meter change (design section 37).
        // Showing or hiding it is an edit to undo, like the Key and chords row.
        bool ShowMeterRow{ false };

        // The global live transpose button by the transport (design section 66). On by default.
        // Kept in the file like the row heights, and not an edit to undo either.
        bool LiveTranspose{ true };

        // Tags on the Tempo and meter track: about the whole sequence.
        std::vector<Tag> Tags{};

        std::vector<Scene> Scenes{};

        // The top level, in order. Folders hold the rest.
        std::vector<Track> Tracks{};

        std::vector<Clip> Clips{};

        std::optional<LyricsTrack> Lyrics{};

        std::optional<HarmonyTrack> Harmony{};

        winrt::Windows::Data::Json::JsonObject Unknown{ nullptr };

        // Intensity and Variation (design section 75), in percent: the velocity of tracks that
        // follow Intensity (0 to 150), and how busy generators that follow Variation are (0 to
        // 200). Kept in the file like the live transpose button, and not edits to undo either.
        uint8_t Intensity{ 100 };
        uint8_t Variation{ 100 };

        // Controllers learned for Intensity and Variation, at most one for each.
        std::vector<ControllerMapping> Controllers{};

        // Performance states (design section 80), in the order the lists show them.
        std::vector<PerformanceState> States{};
    };

    // ---- finding things ----

    Track* FindTrack(_In_ Sequence& sequence, _In_ std::wstring_view id) noexcept;
    Track const* FindTrack(_In_ Sequence const& sequence, _In_ std::wstring_view id) noexcept;
    Clip* FindClip(_In_ Sequence& sequence, _In_ std::wstring_view id) noexcept;
    Clip const* FindClip(_In_ Sequence const& sequence, _In_ std::wstring_view id) noexcept;

    // Depth first, in the order the rows are drawn. Return false to stop.
    void ForEachTrack(
        _In_ Sequence const& sequence,
        _In_ std::function<bool(Track const& track, size_t depth)> const& visit);

    size_t CountTracks(_In_ Sequence const& sequence) noexcept;

    // How many timeline placements and launcher slots use this clip.
    size_t CountClipUses(_In_ Sequence const& sequence, _In_ std::wstring_view clipId) noexcept;

    // Short, readable and unique enough for a file: "t-3f2b8c1e9a7d5b30".
    std::wstring NewId(_In_ std::wstring_view prefix);

    // The lowest file version that can hold what the sequence uses: BaseFileVersion for a
    // sequence with no later feature in it, and the highest version among the features it does
    // use otherwise. A save writes the greater of this and Sequence::FileVersion.
    uint32_t MinimumFileVersion(_In_ Sequence const& sequence) noexcept;

    // The version a save writes: never below the version the file was read at, and never below
    // what its content needs.
    uint32_t FileVersionToWrite(_In_ Sequence const& sequence) noexcept;

    // Puts a sequence into the shape the rest of the app relies on: sorted notes, events, tags,
    // tempo and meter, a tempo and meter at tick 0, values in range, one slot per scene, and no
    // placement or slot naming a clip that doesn't exist. Run after reading and after importing.
    void NormalizeSequence(_Inout_ Sequence& sequence);

    void SortClip(_Inout_ Clip& clip);

    // ---- tempo and meter ----

    // Turns ticks into time and back with the tempo map, ramps included. Built once, then asked
    // many times, so the playback engine never walks the map from the start.
    class TempoMap
    {
    public:
        TempoMap() = default;
        explicit TempoMap(_In_ std::vector<TempoPoint> const& points);

        double SecondsAtTick(_In_ int64_t tick) const noexcept;
        int64_t TickAtSeconds(_In_ double seconds) const noexcept;
        double BeatsPerMinuteAtTick(_In_ int64_t tick) const noexcept;

    private:
        struct Segment
        {
            int64_t StartTick{ 0 };
            int64_t EndTick{ 0 };              // the next segment's start, or no end for the last
            double StartSeconds{ 0 };
            double StartBeatsPerMinute{ 120 };
            double EndBeatsPerMinute{ 120 };   // the same as the start when the segment holds
        };

        size_t SegmentIndexAtTick(_In_ int64_t tick) const noexcept;
        size_t SegmentIndexAtSeconds(_In_ double seconds) const noexcept;

        std::vector<Segment> m_segments{ Segment{ 0, INT64_MAX, 0, 120, 120 } };
    };

    struct BarPosition
    {
        int64_t Bar{ 1 };                       // counted from 1, the way people count bars
        int64_t Beat{ 1 };                      // counted from 1
        int64_t TicksIntoBeat{ 0 };
    };

    int64_t TicksPerBeat(_In_ MeterChange const& meter) noexcept;
    int64_t TicksPerBar(_In_ MeterChange const& meter) noexcept;
    MeterChange const& MeterAtTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;
    BarPosition BarPositionAtTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;

    // The tick where a bar starts. Bar 1 is tick 0.
    int64_t TickAtBar(_In_ std::vector<MeterChange> const& meter, _In_ int64_t bar) noexcept;

    // ---- values ----

    // MIDI 2.0 bit scaling (M2-115), min-center-max. Scaling down a value that was scaled up
    // gives back the original, so a part played on a MIDI 1.0 keyboard plays back to a MIDI 1.0
    // synth exactly as played.
    uint32_t ScaleUp(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;
    uint32_t ScaleDown(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;

    // Whether a note with less than 100% chance plays on this pass. Depends only on the clip's
    // seed, the pass and the note, so playing from the start always gives the same notes and an
    // export writes what you heard.
    bool NotePlaysOnPass(
        _In_ Note const& note,
        _In_ uint32_t clipSeed,
        _In_ uint32_t noteIndex,
        _In_ uint64_t pass) noexcept;

    // The number of words in a Universal MIDI Packet, from its message type.
    uint8_t UmpWordCount(_In_ uint32_t firstWord) noexcept;

    // ---- automation ----

    // A lane's value at a tick. Before its first point the lane holds the first point's value, and
    // after its last point the last one's. Nothing for a lane with no points.
    std::optional<uint32_t> LaneValueAt(_In_ AutomationLane const& lane, _In_ int64_t tick) noexcept;

    // Whether the line from a point ramps to the next point rather than holding. A program lane
    // always holds, and two points at one tick are a jump, not a ramp.
    bool LaneRampsAfter(_In_ AutomationLane const& lane, _In_ size_t pointIndex) noexcept;

    // Two lanes that change the same thing, so a clip's lane stands in for the track's.
    bool SameLaneTarget(_In_ AutomationLane const& a, _In_ AutomationLane const& b) noexcept;

    // How many bits of a lane's value a destination gets: all 32 over MIDI 2.0, and 7 or 14 over
    // MIDI 1.0. A program is 7 bits either way.
    uint8_t LaneResolutionBits(_In_ LaneTarget target, _In_ bool midi2) noexcept;

    // Lane numbers and channels in range, points in order, and an id for each lane.
    void NormalizeLanes(_Inout_ std::vector<AutomationLane>& lanes);

    // MIDI files carry UTF-8. Anything that isn't well formed comes back as U+FFFD, not a guess.
    std::string ToUtf8(_In_ std::wstring_view text);
    std::wstring FromUtf8(_In_ std::string_view bytes);
}
