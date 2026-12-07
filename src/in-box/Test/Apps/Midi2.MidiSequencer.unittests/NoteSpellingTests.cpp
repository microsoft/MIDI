// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteSpellingTests.h"

#include "Harmony.h"
#include "NoteSpelling.h"

#include <string>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    std::wstring const SharpSign{ L"\u266F" };
    std::wstring const FlatSign{ L"\u266D" };

    // Puts the app-wide choice back, so the other tests spell the way they expect.
    struct SpellingForTest
    {
        explicit SpellingForTest(NoteSpelling spelling) noexcept { SetNoteSpelling(spelling); }
        ~SpellingForTest() { SetNoteSpelling(NoteSpelling::FollowKey); }
        SpellingForTest(SpellingForTest const&) = delete;
        SpellingForTest& operator=(SpellingForTest const&) = delete;
    };

    // The same for the Custom choice's black keys.
    struct BlackKeysForTest
    {
        explicit BlackKeysForTest(uint8_t flats) noexcept { SetCustomBlackKeys(flats); }
        ~BlackKeysForTest() { SetCustomBlackKeys(CommonBlackKeys); }
        BlackKeysForTest(BlackKeysForTest const&) = delete;
        BlackKeysForTest& operator=(BlackKeysForTest const&) = delete;
    };

    ChordEvent Chord(uint8_t root, ChordType type, std::optional<uint8_t> bass = std::nullopt)
    {
        ChordEvent chord{};
        chord.Root = root;
        chord.Type = type;
        chord.Bass = bass;
        return chord;
    }
}

void NoteSpellingTests::FollowTheKeySpellsAsBefore()
{
    KeyChange const fMajor{ 0, 5, ScaleKind::Major };
    KeyChange const eMajor{ 0, 4, ScaleKind::Major };

    VERIFY_ARE_EQUAL(L"B" + FlatSign, SpellPitchClass(10, &fMajor, NoteSpelling::FollowKey));
    VERIFY_ARE_EQUAL(L"G" + SharpSign, SpellPitchClass(8, &eMajor, NoteSpelling::FollowKey));

    // With no key: E♭, A♭ and B♭ are flats, F♯ and C♯ sharps.
    VERIFY_ARE_EQUAL(L"E" + FlatSign, SpellPitchClass(3, nullptr, NoteSpelling::FollowKey));
    VERIFY_ARE_EQUAL(L"F" + SharpSign, SpellPitchClass(6, nullptr, NoteSpelling::FollowKey));

    VERIFY_ARE_EQUAL(L"B" + FlatSign, SpellKeyRoot(10, ScaleKind::Major, NoteSpelling::FollowKey));
    VERIFY_ARE_EQUAL(L"D" + FlatSign, SpellKeyRoot(1, ScaleKind::Major, NoteSpelling::FollowKey));

    // Labels like "C#3 (61)" kept their sharps.
    VERIFY_ARE_EQUAL(std::wstring{ L"C#" }, PlainNoteName(1, NoteSpelling::FollowKey));
}

void NoteSpellingTests::SharpsAndFlatsWinOverTheKey()
{
    KeyChange const fMajor{ 0, 5, ScaleKind::Major };
    KeyChange const eMajor{ 0, 4, ScaleKind::Major };

    VERIFY_ARE_EQUAL(L"A" + SharpSign, SpellPitchClass(10, &fMajor, NoteSpelling::Sharps));
    VERIFY_ARE_EQUAL(L"A" + FlatSign, SpellPitchClass(8, &eMajor, NoteSpelling::Flats));
    VERIFY_ARE_EQUAL(L"D" + SharpSign, SpellPitchClass(3, nullptr, NoteSpelling::Sharps));
    VERIFY_ARE_EQUAL(L"G" + FlatSign, SpellPitchClass(6, nullptr, NoteSpelling::Flats));

    // A natural is a natural whatever the choice.
    VERIFY_ARE_EQUAL(std::wstring{ L"E" }, SpellPitchClass(4, nullptr, NoteSpelling::Flats));

    VERIFY_ARE_EQUAL(L"A" + SharpSign, SpellKeyRoot(10, ScaleKind::Major, NoteSpelling::Sharps));
    VERIFY_ARE_EQUAL(L"G" + FlatSign, SpellKeyRoot(6, ScaleKind::Major, NoteSpelling::Flats));

    VERIFY_ARE_EQUAL(std::wstring{ L"Db" }, PlainNoteName(1, NoteSpelling::Flats));
    VERIFY_ARE_EQUAL(std::wstring{ L"A#" }, PlainNoteName(10, NoteSpelling::Sharps));
}

