// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The Chords window (src\prototypes\midi-sequencer\design\chord-editor-proposal.md): what it
// shows for the Key and chords row's selection, where a chord or key change sits in the song, the
// types and bass notes Builder offers, reading a chord typed into it, the keys near a key, and the
// notes Find key listens to. The window itself is MainWindowChords*.cpp. No XAML here, so the
// tests compile it unchanged.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Harmony.h"

namespace midisequencer
{
    std::vector<std::vector<uint8_t>> ChordPreviewSteps(_In_ std::vector<ChordEvent> const& chords, _In_ bool smooth);

    // ---- what the window shows ----

    enum class ChordsShows : uint8_t
    {
        NoRow = 0,      // the sequence has no Key and chords row, or it's hidden
        NoChord,        // nothing selected on the row: picking a chord adds one
        Chord,
        Key,            // a key change
        Several,        // more than one thing on the row: the window covers itself and edits nothing
        NoKey,          // the Key window, with no key change on the row: picking a key adds one
    };

    struct ChordsTarget
    {
        ChordsShows Shows{ ChordsShows::NoRow };

        // The chord or key change shown. SIZE_MAX otherwise.
        size_t Index{ SIZE_MAX };

        // Several: how many things are selected, chords and key changes together.
        size_t Count{ 0 };

        bool Covered() const noexcept { return Shows == ChordsShows::Several || Shows == ChordsShows::NoRow; }
        bool operator==(ChordsTarget const&) const = default;
    };

    // What the window shows for the row's selection: the selected chords (from
    // SelectedChordIndices) and the selected key change, or SIZE_MAX. It never changes the
    // selection, so two chords, or a chord and a key change, show Several.
    ChordsTarget ChordsTargetFor(
        _In_opt_ HarmonyTrack const* harmony,
        _In_ std::vector<size_t> const& selectedChords,
        _In_ size_t selectedKey) noexcept;

    // What the Key window shows: the key change selected on the row, or, with one chord or nothing
    // selected, the key change in effect at tick (the Chords window's chord, or the playhead).
    // NoKey when the row has no key changes. NoRow and Several as ChordsTargetFor.
    ChordsTarget KeyTargetFor(
        _In_opt_ HarmonyTrack const* harmony,
        _In_ std::vector<size_t> const& selectedChords,
        _In_ size_t selectedKey,
        _In_ int64_t tick) noexcept;

    // ---- where things are ----

    // Where a chord starts, counted from 1 the way people count bars and beats, and how long it
    // lasts in the meter where it starts: whole bars, then beats. Beats has a fraction when the
    // chord ends partway through a beat.
    struct ChordSpan
    {
        int64_t Bar{ 1 };
        int64_t Beat{ 1 };
        int64_t Bars{ 0 };
        double Beats{ 0.0 };
    };

    ChordSpan ChordSpanOf(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick, _In_ int64_t length) noexcept;

    // Where a key change starts, the bar the next one starts at (nothing when it lasts to the end),
    // and how many chords start under it, which is how many Transpose chords moves.
    struct KeySpan
    {
        int64_t Bar{ 1 };
        std::optional<int64_t> UntilBar{};
        size_t Chords{ 0 };
    };

    KeySpan KeySpanOf(_In_ HarmonyTrack const& harmony, _In_ std::vector<MeterChange> const& meter, _In_ size_t keyIndex) noexcept;

    // ---- Builder ----

    // A family's types (midiapp::ChordFamilies) on a root, the ones whose notes all stay in the key
    // first, each in the family's order. With no key, they're all in.
    struct FamilyTypes
    {
        std::vector<ChordType> InKey{};
        std::vector<ChordType> Outside{};
    };

    FamilyTypes TypesForFamily(_In_ size_t family, _In_ uint8_t root, _In_opt_ KeyChange const* key);

    // The family a type is in, as midiapp::ChordFamilies lists them. 0 for one in none.
    size_t FamilyOfType(_In_ ChordType type) noexcept;

    // What a note is in a chord, the way people name slash chords: "3rd: F", "7th: C".
    enum class ChordTone : uint8_t
    {
        Second = 0,
        Third,
        Fourth,
        Fifth,
        Sixth,
        Seventh,
        Ninth,
        Eleventh,
        Thirteenth,
    };

    struct ToneBass
    {
        ChordTone Tone{ ChordTone::Third };
        uint8_t PitchClass{ 0 };

        bool operator==(ToneBass const&) const = default;
    };

    // The chord's own notes other than its root, in the order they're stacked, each with what it is
    // in the chord: the basses most slash chords use. A note an octave above another is left out.
    std::vector<ToneBass> ChordToneBasses(_In_ ChordEvent const& chord);

    // ---- the type box ----

    // What a chord typed into the window reads as. A root typed in lower case ("dm7") is read as
    // the capital letter. When the text doesn't read as a chord, Nearest is the longest start of it
    // that does ("Dm7" for "Dm7x"), if any, and NearestText that start as typed.
    struct ChordReading
    {
        std::optional<ParsedChord> Read{};
        std::optional<ParsedChord> Nearest{};
        std::wstring NearestText{};
    };

    ChordReading ReadChordText(_In_ std::wstring_view text);

    // ---- the key view ----

    // The places a song usually changes key to from this one: its relative (A minor for C major),
    // its parallel (C minor), and the keys a fifth up and down. A key that sounds minor (natural or
    // harmonic minor, Dorian, Phrygian, minor pentatonic, blues) has a major relative and parallel;
    // the others a natural minor one. The fifths keep the scale. Each keeps the key's tick.
    struct NearbyKeys
    {
        KeyChange Relative{};
        KeyChange Parallel{};
        KeyChange FifthUp{};
        KeyChange FifthDown{};
    };

    NearbyKeys NearbyKeysOf(_In_ KeyChange const& key) noexcept;

    // The notes Find key listens to for the whole song: every notes clip and melodic pattern placed
    // on a track, each clip once, leaving out drums (a track on channel 10, or notes on channel 10 of
    // a track that keeps each note's channel).
    std::vector<Note> NotesForFindKey(_In_ Sequence const& sequence);
}
