// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Chords from the keyboard (design section 69): naming the chord the keys held make, Stays and
// While held, the chord and key everything reads, and what the engine plays when one comes in.
class LiveChordsTests : public WEX::TestClass<LiveChordsTests>
{
public:

    BEGIN_TEST_CLASS(LiveChordsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheKeysHeldAreNamedAsAChord);
    TEST_METHOD(OneKeyTakesTheRowsChordType);
    TEST_METHOD(StaysAndWhileHeld);
    TEST_METHOD(TheTransposeKeyboardMakesChordsInChords);
    TEST_METHOD(TheKeyboardsChordReplacesTheRowUntilTheNextOne);
    TEST_METHOD(TheKeyFollowsTheChordOnlyWhenTheRowHasNone);
    TEST_METHOD(AChordSetWhileStoppedPlaysFromTheStart);
    TEST_METHOD(AChordTakesEffectAtTheNextBarAndEndsTheOldNotes);
    TEST_METHOD(StopGoesBackToTheRow);
};
