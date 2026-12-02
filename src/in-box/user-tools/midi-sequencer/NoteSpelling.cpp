// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteSpelling.h"

#include <array>
#include <atomic>

namespace midisequencer
{
    namespace
    {
        std::atomic<NoteSpelling> g_spelling{ NoteSpelling::FollowKey };
    }

    NoteSpelling CurrentNoteSpelling() noexcept
    {
        return g_spelling.load(std::memory_order_relaxed);
    }

    _Use_decl_annotations_
    void SetNoteSpelling(NoteSpelling spelling) noexcept
    {
        g_spelling.store(NoteSpellingFromNumber(static_cast<uint32_t>(spelling)), std::memory_order_relaxed);
    }

    _Use_decl_annotations_
    NoteSpelling NoteSpellingFromNumber(uint32_t value) noexcept
    {
        return value <= static_cast<uint32_t>(NoteSpelling::Flats) ? static_cast<NoteSpelling>(value) : NoteSpelling::FollowKey;
    }

    _Use_decl_annotations_
    std::wstring SpellPitchClass(uint8_t pitchClass, KeyChange const* key, NoteSpelling spelling)
    {
        switch (spelling)
        {
        case NoteSpelling::Sharps:
            return midiapp::NoteName(pitchClass % 12, false);

        case NoteSpelling::Flats:
            return midiapp::NoteName(pitchClass % 12, true);

        default:
            break;
        }

        if (key == nullptr)
        {
            return midiapp::NoteNameInKey(pitchClass % 12, nullptr);
        }

        midiapp::MusicKey const musicKey{ key->Root, key->Scale };
        return midiapp::NoteNameInKey(pitchClass % 12, &musicKey);
    }

    _Use_decl_annotations_
    std::wstring SpellPitchClass(uint8_t pitchClass, KeyChange const* key)
    {
        return SpellPitchClass(pitchClass, key, CurrentNoteSpelling());
    }

    _Use_decl_annotations_
    std::wstring SpellKeyRoot(uint8_t root, ScaleKind scale, NoteSpelling spelling)
    {
        if (spelling == NoteSpelling::FollowKey)
        {
            return midiapp::NoteName(root % 12, midiapp::KeyUsesFlats(root % 12, scale));
        }

        return SpellPitchClass(root, nullptr, spelling);
    }

    _Use_decl_annotations_
    std::wstring SpellKeyRoot(uint8_t root, ScaleKind scale)
    {
        return SpellKeyRoot(root, scale, CurrentNoteSpelling());
    }

    _Use_decl_annotations_
    std::wstring PlainNoteName(uint8_t pitchClass, NoteSpelling spelling)
    {
        static constexpr std::array<wchar_t const*, 12> Sharps{ L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
        static constexpr std::array<wchar_t const*, 12> Flats{ L"C", L"Db", L"D", L"Eb", L"E", L"F", L"Gb", L"G", L"Ab", L"A", L"Bb", L"B" };

        return (spelling == NoteSpelling::Flats ? Flats : Sharps)[pitchClass % 12];
    }

    _Use_decl_annotations_
    std::wstring PlainNoteName(uint8_t pitchClass)
    {
        return PlainNoteName(pitchClass, CurrentNoteSpelling());
    }
}
