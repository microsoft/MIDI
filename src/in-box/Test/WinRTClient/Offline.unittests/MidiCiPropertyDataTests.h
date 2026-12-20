// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


// Property Exchange text escaping, ACK and NAK message text, media defaults, reply status classes,
// and the JSON that ResourceList entries and DeviceInfo produce.
class MidiCiPropertyDataTests
    : public WEX::TestClass<MidiCiPropertyDataTests>
{
public:

    BEGIN_TEST_CLASS(MidiCiPropertyDataTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    TEST_METHOD(TestNativeMcoded7MatchesSpecExample);
    TEST_METHOD(TestJsonTextEscapesToSevenBit);
    TEST_METHOD(TestJsonStringSevenBitByteCount);
    TEST_METHOD(TestAcknowledgmentTextEscapes);
    TEST_METHOD(TestAcknowledgmentTextTruncatesWholeCharacters);
    TEST_METHOD(TestAcknowledgmentTextDecodes);
    TEST_METHOD(TestAcknowledgmentTextByteLimit);
    TEST_METHOD(TestResourceMediaDefaults);
    TEST_METHOD(TestReplyStatusClasses);
    TEST_METHOD(TestNakTextRoundTripsThroughEscapes);
    TEST_METHOD(TestResourceListEntryDefaults);
    TEST_METHOD(TestResourceListEntryReadsDefaultsWhenAbsent);
    TEST_METHOD(TestResourceListEntryOmitsDefaultOnlyArrays);
    TEST_METHOD(TestDeviceInfoAlwaysWritesStrings);
    TEST_METHOD(TestMediaTypesMatchIgnoresCase);
    TEST_METHOD(TestJsonPointerTokens);

private:

};
