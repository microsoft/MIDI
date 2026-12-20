// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


// Which registration a Set Profile On or Off means, the widths a device can honor, Details target
// 0x00 and the time an application has to decide, checked with made-up times.
class MidiCiProfileTests
    : public WEX::TestClass<MidiCiProfileTests>
{
public:

    BEGIN_TEST_CLASS(MidiCiProfileTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    TEST_METHOD(TestMidiCiProfileLevelIsIgnoredOnlyForStandardProfiles);
    TEST_METHOD(TestMidiCiProfileOnAtHighestLevelPicksTheHighest);
    TEST_METHOD(TestMidiCiProfileOnPrefersAnExactLevel);
    TEST_METHOD(TestMidiCiProfileOffPrefersTheEnabledLevel);
    TEST_METHOD(TestMidiCiManufacturerProfileNeedsAllFiveBytes);
    TEST_METHOD(TestMidiCiProfileWidths);
    TEST_METHOD(TestMidiCiProfileChannelCountDetails);
    TEST_METHOD(TestMidiCiProfileDecisionBudget);

private:

};
