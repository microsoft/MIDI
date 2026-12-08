// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Live knobs, Freeze and New seed for generators (design section 72): controller values scaled
// to each kind of setting, the settings moved, mappings learned, forgotten and saved, Freeze
// repeating a pass, no note left sounding while settings change, and the moves becoming one undo
// step before the next edit.
class LiveControlsTests : public WEX::TestClass<LiveControlsTests>
{
public:

    BEGIN_TEST_CLASS(LiveControlsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ControllersScaleToEachKindOfSetting);
    TEST_METHOD(SevenAndThirtyTwoBitControllersAgree);
    TEST_METHOD(SettingsMoveAndStayInTheirRange);
    TEST_METHOD(MappingsAreLearnedHeardAndForgotten);
    TEST_METHOD(MappingsAreSavedAndUntrustedOnesLeftOut);
    TEST_METHOD(FreezeRepeatsTheSamePass);
    TEST_METHOD(ChangingAndFreezingWhilePlayingLeavesNoNoteSounding);
    TEST_METHOD(ControllerMovesAreOneStepBeforeTheNextEdit);
    TEST_METHOD(FreezeIsOnTheRemoteControlMap);
};
