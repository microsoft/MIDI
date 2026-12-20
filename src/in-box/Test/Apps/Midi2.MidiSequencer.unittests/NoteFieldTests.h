// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The note field every generator panel uses (comp 11, part B): what it shows, what it reads back,
// the drum list's search, the note-on Listen waits for, and where the picker's keys are.
class NoteFieldTests : public WEX::TestClass<NoteFieldTests>
{
public:

    BEGIN_TEST_CLASS(NoteFieldTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(NumbersAndNoteNamesAreRead);
    TEST_METHOD(DrumNamesAreReadOnlyOnDrumFields);
    TEST_METHOD(TheTextFollowsTheNoteNamesSetting);
    TEST_METHOD(FindingADrumListsWholeNamesFirst);
    TEST_METHOD(ListenHearsNoteOnsInBothProtocols);
    TEST_METHOD(ListenHearsNoteOffsInBothProtocols);
    TEST_METHOD(PickerKeysAreFoundWhereTheyAreDrawn);
};

// The source card and the Transpose card's notes (comp 11, parts A and C).
class GeneratorPartsTests : public WEX::TestClass<GeneratorPartsTests>
{
public:

    BEGIN_TEST_CLASS(GeneratorPartsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(BlockChordsDimsKeysYouHold);
    TEST_METHOD(TheNextChordsAreShownThenCounted);
    TEST_METHOD(TheLitNotesAreTheFirstChordFromTheTick);
};
