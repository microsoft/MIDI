// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Sharps or flats (#1352). Note, chord and key names follow the song's key, or always use sharps
// or always use flats, as chosen in Settings. Only the names change, never a note. Every name the
// sequencer shows is spelled here, so the choice reaches all of them. No XAML here, so the tests
// compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <string>

#include "SequenceModel.h"

namespace midisequencer
{
    enum class NoteSpelling : uint32_t
    {
        FollowKey = 0,      // spelled in the key, or E♭, A♭, B♭, F♯ and C♯ where there's no key
        Sharps = 1,
        Flats = 2,
    };

    // The choice from Settings, for the whole app. Follow the key until it's set.
    NoteSpelling CurrentNoteSpelling() noexcept;
    void SetNoteSpelling(_In_ NoteSpelling spelling) noexcept;

    // A saved number back to a choice. Anything unknown is Follow the key.
    NoteSpelling NoteSpellingFromNumber(_In_ uint32_t value) noexcept;

    // A pitch class, 0 to 11, with ♯ or ♭: "C♯", "D♭".
    std::wstring SpellPitchClass(_In_ uint8_t pitchClass, _In_opt_ KeyChange const* key, _In_ NoteSpelling spelling);
    std::wstring SpellPitchClass(_In_ uint8_t pitchClass, _In_opt_ KeyChange const* key);

    // A key's root, the way the key itself is written when following the key: "B♭" for B♭ major.
    std::wstring SpellKeyRoot(_In_ uint8_t root, _In_ ScaleKind scale, _In_ NoteSpelling spelling);
    std::wstring SpellKeyRoot(_In_ uint8_t root, _In_ ScaleKind scale);

    // A note name typed the plain way, with # or b, for labels like "C#3 (61)". These have no key,
    // so Follow the key gives sharps, as they always had.
    std::wstring PlainNoteName(_In_ uint8_t pitchClass, _In_ NoteSpelling spelling);
    std::wstring PlainNoteName(_In_ uint8_t pitchClass);
}
