// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


class MidiMessage32Tests
    : public WEX::TestClass<MidiMessage32Tests>
{
public:

    BEGIN_TEST_CLASS(MidiMessage32Tests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    //TEST_METHOD_SETUP(TestSetup);
    //TEST_METHOD_CLEANUP(TestCleanup);

    TEST_METHOD(TestCreateEmpty);
    TEST_METHOD(TestFillBufferCopiesOneWord);
    TEST_METHOD(TestMessageAndPacketType);
    TEST_METHOD(TestCreateFromWords);
    //TEST_METHOD(TestCreateFromArray);
    TEST_METHOD(TestCreateFromStruct);
    TEST_METHOD(TestInterfaceCasting);


private:


};
