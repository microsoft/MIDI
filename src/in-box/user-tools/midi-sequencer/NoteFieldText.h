// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What the note field (comp 11, part B) shows and reads: a note's name and number, "E2 52", or a
// drum's General MIDI name and number on a drum channel, "Side stick 37". It reads back a number,
// a note name ("C#3", "Db3", "c#3"), what it shows itself, and on a drum field a drum's name or
// the start of one. Also the note-on the Listen button waits for, and where the picker's keys
// are. No XAML here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "NoteSpelling.h"

namespace midisequencer
{
    // A General MIDI drum's name, from the app's strings. The tests give their own.
    struct DrumName
    {
        uint8_t Number{ 0 };
        std::wstring Name{};
    };

    // The groups the drum list shows its drums in.
    enum class DrumGroup : uint8_t
    {
        KicksAndSnares = 0,
        HiHats = 1,
        Toms = 2,
        Cymbals = 3,
        Percussion = 4,
    };

    inline constexpr uint8_t DrumGroupCount = 5;

    DrumGroup GeneralMidiDrumGroup(_In_ uint8_t number) noexcept;

    // "E2", or a drum's name when the field is for drums and the note has one. Middle C, 60, is C3.
    std::wstring NoteFieldName(_In_ uint8_t number, _In_ bool drums, _In_ std::vector<DrumName> const& drumNames, _In_ NoteSpelling spelling);

    // The name, then the number: "E2 52", "Side stick 37".
    std::wstring NoteFieldText(_In_ uint8_t number, _In_ bool drums, _In_ std::vector<DrumName> const& drumNames, _In_ NoteSpelling spelling);

    // What was typed, as a note, or nothing when it isn't one.
    std::optional<uint8_t> ParseNoteField(_In_ std::wstring_view text, _In_ bool drums, _In_ std::vector<DrumName> const& drumNames);

    // The drums whose name starts with the text, then those with a word that does, or the drum
    // whose number it is. Every drum, in number order, when nothing's typed.
    std::vector<uint8_t> FindDrums(_In_ std::wstring_view text, _In_ std::vector<DrumName> const& drumNames);

    // Up or down, kept to 0 to 127.
    uint8_t MoveNote(_In_ uint8_t number, _In_ int32_t semitones) noexcept;

    // A key played on a source: a MIDI 1.0 note-on with a velocity above 0, or a MIDI 2.0 note-on.
    struct HeardNote
    {
        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };
        uint8_t Number{ 0 };
    };

    std::optional<HeardNote> NoteOnIn(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    // A key let go on a source: a note-off in either protocol, or a MIDI 1.0 note-on with no
    // velocity.
    std::optional<HeardNote> NoteOffIn(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    // The picker's two octaves start at the C at or below the note.
    uint8_t PickerFirstNote(_In_ uint8_t note) noexcept;
    uint8_t PickerLastNote(_In_ uint8_t first) noexcept;

    // Where a key is on a keyboard of the notes first to last, drawn width by height, and which
    // key is under a point (-1 for none). Black keys sit on the line between two white keys.
    struct KeyBox
    {
        float X{ 0 };
        float Y{ 0 };
        float Width{ 0 };
        float Height{ 0 };
        bool Black{ false };
    };

    bool IsBlackPianoKey(_In_ int32_t note) noexcept;
    KeyBox PianoKeyBox(_In_ uint8_t first, _In_ uint8_t last, _In_ float width, _In_ float height, _In_ uint8_t note) noexcept;
    int32_t PianoKeyAt(_In_ uint8_t first, _In_ uint8_t last, _In_ float width, _In_ float height, _In_ float x, _In_ float y) noexcept;
}