void NoteSpellingTests::TheChoiceReachesChordNamesButNotTheFile()
{
    KeyChange const fMajor{ 0, 5, ScaleKind::Major };
    auto const chord = Chord(10, ChordType::Major7, uint8_t{ 3 });

    VERIFY_ARE_EQUAL(L"B" + FlatSign + L"maj7/E" + FlatSign, ChordName(chord, &fMajor));

    {
        SpellingForTest const sharps{ NoteSpelling::Sharps };
        VERIFY_IS_TRUE(NoteSpelling::Sharps == CurrentNoteSpelling());
        VERIFY_ARE_EQUAL(L"A" + SharpSign + L"maj7/D" + SharpSign, ChordName(chord, &fMajor));
        VERIFY_ARE_EQUAL(L"A" + SharpSign, SpellPitchClass(10, &fMajor));

        // The file keeps the key's spelling, so it reads the same on any PC.
        HarmonyTrack harmony{};
        harmony.Keys.push_back(fMajor);
        harmony.Chords.push_back(chord);
        auto const text = HarmonyToJsonText(harmony);
        VERIFY_IS_TRUE(text.find(L"B" + FlatSign + L"maj7/E" + FlatSign) != std::wstring::npos);
        VERIFY_IS_TRUE(text.find(L"A" + SharpSign) == std::wstring::npos);
    }

    VERIFY_IS_TRUE(NoteSpelling::FollowKey == CurrentNoteSpelling());
}

void NoteSpellingTests::UnknownSavedChoiceFollowsTheKey()
{
    VERIFY_IS_TRUE(NoteSpelling::Flats == NoteSpellingFromNumber(2));
    VERIFY_IS_TRUE(NoteSpelling::Custom == NoteSpellingFromNumber(3));
    VERIFY_IS_TRUE(NoteSpelling::FollowKey == NoteSpellingFromNumber(4));
    VERIFY_IS_TRUE(NoteSpelling::FollowKey == NoteSpellingFromNumber(0xFFFFFFFF));
}

void NoteSpellingTests::CustomSpellsEachBlackKeyAsChosen()
{
    KeyChange const eMajor{ 0, 4, ScaleKind::Major };

    // The Common preset: C♯, E♭, F♯, A♭ and B♭, whatever the key.
    VERIFY_ARE_EQUAL(L"C" + SharpSign, SpellPitchClass(1, nullptr, NoteSpelling::Custom));
    VERIFY_ARE_EQUAL(L"E" + FlatSign, SpellPitchClass(3, nullptr, NoteSpelling::Custom));
    VERIFY_ARE_EQUAL(L"F" + SharpSign, SpellPitchClass(6, nullptr, NoteSpelling::Custom));
    VERIFY_ARE_EQUAL(L"A" + FlatSign, SpellPitchClass(8, &eMajor, NoteSpelling::Custom));
    VERIFY_ARE_EQUAL(L"B" + FlatSign, SpellPitchClass(10, nullptr, NoteSpelling::Custom));
    VERIFY_ARE_EQUAL(std::wstring{ L"G" }, SpellPitchClass(7, nullptr, NoteSpelling::Custom));

    {
        // D♭ only. Bits above the five black keys are dropped.
        BlackKeysForTest const chosen{ static_cast<uint8_t>(0xE1) };
        VERIFY_ARE_EQUAL(static_cast<uint8_t>(0x01), CurrentCustomBlackKeys());
        VERIFY_ARE_EQUAL(L"D" + FlatSign, SpellPitchClass(1, nullptr, NoteSpelling::Custom));
        VERIFY_ARE_EQUAL(L"G" + SharpSign, SpellPitchClass(8, nullptr, NoteSpelling::Custom));
        VERIFY_ARE_EQUAL(L"A" + SharpSign, SpellPitchClass(10, nullptr, NoteSpelling::Custom));
        VERIFY_ARE_EQUAL(std::wstring{ L"Db" }, PlainNoteName(1, NoteSpelling::Custom));
        VERIFY_ARE_EQUAL(std::wstring{ L"D#" }, PlainNoteName(3, NoteSpelling::Custom));
        VERIFY_ARE_EQUAL(std::wstring{ L"E" }, PlainNoteName(4, NoteSpelling::Custom));
    }

    VERIFY_ARE_EQUAL(CommonBlackKeys, CurrentCustomBlackKeys());
}

void NoteSpellingTests::CustomNamesChordsButKeysFollowTheKey()
{
    KeyChange const eMajor{ 0, 4, ScaleKind::Major };
    auto const chord = Chord(8, ChordType::Minor, uint8_t{ 3 });

    SpellingForTest const custom{ NoteSpelling::Custom };

    // In E major the key would say G♯m/D♯. Common says A♭ and E♭.
    VERIFY_ARE_EQUAL(L"A" + FlatSign + L"m/E" + FlatSign, ChordName(chord, &eMajor));

    // A key keeps its own spelling, so it matches its key signature, even where Common differs.
    VERIFY_ARE_EQUAL(L"D" + FlatSign, SpellKeyRoot(1, ScaleKind::Major));
    VERIFY_ARE_EQUAL(L"C" + SharpSign, SpellKeyRoot(1, ScaleKind::NaturalMinor));
    VERIFY_ARE_EQUAL(L"G" + FlatSign, SpellKeyRoot(6, ScaleKind::Major));

    // The file still follows the key.
    HarmonyTrack harmony{};
    harmony.Keys.push_back(eMajor);
    harmony.Chords.push_back(chord);
    auto const text = HarmonyToJsonText(harmony);
    VERIFY_IS_TRUE(text.find(L"G" + SharpSign + L"m/D" + SharpSign) != std::wstring::npos);
}
