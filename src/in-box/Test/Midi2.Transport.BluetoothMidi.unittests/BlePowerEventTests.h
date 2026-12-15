// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

#include <WexTestClass.h>

// What the transport queues for its worker after each system power event. The work itself needs
// a radio, but deciding what to do, and doing it once however often an event is sent, does not.
class BlePowerEventTests
    : public WEX::TestClass<BlePowerEventTests>
{
public:
    BEGIN_TEST_CLASS(BlePowerEventTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TestSuspendingQueuesNothing);
    TEST_METHOD(TestResumedResynchronizesClocksRestartsDiscoveryAndReconnects);
    TEST_METHOD(TestResumeSettledKeepsTheClocks);
    TEST_METHOD(TestUnknownEventQueuesNothing);
    TEST_METHOD(TestDuplicateResumedIsDoneOnce);
    TEST_METHOD(TestResumeSettledBeforeResumedIsHandledKeepsTheClockReset);
};
