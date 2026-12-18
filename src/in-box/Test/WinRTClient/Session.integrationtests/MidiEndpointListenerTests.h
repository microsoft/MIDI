// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once

class MidiEndpointListenerTests
    : public WEX::TestClass<MidiEndpointListenerTests>
{
public:

    BEGIN_TEST_CLASS(MidiEndpointListenerTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    //TEST_CLASS_SETUP(ClassSetup);
    //TEST_CLASS_CLEANUP(ClassCleanup);

    //TEST_METHOD_SETUP(TestSetup);
    //TEST_METHOD_CLEANUP(TestCleanup);

    TEST_METHOD(TestMessageTypeListener);
    TEST_METHOD(TestPluginFailureDoesNotAttach);
    TEST_METHOD(TestGroupListener);
    TEST_METHOD(TestGroupAndChannelListener);

    TEST_METHOD(TestMultipleChannelListeners);
    TEST_METHOD(TestChannelListenerIncludingSystemCommonAndRealTime);
    TEST_METHOD(TestChannelListenerExcludingSystemCommonAndRealTime);
    TEST_METHOD(TestPreventCallingFurtherListeners);
    TEST_METHOD(TestSkipFlagsAreIndependentAndAccumulate);


private:


};
