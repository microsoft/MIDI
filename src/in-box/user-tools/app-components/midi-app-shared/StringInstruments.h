// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Fretted and bowed string instruments for the Windows MIDI tools: their tunings, which note a
// fret plays, the ways to play a chord on the neck, guitar tab written out and read back, and
// where the frets go. Plain C++ with no WinRT, so the unit tests compile it unchanged.
//
// Strings are listed top to bottom the way tab writes them: the highest string first on a
// guitar, so the low string is last. Notes are MIDI note numbers with middle C at 60, the same
// as the Windows MIDI Glass fretboard's tunings.

#include <sal.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace midiapp
{
    // The value is saved, so only add.
    enum class StringTuning : int32_t
    {
        GuitarStandard = 0,
        GuitarDropD = 1,
        GuitarHalfStepDown = 2,
        GuitarWholeStepDown = 3,
        GuitarDadgad = 4,
        GuitarOpenG = 5,
        GuitarOpenD = 6,
        GuitarOpenE = 7,
        GuitarSevenString = 8,
        Bass = 9,
        BassFiveString = 10,
        Ukulele = 11,
        UkuleleBaritone = 12,
        Mandolin = 13,
        Banjo = 14,
        Violin = 15,
        Viola = 16,
        Cello = 17,
    };

    inline constexpr int32_t StringTuningCount = static_cast<int32_t>(StringTuning::Cello) + 1;
    inline constexpr size_t MaximumStrings = 7;

    struct StringTuningInfo
    {
        StringTuning Tuning{ StringTuning::GuitarStandard };

        // the open notes, top string first
        std::array<uint8_t, MaximumStrings> Notes{};
        uint8_t Count{ 0 };

        // A short string that starts partway up the neck, like a banjo's fifth: its index and
        // the fret it starts at. -1 when there isn't one.
        int8_t ShortString{ -1 };
        uint8_t ShortStart{ 0 };

        // Violin, viola and cello have no frets; positions on them are still counted in semitones.
        bool Fretted{ true };

        // the name used in tab for each string, top first: "e B G D A E"
        std::array<std::wstring_view, MaximumStrings> TabNames{};

        // resource key for the tuning's name
        std::wstring_view NameKey{};
    };

    std::span<StringTuningInfo const> StringTunings() noexcept;
    StringTuningInfo const& TuningInfo(_In_ StringTuning tuning) noexcept;

    // The note one string plays at one fret above the capo (0 is open), or nothing when the
    // string doesn't reach there or the note is past 127.
    std::optional<uint8_t> FretNote(_In_ StringTuningInfo const& tuning, _In_ size_t string, _In_ int32_t fret, _In_ int32_t capo = 0) noexcept;

    // One way to play a chord: a fret for each string, top first, counted from the capo. -1 is
    // a string that isn't played.
    struct Voicing
    {
        std::array<int8_t, MaximumStrings> Frets{};
        uint8_t Count{ 0 };

        // the lowest fretted position, for drawing the diagram from there
        int32_t LowestFret() const noexcept;
        int32_t HighestFret() const noexcept;

        bool operator==(Voicing const&) const = default;
    };

    // The notes a voicing plays, low to high.
    std::vector<uint8_t> VoicingNotes(_In_ StringTuningInfo const& tuning, _In_ Voicing const& voicing, _In_ int32_t capo = 0);

    // Ways to play the chord with the fingers within four frets, every note of the chord played
    // (a fifth may be left out of a chord of five notes or more), the lowest note the bass (or
    // the root when there's no bass), and strings left out only at the low end. Easiest first:
    // nearer the nut, more open strings, fewer fingers. At most maximum of them.
    std::vector<Voicing> ChordVoicings(
        _In_ StringTuningInfo const& tuning,
        _In_ std::span<uint8_t const> pitchClasses,
        _In_ uint8_t bass,
        _In_ int32_t capo = 0,
        _In_ size_t maximum = 12);

    // The voicing as guitar tab, one line a string, top first: "e|--3--".
    std::wstring VoicingTab(_In_ StringTuningInfo const& tuning, _In_ Voicing const& voicing);

    // Guitar tab read back. Each line that starts with a string's name, or a bar, is a string,
    // top first; anything else is skipped. The columns where any string has a fret number are
    // played in order, each with the notes of every string that has one there. Two-digit frets
    // are read as one. Fails when the strings don't match the tuning's count.
    struct ParsedTab
    {
        // the notes of each column, low to high
        std::vector<std::vector<uint8_t>> Columns{};

        // the number of string lines found when it doesn't match the tuning, the largest size_t
        // when there were none at all, and 0 when the tab was read
        size_t WrongStringCount{ 0 };

        bool Succeeded() const noexcept { return WrongStringCount == 0; }
    };

    ParsedTab ParseTab(_In_ std::wstring_view text, _In_ StringTuningInfo const& tuning, _In_ int32_t capo = 0);

    // How far a fret is from the nut, for a string of this scale length (the nut to the bridge),
    // in the same unit: equal temperament puts fret n at length × (1 − 2^(−n/12)).
    double FretDistance(_In_ double scaleLength, _In_ int32_t fret) noexcept;
}
