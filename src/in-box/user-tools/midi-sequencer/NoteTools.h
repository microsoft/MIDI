// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The piano roll's note tools (design section 34): edits that act on the selected notes, or on
// the whole clip when nothing is selected. Timing (quantize with strength and swing, humanize,
// groove from another clip, time feel, ratchet, trill), length (legato, fixed, percent), clean up
// (overlaps of the same note, duplicates, very short notes), pitch (transpose in the key, fit to
// the chords, voicing, voice leading, mirror, reverse), values (velocity, release velocity,
// chance) and selecting (top or bottom note of each chord, every Nth, on or off the beat, ...).
//
// Every tool is a pure function of the notes and its settings. It hands back the notes it took
// out and the notes it put in, which the window shows as a preview and then applies as one undo
// step. Anything random comes from a seed kept with the settings, so the same settings always
// give the same result. Free of pch.h and XAML like the rest of the model, so the unit tests use
// the same code.

#include <sal.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // What a tool changed.
    struct NoteToolResult
    {
        std::vector<Note> Removed{};
        std::vector<Note> Added{};

        bool Empty() const noexcept { return Removed.empty() && Added.empty(); }
    };

    // Where the notes are in the song, which the tools need for beats, milliseconds and harmony.
    struct NoteToolContext
    {
        std::vector<MeterChange> const* Meter{ nullptr };   // song ticks; 4/4 when absent
        TempoMap const* Tempo{ nullptr };                    // 120 BPM when absent
        int64_t ClipStart{ 0 };                              // where the clip plays in the song

        // The song's key, from the Key and chords row, and the chords under the clip, in clip
        // ticks. Empty when the song has no key.
        std::optional<std::array<bool, 12>> InKey{};

        struct Chord
        {
            int64_t Start{ 0 };
            int64_t End{ 0 };
            std::array<bool, 12> Tones{};
        };

        std::vector<Chord> Chords{};
    };

    // ---- curves ----

    // A shape from 0 to 1 that starts at 0 and ends at 1. Amount, from 0 to 1, is how strongly it
    // bends; 0 is a straight line for every shape.
    enum class CurveShape : uint8_t
    {
        Straight = 0,
        FastFirst = 1,      // rises quickly, then levels off
        SlowFirst = 2,      // rises slowly, then quickly
        SCurve = 3,         // slow, quick, slow
    };

    double ShapeCurve(_In_ CurveShape shape, _In_ double x, _In_ double amount) noexcept;

    // ---- chords ----

    // Notes that start within windowMs of the first note of their group, ordered by start, then
    // note number. A note on its own is a group of one.
    std::vector<std::vector<Note>> FindChords(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ double windowMs);

    // ---- timing ----

    struct QuantizeSettings
    {
        int64_t Grid{ 240 };
        double Strength{ 1.0 };             // 0 to 1
        double Swing{ 0.5 };                // 0.5 is straight, 0.75 is the most
        double Keep{ 0.0 };                 // 0 to 0.5 of the grid: notes this close stay put
        bool Ends{ false };                 // also put the ends on the grid
    };

    NoteToolResult Quantize(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ QuantizeSettings const& settings);

    struct HumanizeSettings
    {
        double TimingMs{ 10.0 };
        double VelocityPercent{ 8.0 };      // of the note's own velocity
        double LengthPercent{ 0.0 };
        bool TighterOnBeat{ true };
        uint32_t Seed{ 1 };
    };

    NoteToolResult Humanize(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ HumanizeSettings const& settings);

    // The feel of a clip: for each grid step in a bar, how far its notes sit from the grid and how
    // loud they are next to the clip's average.
    struct Groove
    {
        int64_t Grid{ 240 };
        std::vector<double> Offsets{};          // ticks, one for each step of a bar
        std::vector<double> Accents{};          // 1 is average
    };

    Groove ExtractGroove(_In_ std::vector<Note> const& source, _In_ NoteToolContext const& sourceContext, _In_ int64_t grid);

    struct GrooveSettings
    {
        double TimingStrength{ 1.0 };
        double VelocityStrength{ 0.5 };
    };

    NoteToolResult ApplyGroove(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ Groove const& groove, _In_ GrooveSettings const& settings);

    // Speeds up or slows down across the notes. The first start and the last end stay put.
    struct TimeFeelSettings
    {
        bool SpeedUp{ true };
        double Amount{ 0.5 };
    };

    NoteToolResult TimeFeel(_In_ std::vector<Note> const& notes, _In_ TimeFeelSettings const& settings);

    // Each note becomes several, inside its own length.
    struct RatchetSettings
    {
        uint32_t Count{ 4 };                    // 2 to 32
        CurveShape Spacing{ CurveShape::Straight };
        double SpacingAmount{ 0.5 };
        double EndVelocity{ 1.0 };              // the last repeat's velocity next to the first
        double Gate{ 0.5 };                     // how much of each repeat's space it sounds
    };

    NoteToolResult Ratchet(_In_ std::vector<Note> const& notes, _In_ RatchetSettings const& settings);

    // The note a trill alternates with, above the note it starts from.
    enum class TrillInterval : uint8_t
    {
        InKey = 0,          // the next note of the key; a whole step when there's no key
        HalfStep = 1,
        WholeStep = 2,
        MinorThird = 3,
        Custom = 4,         // CustomSemitones
    };

    // Each note becomes a fast back and forth between itself and an upper note, inside its own
    // length. A note too short for two notes of the trill, or whose upper note would be above
    // 127, stays as it is.
    struct TrillSettings
    {
        TrillInterval Interval{ TrillInterval::InKey };
        int32_t CustomSemitones{ 2 };           // 1 to 12
        bool ByCount{ false };                  // the speed is Count notes, not a note value
        int64_t Step{ 120 };                    // ticks for each note of the trill
        uint32_t Count{ 8 };                    // notes in each trill, 2 to 128
        bool StartOnUpper{ false };
        bool EndOnMain{ true };                 // the last main note is held over a last upper note
        CurveShape Spacing{ CurveShape::Straight };
        double SpacingAmount{ 0.5 };
        double Gate{ 0.9 };                     // how much of each note's space it sounds
        double UpperVelocity{ 0.9 };            // the upper notes' velocity next to the main note's
        double Loose{ 0.0 };                    // 0 to 1: small differences in timing
        uint32_t Seed{ 1 };
    };

    NoteToolResult Trill(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ TrillSettings const& settings);

    // ---- length ----

    enum class LengthMode : uint8_t
    {
        Legato = 0,         // to the next start, less the gap
        Fixed = 1,
        Percent = 2,
    };

    struct LengthSettings
    {
        LengthMode Mode{ LengthMode::Legato };
        int64_t Ticks{ 240 };                   // the gap for Legato, the length for Fixed
        double Percent{ 50.0 };
    };

    NoteToolResult SetLengths(_In_ std::vector<Note> const& notes, _In_ LengthSettings const& settings);

    // ---- clean up ----

    struct CleanUpSettings
    {
        bool Overlaps{ true };          // a note shortened where the same note starts again
        bool Duplicates{ true };        // the same note at the same time: the loudest stays
        bool Short{ false };
        double ShortMs{ 15.0 };
    };

    NoteToolResult CleanUp(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ CleanUpSettings const& settings);

    // How many notes overlap a later note of the same number on the same channel.
    size_t CountSameNoteOverlaps(_In_ std::vector<Note> const& notes);

    // ---- pitch ----

    // Up or down by notes of the key. Notes outside the key move with the key note just below.
    // Without a key, by semitones.
    NoteToolResult TransposeInKey(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ int32_t steps);

    enum class FitWhich : uint8_t
    {
        All = 0,
        OnBeats = 1,
        Long = 2,           // a beat long or more
    };

    // Notes that aren't in the chord at their time move to its nearest note. Where there's no
    // chord, to the nearest note of the key.
    NoteToolResult FitToChords(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ FitWhich which);

    enum class VoicingKind : uint8_t
    {
        InversionUp = 0,
        InversionDown = 1,
        Close = 2,
        Open = 3,
        Drop2 = 4,
        Drop3 = 5,
        OctaveBelow = 6,
        SmoothLeading = 7,
    };

    NoteToolResult Voice(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ VoicingKind kind);

    // Both lists are low to high. Previews keep a separate bass below the moving voices.
    std::vector<int32_t> SmoothVoicing(_In_ std::vector<int32_t> const& numbers,
        _In_ std::vector<int32_t> const& previous, _In_ int32_t minimum = 0);

    // Upside down around a note. In the key, by notes of the key.
    NoteToolResult Mirror(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ uint8_t around, _In_ bool inKey);

    // Back to front, inside the time the notes take.
    NoteToolResult Reverse(_In_ std::vector<Note> const& notes);

    // ---- strum (the strum proposal; SequenceStrum.h has the shapes) ----

    enum class StrumDirection : uint8_t
    {
        Down = 0,           // lowest note first
        Up = 1,             // highest note first
        ByBeat = 2,         // down on the beat, up off it, the way a hand moves
        Random = 3,
    };

    struct StrumSettings
    {
        double SpreadMs{ 35.0 };            // first note to last
        bool InTicks{ false };              // so the spread changes with the tempo
        int64_t SpreadTicks{ 60 };
        StrumShape Shape{ StrumShape::SpeedingUp };
        double Bend{ 0.5 };                 // 0 to 1
        StrumDirection Direction{ StrumDirection::Down };
        StrumLands Lands{ StrumLands::First };
        bool KeepBass{ false };             // the lowest note on the beat, the rest after it; Lands doesn't apply
        double Tilt{ 0.0 };                 // -0.5 to 0.5: positive makes the first notes louder
        double Loose{ 0.0 };                // 0 to 1: small differences from strum to strum
        uint32_t Seed{ 1 };
    };

    // Spreads the notes of each chord (notes that start within 30 ms of each other) along the
    // shape. It starts from where the notes were before any earlier strum, so strumming again
    // replaces the last strum rather than adding to it. Every note's end stays where it was. Each
    // note keeps how far its start moved in StrumOffset, which Remove strum uses.
    NoteToolResult Strum(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ StrumSettings const& settings);

    // Puts strummed notes back where they were before the strum. Velocity changes stay.
    NoteToolResult RemoveStrum(_In_ std::vector<Note> const& notes);

    // How many of the notes a strum moved.
    size_t CountStrummed(_In_ std::vector<Note> const& notes) noexcept;

    // ---- velocity, release velocity and chance ----

    enum class ValueTarget : uint8_t
    {
        Velocity = 0,
        ReleaseVelocity = 1,
        Chance = 2,
    };

    enum class ValueMode : uint8_t
    {
        Set = 0,            // First
        Change = 1,         // plus or minus First percent
        Scale = 2,          // around the average, First percent (below 100 squeezes, above spreads)
        Ramp = 3,           // First to Second along the curve
        Accent = 4,         // First percent louder on beats, twice that on the first beat of a bar
        Random = 5,         // plus or minus First percent
    };

    struct ValueSettings
    {
        ValueTarget Target{ ValueTarget::Velocity };
        ValueMode Mode{ ValueMode::Set };
        double First{ 75.0 };               // percent
        double Second{ 100.0 };
        CurveShape Curve{ CurveShape::Straight };
        double CurveAmount{ 0.5 };
        uint32_t Seed{ 1 };
    };

    NoteToolResult SetValues(_In_ std::vector<Note> const& notes, _In_ NoteToolContext const& context, _In_ ValueSettings const& settings);

    // ---- selecting ----

    enum class SelectKind : uint8_t
    {
        TopOfChords = 0,
        BottomOfChords = 1,
        SameNotes = 2,          // every note with a number the selection has
        EveryNth = 3,
        OnBeats = 4,
        OffBeats = 5,
        VelocityRange = 6,
        OutsideKey = 7,
        Invert = 8,
        StartsBefore = 9,       // notes that start before Tick, so not one that starts at Tick
        StartsFrom = 10,        // notes that start at Tick or later
        PitchRange = 11,        // note numbers from Low to High
    };

    struct SelectSettings
    {
        SelectKind Kind{ SelectKind::TopOfChords };
        uint32_t Every{ 2 };            // for EveryNth
        uint32_t Offset{ 0 };
        double Low{ 0.0 };              // percent for VelocityRange, a note number for PitchRange
        double High{ 50.0 };
        int64_t Tick{ 0 };              // from the clip's start, for StartsBefore and StartsFrom
    };

    // Picks from the selection, or from the whole clip when the selection is empty. SameNotes,
    // Invert, StartsBefore and StartsFrom always look at the whole clip.
    std::vector<Note> SelectNotes(_In_ std::vector<Note> const& all, _In_ std::vector<Note> const& selection, _In_ NoteToolContext const& context, _In_ SelectSettings const& settings);

    // ---- editing by hand (#1378) ----

    // Dragging a note's left edge: the start moves by delta ticks and the end stays where it was.
    // The start never goes before the clip's start, and the note never gets shorter than
    // minimumLength. A note already shorter than that can get longer but not shorter.
    Note MoveNoteStart(_In_ Note note, _In_ int64_t delta, _In_ int64_t minimumLength) noexcept;

    // How "Change selected notes" changes one value of every note.
    enum class ChangeHow : uint8_t
    {
        Keep = 0,
        Set = 1,
        Add = 2,            // a negative amount takes away
        Scale = 3,          // by Amount percent
        Randomize = 4,      // up to Amount either way, most changes small, the way Humanize is
    };

    struct ChangeField
    {
        ChangeHow How{ ChangeHow::Keep };
        double Amount{ 0.0 };
    };

    // Velocity counts in MIDI 1.0 steps, 1 to 127, but keeps a 16-bit note's finer value when it
    // adds, scales or randomizes. Scale makes each note louder or quieter by the percent.
    //
    // Length and Start count in ticks. Length scales each note's own length. Set start puts the
    // first note there and the rest keep their distance from it; Scale start stretches the
    // distances from the first note. Starts stay from 0 to the clip's end.
    //
    // Pitch counts in note numbers (Set) or semitones. Scale pitch stretches the distances from
    // the lowest note.
    struct ChangeNotesSettings
    {
        ChangeField Velocity{};
        ChangeField Length{};
        ChangeField Start{};
        ChangeField Pitch{};
        int64_t ClipLength{ 0 };            // 0 when there's no end to keep starts before
        uint32_t Seed{ 1 };
    };

    NoteToolResult ChangeNotes(_In_ std::vector<Note> const& notes, _In_ ChangeNotesSettings const& settings);

    // Move selected notes to another track: where they go on the target track so each keeps its
    // place in the song. Into a notes clip the track already plays there, when one placement of it
    // covers every note without looping and nothing else uses the clip; otherwise into a new clip
    // from the start of the bar of the first note to the end of the bar of the last.
    struct NoteMoveTarget
    {
        std::wstring ClipId{};          // empty for a new clip
        int64_t ClipSongTick{ 0 };      // where that clip, or the new one, starts in the song
        int64_t NewClipLength{ 0 };     // for a new clip
        std::vector<Note> Notes{};      // from that clip's start
    };

    // sourceSongTick is where the notes' own clip starts in the song.
    NoteMoveTarget PlanNoteMove(_In_ Sequence const& sequence, _In_ Track const& target, _In_ std::vector<Note> const& notes, _In_ int64_t sourceSongTick);
}
