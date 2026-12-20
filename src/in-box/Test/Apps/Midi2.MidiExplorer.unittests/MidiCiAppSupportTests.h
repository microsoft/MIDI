// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The parts of the apps' MIDI-CI support that decide what to do without a device: sharing one
// subscription between watchers, and what to do with a Profile Details answer.
class MidiCiAppSupportTests : public WEX::TestClass<MidiCiAppSupportTests>
{
public:

    BEGIN_TEST_CLASS(MidiCiAppSupportTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OnlyAnUnregisteredContractUsesTheLocalSdk);

    // ---- one subscription shared by every watcher ----
    TEST_METHOD(SubscriptionShareReusesOneSubscription);
    TEST_METHOD(SubscriptionShareKeepsKeysApart);
    TEST_METHOD(SubscriptionShareUndoesSubscribeWhenLastWatcherLeavesFirst);
    TEST_METHOD(SubscriptionShareKeepsSubscribeForWatcherStillWaiting);
    TEST_METHOD(SubscriptionShareFailedSubscribeLeavesNothing);
    TEST_METHOD(SubscriptionShareAsksAgainAfterTheDeviceEndsIt);

    // ---- profile details ----
    TEST_METHOD(DetailsOutcomeFollowsStatus);
};
