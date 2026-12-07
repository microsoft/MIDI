// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Sharps or flats (#1352): note, chord and key names follow the song's key, or always use the
// sharps or the flats chosen in Settings, and the file keeps following the key.
class NoteSpellingTests : public WEX::TestClass<NoteSpellingTests>
{
public:

    BEGIN_TEST_CLASS(NoteSpellingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(FollowTheKeySpellsAsBefore);
    TEST_METHOD(SharpsAndFlatsWinOverTheKey);
    TEST_METHOD(TheChoiceReachesChordNamesButNotTheFile);
    TEST_METHOD(UnknownSavedChoiceFollowsTheKey);
    TEST_METHOD(CustomSpellsEachBlackKeyAsChosen);
    TEST_METHOD(CustomNamesChordsButKeysFollowTheKey);
};
