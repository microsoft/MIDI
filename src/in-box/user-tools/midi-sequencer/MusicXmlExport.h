// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// MusicXML export: a score of what the sequence plays, as an uncompressed MusicXML 4.0
// score-partwise file (https://www.w3.org/2021/06/musicxml40/). One part for each track, with the
// notes each track's timeline plays, the tempo, meter and keys, the Key and chords row's chord
// symbols, and the lyrics on the part that sings them. Nothing is quantized or moved: every note
// keeps its exact start and length, and lengths that aren't a note value are tied or written as
// a duration only. Overlapping notes go in voices of their own, never merged or cut. What a
// score can't hold is left out and counted, so the export can say so.
//
// A track is written as drums or as pitched notes by its Notation (SequenceModel.h). Drums keep
// their note numbers exactly: each drum is an instrument of the part, played on its MIDI note.
// Pitched notes are spelled in the key, and every one sounds at the pitch it played. A part too
// low for a score's octaves is written an octave up with a transposition that says so.
//
// The sequence is only read. No XAML: the tests compile this unchanged. The same sequence gives
// the same bytes every time.

#include <sal.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "NoteFieldText.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // The longest score an export writes. Past it, the rest is left out and CutShort says so.
    inline constexpr int64_t MaximumMusicXmlMeasures = 10000;

    // The most notes an export writes, over all its parts. The score ends at the last measure
    // that fits, and CutShort says so.
    inline constexpr size_t MaximumMusicXmlNotes = 1000000;

    // The most hidden tempo steps a score's ramps become. Ramps past it are written as a jump at
    // each end.
    inline constexpr size_t MaximumMusicXmlTempoSteps = 65536;

    // A part with more voices than this is hard to read on one staff, so the export says so.
    inline constexpr size_t MusicXmlReadableVoices = 4;

    struct MusicXmlText
    {
        std::wstring Title{};
        std::wstring Composer{};
        std::wstring Copyright{};

        // The name of the app that wrote the file.
        std::wstring Software{};

        // The name of each drum a percussion part plays, from the app's strings. A drum without
        // one is named by its note number.
        std::vector<DrumName> DrumNames{};

        // Every set of words, not just the main ones. The main words are lyric number 1, and each
        // other set follows in order, with its language, on the part that sings it.
        bool AllLyricStreams{ false };
    };

    // What a score has no place for, or can only write another way. Each is a count.
    struct MusicXmlLeftOut
    {
        // Notes and rests whose length, or the part of it in one measure, is no note value, not
        // even tied: written with a duration and no note value.
        size_t UnwrittenLengths{ 0 };

        // Parts with notes below a score's lowest octave (octave 0, which starts at C0, note 12,
        // or C♭0, note 11, in a key with six flats), written an octave up with a transposition
        // that says they sound an octave lower, as a bass guitar's part is. Every note still
        // sounds where it played.
        size_t PartsWrittenOctaveUp{ 0 };

        // Notes left out of a pitched part that needs both ends of MIDI's range at once: notes
        // below octave 0 and notes in octave 9 (C9 and up). This export writes one transposition
        // for a whole part, so the low ones go. Written an octave up, every other part fits: keys
        // run from six flats to five sharps, so no note is spelled B♯ and note 0 is always C-1.
        // Drums are never left out: a drum is written by its note number, not a pitch.
        size_t NotesOutOfRange{ 0 };

        // Notes whose velocity or release velocity has more detail than a score's dynamics keep
        // (MIDI 2.0's 16 bits become MIDI 1.0's 7), or with a per-note attribute.
        size_t NoteDetails{ 0 };

        // Parts with more voices than MusicXmlReadableVoices.
        size_t CrowdedParts{ 0 };

        // Messages in clips that aren't notes: controllers, pitch bend, pressure, program changes,
        // system exclusive and the rest.
        size_t SkippedMessages{ 0 };

        // Start-up messages other than each channel's sound, volume and pan, and those for a
        // channel the part doesn't play on.
        size_t SkippedStartupMessages{ 0 };

        // Automation lanes, on tracks and in clips.
        size_t SkippedLanes{ 0 };

        // Tempo ramps, written as hidden tempo steps between visible marks at their ends.
        size_t TempoRamps{ 0 };

        // Tempo ramps past MaximumMusicXmlTempoSteps, written as a jump at each end.
        size_t TempoRampsAsJumps{ 0 };

        // Keys whose scale MusicXML has no mode for (harmonic minor, the pentatonics, blues),
        // written as major or minor with the same key signature.
        size_t KeyScalesNotNamed{ 0 };

        // Syllables with no note starting where they're sung, written as words under the staff,
        // and melismas with no note to hold them on, which have nothing to write.
        size_t LooseSyllables{ 0 };

        // The small reading text over syllables (ruby). The syllables themselves are kept.
        size_t RubyLeftOut{ 0 };

        // Syllables of lyrics sung by a track that wasn't exported.
        size_t LyricsNotExported{ 0 };

        // Characters an XML file can't hold, in names, tags and lyrics: control characters and
        // broken surrogates. The rest of the text is kept. Each is counted every place it would
        // have been written, so a pitched track's name, which names both the part and its
        // instrument, counts twice.
        size_t UnwritableCharacters{ 0 };

        // The score would be longer than MaximumMusicXmlMeasures, hold more than
        // MaximumMusicXmlNotes notes or more measures over all its parts than a file should, or a
        // track plays more than a render takes. The score ends early.
        bool CutShort{ false };

        bool Any() const noexcept
        {
            return UnwrittenLengths + PartsWrittenOctaveUp + NotesOutOfRange + NoteDetails + CrowdedParts + SkippedMessages +
                SkippedStartupMessages + SkippedLanes + TempoRamps + TempoRampsAsJumps + KeyScalesNotNamed +
                LooseSyllables + RubyLeftOut + LyricsNotExported + UnwritableCharacters > 0 || CutShort;
        }
    };

    struct MusicXmlExport
    {
        // UTF-8, ready to save as a .musicxml file.
        std::vector<uint8_t> Bytes{};
        bool Succeeded{ false };

        MusicXmlLeftOut LeftOut{};
    };

    // The tracks with these ids, or every track when there are none, in the order they're drawn.
    // Folders go out as the tracks in them. Patterns and generators go out as the notes they play,
    // with chance worked out from each clip's seed, so the score holds what playback plays.
    // Muting, soloing, live transpose, playback offsets and performance states are playback, so
    // they don't change what's exported. With no tracks, the score has one empty part, so the
    // tempo, meter, keys and chords still go out.
    MusicXmlExport ExportMusicXml(
        _In_ Sequence const& sequence,
        _In_ std::vector<std::wstring> const& trackIds,
        _In_ MusicXmlText const& text);

    // ---- what the export writes, for the tests ----

    // A pitch as a score spells it: a letter, sharps (positive) or flats (negative), and an
    // octave, where octave 4 starts at middle C. C♭4 is note 59, a semitone below C4.
    struct MusicXmlPitch
    {
        wchar_t Step{ L'C' };
        int8_t Alter{ 0 };
        int32_t Octave{ 4 };

        bool operator==(MusicXmlPitch const&) const = default;
    };

    // A note's spelling in a key: the key signature's letters first, so C♭ in G♭ major, then the
    // name the Key and chords row gives it. Without a key, the row's spelling with no key.
    MusicXmlPitch SpellMusicXmlPitch(_In_ uint8_t number, _In_opt_ KeyChange const* key);

    enum class MusicXmlDegreeType : uint8_t
    {
        Add = 0,
        Alter = 1,
        Subtract = 2,
    };

    // A chord degree that changes a MusicXML chord kind. An added degree's alteration counts from
    // the degree in a dominant chord (a major 3rd, a perfect 5th, a minor 7th, a major 9th...).
    // An altered or subtracted one counts from the degree as the kind has it.
    struct MusicXmlDegree
    {
        uint8_t Value{ 0 };
        int8_t Alter{ 0 };
        MusicXmlDegreeType Type{ MusicXmlDegreeType::Add };

        bool operator==(MusicXmlDegree const&) const = default;
    };

    // A chord type as a MusicXML kind and the degrees that change it into this chord.
    struct MusicXmlChordKind
    {
        std::wstring_view Kind{};
        std::vector<MusicXmlDegree> Degrees{};
    };

    MusicXmlChordKind MusicXmlChordKindOf(_In_ ChordType type);
}
