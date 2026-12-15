// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Where incoming MIDI waits for Sequencer: the order it comes off in, what happens when it's full,
// and the input thread that hands it to the app.
class InputQueueTests : public WEX::TestClass<InputQueueTests>
{
public:

    BEGIN_TEST_CLASS(InputQueueTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(MessagesComeOffInTheOrderTheyWentOn);
    TEST_METHOD(AFullQueueWaitsThenDrops);
    TEST_METHOD(AFullQueueTakesAMessageWhenRoomOpens);
    TEST_METHOD(MalformedMessagesAreDropped);
    TEST_METHOD(ManyThreadsCanPushAtOnce);
    TEST_METHOD(ThePumpDeliversInOrderAndStops);
    TEST_METHOD(ASinkThatThrowsDoesntStopThePump);
};
