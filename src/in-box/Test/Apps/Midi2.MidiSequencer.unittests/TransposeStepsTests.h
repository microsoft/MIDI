// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Live transpose by scale steps (design section 70): the step arithmetic, and what the engine sends.
class TransposeStepsTests : public WEX::TestClass<TransposeStepsTests>
{
public:

    BEGIN_TEST_CLASS(TransposeStepsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(KeysCountInScaleSteps);
    TEST_METHOD(NotesMoveUpAndDownTheScale);
    TEST_METHOD(ANoteOutsideTheScaleKeepsItsOffset);
    TEST_METHOD(NotesOutOfRangeFoldBackByOctaves);
    TEST_METHOD(ChordsMoveByDegree);
    TEST_METHOD(EachNoteCountsInTheKeyWhereItPlays);
    TEST_METHOD(ChordGeneratorsReadChordsMovedByDegree);
    TEST_METHOD(ARecordedPerformanceMarksTheSteps);
};
