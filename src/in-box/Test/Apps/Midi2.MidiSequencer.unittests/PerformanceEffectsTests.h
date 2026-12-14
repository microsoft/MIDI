// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Performance effects (design section 74): Repeat, Half time and Fill while a button is held.
class PerformanceEffectsTests : public WEX::TestClass<PerformanceEffectsTests>
{
public:

    BEGIN_TEST_CLASS(PerformanceEffectsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ButtonsAreHeldFromSeveralPlaces);
    TEST_METHOD(ASliceIsKeptAndPlayedAgain);
    TEST_METHOD(RepeatPlaysTheLastSliceAndEveryNoteEnds);
    TEST_METHOD(HalfTimePlaysAtHalfSpeedAndEveryNoteEnds);
    TEST_METHOD(FillPlaysTheFillSteps);
    TEST_METHOD(OnlyTracksWithEffectsOnRepeat);
    TEST_METHOD(TheEffectsSwitchIsSavedOnlyWhenOff);
    TEST_METHOD(RemoteNotesHoldTheEffects);
};
