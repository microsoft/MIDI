// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Chords from the Key and chords row on the Windows clipboard (design section 42), in two forms:
//
//   "MIDI 2.0 Clip File"   a MIDI Clip File (M2-116-U) of Flex Data Set Chord Name messages
//                          (M2-104-UM 7.5.8), the same format name notes use: timed
//   text                   the chord names, "Am | F | C | G": no timing
//
// Time 0 is the start of the first copied chord, and it lands where the paste goes. Key changes
// aren't copied, and a paste leaves them where they are.
//
// Also the edits a selection of several chords needs: deleting them, moving them, and pasting
// over the chords already there.
//
// !!! EVERYTHING READ FROM THE CLIPBOARD IS UNTRUSTED. !!! Sizes and counts are capped, and data
// that ends early keeps what was read. No XAML: the tests compile this unchanged.

#include <sal.h>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "NoteSpelling.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // Anything bigger isn't read at all.
    inline constexpr size_t MaximumChordClipboardBytes = 16 * 1024 * 1024;
    inline constexpr size_t MaximumChordTextLength = 1024 * 1024;

    // Chords past this many are left out of a paste and counted.
    inline constexpr size_t MaximumPastedChords = 10000;

    struct ChordCopyContext
    {
        // The group the Set Chord Name messages are sent to. They're sent to the whole group.
        uint8_t Group{ 0 };

        // Tempo and time signature where the copy starts, for the reader's information.
        double BeatsPerMinute{ 120.0 };
        MeterChange Meter{};

        // How the text spells the names. The clip file always spells them in the key.
        NoteSpelling Spelling{ NoteSpelling::FollowKey };
    };

    struct CopiedChords
    {
        std::vector<uint8_t> ClipFile{};
        std::wstring Text{};

        // The chords from time 0, and where the last one ends.
        std::vector<ChordEvent> Chords{};
        int64_t Length{ 0 };
    };

    // The chords at those indices (any order; repeats and indices past the end are ignored),
    // each spelled in the key at its place on the row.
    CopiedChords CopyChords(_In_ HarmonyTrack const& harmony, _In_ std::vector<size_t> const& indices, _In_ ChordCopyContext const& context);

    enum class PastedChordsStatus : uint8_t
    {
        Read,

        // The data is that format but holds no chords.
        NoChords,

        // Not that format at all.
        NotThisFormat,

        // Over the size limit.
        TooLarge,
    };

    struct PastedChords
    {
        PastedChordsStatus Status{ PastedChordsStatus::NotThisFormat };

        // From time 0, sorted, without overlaps.
        std::vector<ChordEvent> Chords{};

        // Where the copy ends: its End of Clip, or the end of its last chord.
        int64_t Length{ 0 };

        // The data ended early. What was read is kept.
        bool Truncated{ false };

        // Chords that couldn't be read, or were over MaximumPastedChords, left out.
        size_t SkippedChords{ 0 };

        // Chords read as the nearest chord this app has: alterations it has no type for, or a
        // bass chord, were dropped.
        size_t ApproximatedChords{ 0 };

        bool HasChords() const noexcept { return Status == PastedChordsStatus::Read && !Chords.empty(); }
    };

    // Set Chord Name messages, at any ticks per quarter note, on any group or channel. A chord
    // lasts until the next Set Chord Name (a Clear Chord leaves a gap) or End of Clip. Everything
    // else in the file is ignored.
    PastedChords ReadChordsClipFile(_In_ std::span<uint8_t const> bytes);

    // Chord names as ParseChordName reads them, between spaces, tabs, commas or new lines. With
    // a "|" in the text, each part between bars is a bar, and its chords share it equally. With
    // none, each chord is a bar. "N.C." is a bar (or its share) with no chord, and "%" repeats the
    // chord before it. Text where fewer than half the words are chords isn't a chord chart:
    // NotThisFormat.
    PastedChords ReadChordsText(_In_ std::wstring_view text, _In_ int64_t barTicks);

    // ---- edits for several chords ----

    // The chords any part of which is in [from, to), in order. When from and to are the same, the
    // chord under that tick.
    std::vector<size_t> ChordsTouching(_In_ HarmonyTrack const& harmony, _In_ int64_t from, _In_ int64_t to);

    void DeleteChords(_Inout_ HarmonyTrack& harmony, _In_ std::vector<size_t> const& indices);

    // Puts pasted chords (from time 0) at a tick. Every chord already in [tick, tick + length) is
    // cut short, split or taken out first, even where the paste has a gap. Keys don't change.
    // Returns the pasted chords' indices after.
    std::vector<size_t> PasteChords(
        _Inout_ HarmonyTrack& harmony,
        _In_ std::vector<ChordEvent> const& chords,
        _In_ int64_t length,
        _In_ int64_t tick);

    // Moves the chords at those indices by a number of ticks, no further left than tick 0. Where
    // they land, the chords there give way as if each moved chord were newly placed. Returns their
    // indices after.
    std::vector<size_t> MoveChords(_Inout_ HarmonyTrack& harmony, _In_ std::vector<size_t> const& indices, _In_ int64_t ticks);
}
