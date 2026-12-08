// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Keep played notes in the key or the chord (design section 78).
class KeepPlayedNotesTests : public WEX::TestClass<KeepPlayedNotesTests>
{
public:

    BEGIN_TEST_CLASS(KeepPlayedNotesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ANoteGoesToTheNearestNoteAndTiesGoUp);
    TEST_METHOD(ANoteAtTheEdgeStaysInRange);
    TEST_METHOD(TheChordCountsItsSlashBass);
    TEST_METHOD(TheNoteOffFollowsTheNoteOnWhenTheKeyChanges);
    TEST_METHOD(TwoKeysOnOneNoteEndItOnce);
    TEST_METHOD(TurningItOffStillEndsHeldNotes);
    TEST_METHOD(KeepNotesIsSavedInTheFile);
    TEST_METHOD(TheEngineSaysWhichKeyAndChordANoteLandsIn);
};
