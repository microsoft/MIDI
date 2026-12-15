// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// What the Clock and sync page in Settings keeps, and what it says is missing (ClockSync.h).
class ClockSyncTests : public WEX::TestClass<ClockSyncTests>
{
public:

    BEGIN_TEST_CLASS(ClockSyncTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(FollowingAnotherDeviceNeedsADevice);
    TEST_METHOD(TheSequencesOwnTempoKeepsTheChosenDevice);
    TEST_METHOD(FollowingKeepsTheChosenDeviceAndGroup);
    TEST_METHOD(FollowingKeepsWhatHappensWhenTheClockStops);
    TEST_METHOD(TimeCodeThatsOnNeedsADevice);
    TEST_METHOD(TimeCodeThatsOnNeedsAStartItCanRead);
    TEST_METHOD(TimeCodeKeepsItsStartInStandardForm);
    TEST_METHOD(TimeCodeThatsOffKeepsTheSavedStart);
};
