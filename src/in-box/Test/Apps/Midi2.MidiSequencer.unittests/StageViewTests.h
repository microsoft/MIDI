// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The stage view's pads (StageView.h): their size for the space, which scene is playing,
// starting and next, and where the arrow keys go.
class StageViewTests : public WEX::TestClass<StageViewTests>
{
public:

    BEGIN_TEST_CLASS(StageViewTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(PadsFillTheSpaceAndStayNearFourByThree);
    TEST_METHOD(TooManyPadsScrollAtTheSmallestSize);
    TEST_METHOD(ASceneWaitingToStartLeavesTheOneBeforeItPlaying);
    TEST_METHOD(ArrowKeysStopAtTheEdgesAndReachAShortLastRow);
    TEST_METHOD(ArrowKeysGoPastPadsThatAreOff);
    TEST_METHOD(OnlyScenesWithSomethingToLaunchHavePadsOn);
};
