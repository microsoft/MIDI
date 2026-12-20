// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// ChordWords.h's phrases as text, from the app's own Resources.resw. Apart from ChordWords.h so
// the unit tests can compile that without WinRT.

#include "ChordWords.h"
#include "MidiAppStrings.h"

namespace midiapp
{
    // The string under the phrase's key, with its values in {0} and {1}. Empty for an empty key.
    inline winrt::hstring ChordPhraseText(_In_ ChordPhrase const& phrase) noexcept
    {
        if (phrase.Key.empty())
        {
            return {};
        }

        switch (phrase.Values.size())
        {
        case 0:
            return resources::GetString(phrase.Key);
        case 1:
            return resources::FormatString(phrase.Key, phrase.Values[0]);
        default:
            return resources::FormatString(phrase.Key, phrase.Values[0], phrase.Values[1]);
        }
    }
}
