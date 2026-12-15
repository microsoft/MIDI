// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Sending several messages in one call: which messages leave together, how a call is kept under
// the connection's limit, and what's lost when a call fails.
class UmpBatchTests : public WEX::TestClass<UmpBatchTests>
{
public:

    BEGIN_TEST_CLASS(UmpBatchTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OneMomentLeavesInOneCall);
    TEST_METHOD(ANewMomentStartsANewCall);
    TEST_METHOD(MessagesOfEverySizeStayWhole);
    TEST_METHOD(ACallNeverGoesOverTheLimit);
    TEST_METHOD(TheLimitAlwaysFitsAMessage);
    TEST_METHOD(AFailedCallDropsTheRestOfItsMoment);
    TEST_METHOD(AFlushLetsAFailedMomentSendAgain);
    TEST_METHOD(ASysExMessageThatLostAPacketIsCutShort);
    TEST_METHOD(OtherSysExStreamsKeepGoing);
    TEST_METHOD(MalformedMessagesAreDropped);
};
