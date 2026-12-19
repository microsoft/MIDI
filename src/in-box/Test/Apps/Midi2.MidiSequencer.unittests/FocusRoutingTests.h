// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The order in which a key press is decided (FocusRouting.h), with the cases the migration
// contract says must keep working.
class FocusRoutingTests : public WEX::TestClass<FocusRoutingTests>
{
public:

    BEGIN_TEST_CLASS(FocusRoutingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheSetlistKeysWorkWhileTyping);
    TEST_METHOD(SpaceTogglesPickedPatternStepsOtherwisePlays);
    TEST_METHOD(SpaceLaunchesAFocusedStagePad);
    TEST_METHOD(ATrackFlagKeepsEnterAndLeavesSpaceToPlay);
    TEST_METHOD(DeleteGoesToTheFocusedEditor);
    TEST_METHOD(ABoxKeepsCtrlKeysAndNothingElseDoes);
    TEST_METHOD(TheStageViewLeavesOutEditingKeysOnlyWhileFocused);
    TEST_METHOD(ABoxInTheStageViewStillTypes);
    TEST_METHOD(AnAssignedShortcutComesBeforeTheDefaults);
    TEST_METHOD(TheChordsWindowKeepsItsKeys);
    TEST_METHOD(TheKeyWindowKeepsItsKeys);
};
