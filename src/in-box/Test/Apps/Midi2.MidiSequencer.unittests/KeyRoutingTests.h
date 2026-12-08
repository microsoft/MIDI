// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Which keys the window's shortcuts leave to the part of the window that has the focus
// (KeyRouting.h).
class KeyRoutingTests : public WEX::TestClass<KeyRoutingTests>
{
public:

    BEGIN_TEST_CLASS(KeyRoutingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheWindowKeepsItsKeysWhenNothingThatWantsThemHasTheFocus);
    TEST_METHOD(ThePatternEditorTakesDeleteAndTakesSpaceOnlyForAStepPickedByKeys);
    TEST_METHOD(TheClipEditorAndTheLauncherTakeDeleteButNotSpace);
    TEST_METHOD(ListsSlidersAndTheTimelineBarKeepHomeEndAndThePageKeys);
    TEST_METHOD(BoxesTakeEveryKeyAndDrawingsLeaveTheCtrlKeys);
    TEST_METHOD(AStagePadTakesSpaceSoItLaunchesInsteadOfPlaying);
    TEST_METHOD(ATracksMuteOrSoloLeavesSpaceToPlayAndStop);
};
