// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

//MODULE_SETUP(ModuleSetup);
//bool ModuleSetup()
//{
//    winrt::init_apartment();
//    return true;
//}

class MidiBSToUMPTransformTests
    : public WEX::TestClass<MidiBSToUMPTransformTests>,
    public IMidiCallback
{
public:

    BEGIN_TEST_CLASS(MidiBSToUMPTransformTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Midi2.BS2UMPTransform.dll")
    END_TEST_CLASS()

    TEST_CLASS_SETUP(ClassSetup);
    //TEST_CLASS_CLEANUP(ClassCleanup);

    //TEST_METHOD_SETUP(TestSetup);
    //TEST_METHOD_CLEANUP(TestCleanup);

    TEST_METHOD(TestBSToUMPWithSysEx7);
    TEST_METHOD(TestBSToUMPWithEmbeddedStartStopSysEx7);
    TEST_METHOD(TestTranslateFromBytesWithEmbeddedRealTimeAndSysEx7);
    TEST_METHOD(TestEmptySysEx7);
    TEST_METHOD(TestShortSysEx7);
    TEST_METHOD(TestTimingClock);
    TEST_METHOD(TestTimingClockPadded);
    TEST_METHOD(TestCCPadded);
    TEST_METHOD(TestIssueGithub1040CorruptedIncomingSysExIdeal);
    TEST_METHOD(TestIssueGithub1040SysEx7SurvivesUsbSizedChunkedDelivery);
    TEST_METHOD(TestBasicMalformedSysex);
    TEST_METHOD(TestStatusByteTerminatesOpenSysEx7);
    TEST_METHOD(TestStatusByteTerminatesMultiPacketSysEx7);
    TEST_METHOD(TestTuneRequestTerminatesOpenSysEx7);
    TEST_METHOD(TestStatusByteTerminatesOpenSysEx7WithLateEndByte);
    TEST_METHOD(TestSysEx7StartWithPendingDataStartsNewMessage);
    TEST_METHOD(TestSysEx7AbandonedMidMessageIsTerminated);
    TEST_METHOD(TestZeroWordsInsideMessagesSurvive);
    
    //TEST_METHOD(TestLongSysEx7);



    void InternalTestBytes(
        _In_ uint8_t const groupIndex,
        _In_reads_bytes_(byteCount) uint8_t const bytes[], 
        _In_ uint32_t const byteCount, 
        /*_In_ uint16_t const expectedMessageCount,*/
        _In_ std::vector<uint32_t> const expectedWords);

    // Delivers the byte stream in separate SendMidiMessage calls, the way a driver
    // hands up a burst of packets, and checks the SysEx payload survives intact.
    void InternalTestSysEx7InChunks(
        _In_ uint8_t const groupIndex,
        _In_reads_bytes_(byteCount) uint8_t const bytes[],
        _In_ uint32_t const byteCount,
        _In_ std::vector<uint32_t> const chunkSizePattern);

    STDMETHOD(Callback)(_In_ MessageOptionFlags, _In_ PVOID Data, _In_ UINT Size, _In_ LONGLONG Position, LONGLONG Context)
    {
        if (m_MidiInCallback)
        {
            m_MidiInCallback(Data, Size, Position, Context);
        }
        return S_OK;
    }

    // The test library is not refcounted, stubbed.
    STDMETHODIMP QueryInterface(REFIID, void**) { return S_OK; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }

private:

    std::function<void(PVOID, UINT, LONGLONG, LONGLONG)> m_MidiInCallback;
};
