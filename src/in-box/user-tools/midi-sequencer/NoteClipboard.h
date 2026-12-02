// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Notes on the Windows clipboard (design section 41), in three forms any app can use:
//
//   "MIDI 2.0 Clip File"   the bytes of a MIDI Clip File (M2-116-U): MIDI 2.0 notes, timed
//   "Standard MIDI File"   the bytes of a format 0 Standard MIDI File (RP-001): MIDI 1.0 notes, timed
//   text                   one Universal MIDI Packet a line, its words in hex: no timing
//
// Both byte formats are registered clipboard format names. Time 0 is where the copy starts, and
// it lands where the paste goes. Chance and Strum offset belong to this app and aren't in any of
// the three: the window keeps the notes it last copied, and uses them when the same clip file
// comes back.
//
// !!! EVERYTHING READ FROM THE CLIPBOARD IS UNTRUSTED. !!! Sizes and counts are capped, and data
// that ends early keeps what was read. No XAML: the tests compile this unchanged.

#include <sal.h>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    namespace NoteClipboardFormat
    {
        // Registered clipboard format names (RegisterClipboardFormatW, or a DataPackage format id).
        inline constexpr wchar_t ClipFile[] = L"MIDI 2.0 Clip File";
        inline constexpr wchar_t StandardMidiFile[] = L"Standard MIDI File";
    }

    // Anything bigger isn't read at all.
    inline constexpr size_t MaximumNoteClipboardBytes = 16 * 1024 * 1024;

    // Notes past this many are left out of a paste and counted.
    inline constexpr size_t MaximumPastedNotes = 500000;

    // Where the copied notes came from, for the parts of the formats that aren't notes.
    struct NoteCopyContext
    {
        // The track's destination: its group, and its channel when it sets one (-1 keeps each
        // note's own). The notes are written on the channel they play on.
        uint8_t Group{ 0 };
        int8_t Channel{ -1 };

        // Tempo and time signature where the copy starts, for the reader's information.
        double BeatsPerMinute{ 120.0 };
        MeterChange Meter{};

        // Time 0, in the notes' own ticks. Below 0, the start of the earliest note.
        int64_t StartTick{ -1 };

        // The clip's name, written as the MIDI Clip Name in the clip file. Can be empty.
        std::wstring Name{};
    };

    struct CopiedNotes
    {
        std::vector<uint8_t> ClipFile{};
        std::vector<uint8_t> StandardMidiFile{};
        std::wstring Text{};

        // The notes as written, from time 0. What the window keeps to restore Chance and Strum
        // offset when the same copy comes back.
        std::vector<Note> Notes{};
    };

    // All three forms at once. Notes before StartTick are left out.
    CopiedNotes CopyNotes(_In_ std::vector<Note> const& notes, _In_ NoteCopyContext const& context);

    std::vector<uint8_t> WriteNotesClipFile(_In_ std::vector<Note> const& notes, _In_ NoteCopyContext const& context);
    std::vector<uint8_t> WriteNotesStandardMidiFile(_In_ std::vector<Note> const& notes, _In_ NoteCopyContext const& context);
    std::wstring WriteNotesText(_In_ std::vector<Note> const& notes, _In_ NoteCopyContext const& context);

    enum class PastedNotesStatus : uint8_t
    {
        Read,

        // The data is that format but holds no notes.
        NoNotes,

        // Not that format at all.
        NotThisFormat,

        // Over MaximumNoteClipboardBytes.
        TooLarge,
    };

    struct PastedNotes
    {
        PastedNotesStatus Status{ PastedNotesStatus::NotThisFormat };

        // From time 0, in this app's ticks, sorted the way a clip keeps them. Group is dropped:
        // the track the notes land on decides it.
        std::vector<Note> Notes{};

        // Where the copy ends: its End of Clip, or the end of its last note.
        int64_t Length{ 0 };

        // The data ended early. What was read is kept.
        bool Truncated{ false };

        // Notes over MaximumPastedNotes or past the end of a sequence, left out.
        size_t SkippedNotes{ 0 };

        bool HasNotes() const noexcept { return Status == PastedNotesStatus::Read && !Notes.empty(); }
    };

    // MIDI 2.0 and MIDI 1.0 notes, at any ticks per quarter note. Everything else is ignored.
    PastedNotes ReadNotesClipFile(_In_ std::span<uint8_t const> bytes);

    // Format 0, 1 or 2. MIDI 1.0 velocity is scaled up to 16 bits.
    PastedNotes ReadNotesStandardMidiFile(_In_ std::span<uint8_t const> bytes);

    // Text has no times, so each note on is a step after the one before and lasts a step. A note
    // off gives the note it ends its release velocity. Text with no note on in it is NoNotes,
    // even when it holds other messages.
    PastedNotes ReadNotesText(_In_ std::wstring_view text, _In_ int64_t stepTicks);

    // The pasted notes moved to start at a tick, in a clip's order. Notes that would land past
    // the end of a sequence are dropped.
    std::vector<Note> PlacePastedNotes(_In_ std::vector<Note> const& notes, _In_ int64_t tick);
}
