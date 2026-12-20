// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// How the apps talk about chords: the name of what a chord does, the few words on a suggestion's
// card, and the sentence that says why it's there. Each comes two ways, as the words a music
// theory class uses and in plain words, picked with each app's Theory terms setting.
//
// This picks which string an app shows and what goes in its placeholders. The words themselves
// are in each app's Resources.resw, under the keys this returns, so they can be translated.
// Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "ChordSuggest.h"

namespace midiapp
{
    // A string from the app's Resources.resw, and what goes in its {0} and {1}.
    struct ChordPhrase
    {
        std::wstring Key{};
        std::vector<std::wstring> Values{};

        bool operator==(ChordPhrase const&) const = default;
    };

    // Which words, and how the app names chords and notes, spelled in its key.
    struct ChordWording
    {
        bool Theory{ true };
        std::function<std::wstring(ChordSymbol const&)> ChordName{};
        std::function<std::wstring(uint8_t)> NoteName{};
    };

    // A badge's word: Tonic, Predominant and Dominant, or Home, Away and Tension.
    // ChordFunctionTonic, ChordFunctionTonicPlain, and so on.
    std::wstring_view ChordFunctionKey(_In_ ChordFunction function, _In_ bool theory) noexcept;

    // The same inside a sentence: "tonic", "weak predominant" and "dominant", or "home", "away" and
    // "tension". ChordSentenceTonic, ChordSentenceWeakPredominant, and so on.
    std::wstring_view ChordSentenceFunctionKey(_In_ ChordRole const& role, _In_ bool theory) noexcept;

    // The few words on a suggestion's card: "3 common tones" or "shares 3 notes", "ii–V into G7"
    // or "sets up G7". place is where the suggestion would go, for the chords a wording names.
    // ChordReason keys. An empty key for a suggestion with no reason.
    ChordPhrase SuggestionWords(
        _In_ ChordSuggestion const& suggestion,
        _In_ ChordPlace const& place,
        _In_ ChordWording const& wording);

    // One sentence on why: "It has 3 common tones with Am, so the change sounds smooth." ChordWhy
    // keys. An empty key for a suggestion with no reason.
    ChordPhrase SuggestionSentence(
        _In_ ChordSuggestion const& suggestion,
        _In_ ChordPlace const& place,
        _In_ ChordWording const& wording);

    // A progression's name: "Pop", "Jazz ii–V–I", "12-bar blues". ProgressionPopOneFiveSixFour
    // and so on, named for the ProgressionId.
    std::wstring_view ProgressionNameKey(_In_ ProgressionId id) noexcept;

    // A kind of progression, for the filters: ProgressionGroupPop, ProgressionGroupJazz and so on.
    std::wstring_view ProgressionGroupKey(_In_ ProgressionGroup group) noexcept;

    // Beside each function's color, its shape, so color is never the only sign: a circle for the
    // tonic, a diamond for a predominant and a triangle for a dominant. In ChordFunction order.
    inline constexpr wchar_t const* ChordFunctionShapes[]{ L"\u25CF", L"\u25C6", L"\u25B2" };

    // The mark on a chord with notes from outside the key. It's never shown as a mistake.
    inline constexpr wchar_t ChordOutsideStar[] = L"\u2605";
}
