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
        std::atomic<uint8_t> g_customFlats{ CommonBlackKeys };
    }

    uint8_t CurrentCustomBlackKeys() noexcept
    {
        return g_customFlats.load(std::memory_order_relaxed);
    }

    _Use_decl_annotations_
    void SetCustomBlackKeys(uint8_t flats) noexcept
    {
        g_customFlats.store(static_cast<uint8_t>(flats & AllBlackKeysMask), std::memory_order_relaxed);
    }

    _Use_decl_annotations_
    int32_t BlackKeyIndex(uint8_t pitchClass) noexcept
    {
        switch (pitchClass % 12)
        {
        case 1: return 0;
        case 3: return 1;
        case 6: return 2;
        case 8: return 3;
        case 10: return 4;
        default: return -1;
        }
    }

    _Use_decl_annotations_
    bool CustomUsesFlat(uint8_t pitchClass, uint8_t flats) noexcept
    {
        auto const index = BlackKeyIndex(pitchClass);
        return index >= 0 && (flats & (1u << index)) != 0;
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
        return value <= static_cast<uint32_t>(NoteSpelling::Custom) ? static_cast<NoteSpelling>(value) : NoteSpelling::FollowKey;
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

        case NoteSpelling::Custom:
            return midiapp::NoteName(pitchClass % 12, CustomUsesFlat(pitchClass, CurrentCustomBlackKeys()));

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
        if (spelling == NoteSpelling::FollowKey || spelling == NoteSpelling::Custom)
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

        auto const flat = spelling == NoteSpelling::Flats || (spelling == NoteSpelling::Custom && CustomUsesFlat(pitchClass, CurrentCustomBlackKeys()));

        return (flat ? Flats : Sharps)[pitchClass % 12];
    }

    _Use_decl_annotations_
    std::wstring PlainNoteName(uint8_t pitchClass)
    {
        return PlainNoteName(pitchClass, CurrentNoteSpelling());
    }
}
