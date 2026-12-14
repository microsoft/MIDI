// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Momentary mute and solo, and mute groups (design section 76).
class MuteGroupsTests : public WEX::TestClass<MuteGroupsTests>
{
public:

    BEGIN_TEST_CLASS(MuteGroupsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(UnmutingATrackInAGroupMutesTheRest);
    TEST_METHOD(HeldSwitchesFlipOnlyWhileHeld);
    TEST_METHOD(AShortPressClicksAndALongOneHolds);
    TEST_METHOD(MuteGroupIsSavedInTheFile);
    TEST_METHOD(AHeldMuteEndsEveryNoteItStarted);
    TEST_METHOD(RemoteControllersHoldMuteAndSolo);
};
