// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


// Profile addresses, the Mcoded7 codec and the Process Inquiry builders work without a connection,
// so they're tested here byte for byte.
class MidiCapabilityInquiryHelperTests
    : public WEX::TestClass<MidiCapabilityInquiryHelperTests>
{
public:

    BEGIN_TEST_CLASS(MidiCapabilityInquiryHelperTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    TEST_METHOD(TestProfileAddressChannel);
    TEST_METHOD(TestProfileAddressGroupAndFunctionBlock);
    TEST_METHOD(TestProfileAddressImplicitFunctionBlock);
    TEST_METHOD(TestProfileAddressRejectsInvalidInput);
    TEST_METHOD(TestProfileAddressValuesAreCopies);
    TEST_METHOD(TestProfileAddressComparison);

    TEST_METHOD(TestProfileIdIgnoringLevel);

    TEST_METHOD(TestMcoded7EncodeBytes);
    TEST_METHOD(TestMcoded7DecodeBytes);
    TEST_METHOD(TestMcoded7RoundTripsEveryByteValue);
    TEST_METHOD(TestMcoded7EmptyInput);
    TEST_METHOD(TestMcoded7NullOrUnreadableInput);
    TEST_METHOD(TestMcoded7DecodeRejectsInvalidData);

    TEST_METHOD(TestProcessInquiryCapabilitiesBytes);
    TEST_METHOD(TestProcessInquiryCapabilitiesReplyBytes);
    TEST_METHOD(TestMidiMessageReportExchangeBytes);
    TEST_METHOD(TestMidiMessageReportFieldsAreRead);
    TEST_METHOD(TestProcessInquiryBuildersRejectInvalidInput);

private:

};
