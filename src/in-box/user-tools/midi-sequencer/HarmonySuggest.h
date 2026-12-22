// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Help picking chords on the Key and chords row (proposal revision 2, section 2): what could come
// next, a few more colorful choices, and ready-made progressions. The rules themselves are shared
// with the Windows MIDI Multitool in midi-app-shared\ChordSuggest.h; this file puts them in the
// row's terms and lays progressions out in time. No XAML here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"
#include "ChordSuggest.h"

namespace midisequencer
{
    // ---- suggestions ----

    struct ChordSuggestion
    {
        uint8_t Root{ 0 };
        ChordType Type{ ChordType::Major };

        // Has notes from outside the key. The picker marks these with a star.
        bool Borrowed{ false };

        bool operator==(ChordSuggestion const&) const = default;
    };

    // What's likely to come after a chord in a key, most likely first: midiapp::ExpectedChords.
    // phraseBar is the new chord's bar, counted from 0; pass a negative number to leave phrases out.
    std::vector<ChordSuggestion> SuggestNextChords(
        _In_opt_ ChordEvent const* previous,
        _In_ KeyChange const& key,
        _In_ int64_t phraseBar);

    // A few choices with more color: midiapp::ColorfulChords.
    std::vector<ChordSuggestion> MoreChordSuggestions(
        _In_opt_ ChordEvent const* previous,
        _In_ KeyChange const& key,
        _In_ int64_t phraseBar);

    // ---- progressions ----

    using ProgressionId = midiapp::ProgressionId;
    inline constexpr size_t ProgressionCount = midiapp::ProgressionCount;

    inline constexpr size_t MaximumSavedProgressions = 32;
    inline constexpr size_t MaximumProgressionSteps = 32;
    inline constexpr size_t MaximumProgressionName = 48;

    struct SavedProgression
    {
        std::wstring Name;
        // Root and slash bass are offsets from the tonic, not pitches in the original key.
        std::vector<midiapp::ChordSymbol> Degrees;
        bool operator==(SavedProgression const&) const = default;
    };

    midiapp::ChordSymbol ProgressionDegree(_In_ ChordEvent const& chord, _In_ KeyChange const& key) noexcept;
    std::vector<midiapp::ChordSuggestion> ProgressionChords(_In_ SavedProgression const& saved, _In_ KeyChange const& key);
    bool ValidProgressionName(_In_ std::wstring_view name) noexcept;
    bool HasProgressionName(_In_ std::span<SavedProgression const> saved, _In_ std::wstring const& name) noexcept;
    std::wstring SavedProgressionsText(_In_ std::span<SavedProgression const> saved);
    std::optional<std::vector<SavedProgression>> ReadSavedProgressions(_In_ std::wstring const& text);

    // How many chords go in each bar when a progression fills the row.
    enum class ProgressionRate : uint8_t
    {
        TwoPerBar = 0,
        OnePerBar,
        OnePerTwoBars,
    };

    // The chords of a progression in a key, in order. Each is one step of the rate long.
    std::vector<ChordSuggestion> ProgressionChords(_In_ ProgressionId id, _In_ KeyChange const& key);

    // A progression's chords on the row from a tick, each one step of the rate long: the chords
    // to place, with their ticks and lengths. The first starts at fromTick even when that isn't
    // on a bar line, and is shortened so the rest land on bar lines (or half bars).
    std::vector<ChordEvent> LayOutProgression(
        _In_ std::span<midiapp::ChordSuggestion const> steps,
        _In_ std::vector<MeterChange> const& meter,
        _In_ int64_t fromTick,
        _In_ ProgressionRate rate);

    std::vector<ChordEvent> LayOutProgression(
        _In_ ProgressionId id,
        _In_ KeyChange const& key,
        _In_ std::vector<MeterChange> const& meter,
        _In_ int64_t fromTick,
        _In_ ProgressionRate rate);

    // Suggest on the row header: from fromTick to the next chord on the row (or to the end of
    // the four-bar phrase, when there's none after), one chord per bar, each the first suggestion
    // after the one before. Nothing when there's no room or no key.
    std::vector<ChordEvent> SuggestChordsToFill(
        _In_ HarmonyTrack const& harmony,
        _In_ std::vector<MeterChange> const& meter,
        _In_ int64_t fromTick);
}
