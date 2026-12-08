// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Performance states (design section 80).
class PerformanceStatesTests : public WEX::TestClass<PerformanceStatesTests>
{
public:

    BEGIN_TEST_CLASS(PerformanceStatesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(AStatePutsTheMixBack);
    TEST_METHOD(StatesAreSavedReadBackAndCapped);
    TEST_METHOD(AThenRecallsItsScenesStateOnTheBar);
    TEST_METHOD(ALaunchByHandRecallsWhereTheSceneTakesOver);
    TEST_METHOD(RemoteNotesRecallStates);
};
