// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


// Transaction deadlines and their extensions, chunk order, ACK and NAK matching, Request ID
// allocation and subscription identifiers, checked with made-up times.
class MidiCiTransactionTests
    : public WEX::TestClass<MidiCiTransactionTests>
{
public:

    BEGIN_TEST_CLASS(MidiCiTransactionTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    TEST_METHOD(TestMidiCiTimeoutWaitExtendsFromCurrentDeadline);
    TEST_METHOD(TestMidiCiDeadlineArithmeticSaturates);
    TEST_METHOD(TestMidiCiPropertyNotifyActions);
    TEST_METHOD(TestMidiCiChunksInOrderComplete);
    TEST_METHOD(TestMidiCiChunkCountMayShrinkButNotGrow);
    TEST_METHOD(TestMidiCiChunkGapOrRepeatIsOutOfSequence);
    TEST_METHOD(TestMidiCiChunkZeroIsIncomplete);
    TEST_METHOD(TestMidiCiChunkTransferSizeIsBounded);
    TEST_METHOD(TestMidiCiAcknowledgmentMatching);
    TEST_METHOD(TestMidiCiRequestIdPoolUsesAllIdsOnce);
    TEST_METHOD(TestMidiCiAssignedSubscribeIdValidation);
    TEST_METHOD(TestMidiCiGeneratedSubscribeIds);
    TEST_METHOD(TestMidiCiPropertySetTimeoutWaitSchedule);
    TEST_METHOD(TestMidiCiPropertySetTimeoutWaitPolicy);
    TEST_METHOD(TestMidiCiPropertySetDecisionTable);
    TEST_METHOD(TestMidiCiPropertySetDecisionValidation);
    TEST_METHOD(TestMidiCiOutgoingTransferStops);
    TEST_METHOD(TestMidiCiStalledTransferExpiry);

private:

};
