// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Dynamics, variation and editing for patterns (design section 40): ghost and accent steps, the
// accent row, Fill and Not fill conditions, and the lane tools (shift, reverse, random fill, clear,
// copy and paste). Each plays the same way every time, and the settings survive a save.
class PatternDynamicsTests : public WEX::TestClass<PatternDynamicsTests>
{
public:

    BEGIN_TEST_CLASS(PatternDynamicsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(GhostAndAccentStepsPlaySofterAndLouder);
    TEST_METHOD(AccentRowLiftsEveryLaneOnItsSteps);
    TEST_METHOD(FillsPlayOnTheLastPassOfEachCycle);
    TEST_METHOD(LaneToolsShiftReverseFillAndClear);
    TEST_METHOD(CopyAndPasteLanes);
    TEST_METHOD(SettingsRoundTrip);
};
