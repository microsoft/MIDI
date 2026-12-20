// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


// MIDI Message Report rules: which inquiries are well formed, what a channel, group or block
// request selects, which state messages belong in a report, and how a report is split into calls.
class MidiCiReportTests
    : public WEX::TestClass<MidiCiReportTests>
{
public:

    BEGIN_TEST_CLASS(MidiCiReportTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    TEST_METHOD(TestMidiCiReportInquiryReading);
    TEST_METHOD(TestMidiCiReportRegistrationRules);
    TEST_METHOD(TestMidiCiReportScopeForChannelGroupAndBlock);
    TEST_METHOD(TestMidiCiReportScopeIntersection);
    TEST_METHOD(TestMidiCiReportBeginWithinRequest);
    TEST_METHOD(TestMidiCiReportPacketClassification);
    TEST_METHOD(TestMidiCiReportValidatorAcceptsTheExample);
    TEST_METHOD(TestMidiCiReportValidatorRejectsOutOfScope);
    TEST_METHOD(TestMidiCiReportValidatorNeedsPairedNotes);
    TEST_METHOD(TestMidiCiReportValidatorAllowsCompoundSequences);
    TEST_METHOD(TestMidiCiReportCallPlanning);
    TEST_METHOD(TestMidiCiReportDecisionBudget);

private:

};
