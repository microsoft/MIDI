// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

MODULE_SETUP(ModuleSetup);
bool ModuleSetup()
{
    winrt::init_apartment();
    return true;
}

class MidiSchedulerTransformTests
    : public WEX::TestClass<MidiSchedulerTransformTests>,
    public IMidiCallback
{
public:

    BEGIN_TEST_CLASS(MidiSchedulerTransformTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Midi2.SchedulerTransform.dll")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Midi2.MidiSrvTransport.dll")
    END_TEST_CLASS()

    TEST_CLASS_SETUP(ClassSetup);
    //TEST_CLASS_CLEANUP(ClassCleanup);

    //TEST_METHOD_SETUP(TestSetup);
    //TEST_METHOD_CLEANUP(TestCleanup);

    // Baseline measurements of the shipping scheduler. These report numbers rather than
    // asserting thresholds, so they do not fail when the machine is busy.
    TEST_METHOD(BaselineTimingByLeadTime);
    TEST_METHOD(BaselineTimingByQueueDepth);
    TEST_METHOD(BaselineIdenticalTimestampBurst);
    TEST_METHOD(BaselineShuffledEnqueueOrder);

    // Measures how late each wait primitive actually wakes, which is what sizes any residual spin.
    TEST_METHOD(ProbeWakeupAccuracy);

    // The regression guard for the whole scheduler effort. KIR gated, because the original
    // scheduler legitimately fails it.
    TEST_METHOD(SchedulerDoesNotBusyWait);
    TEST_METHOD(EnforcesMaximumSchedulingTime);

    // Batched cross-process reads pass every message sharing a timestamp in one buffer.
    TEST_METHOD(SameTimestampBatchIsDeliveredOnTime);
    TEST_METHOD(IncompleteBatchIsRefused);

    void RunBaselineScenario(
        _In_z_ wchar_t const* label,
        _In_ uint32_t messageCount,
        _In_ uint32_t leadMilliseconds,
        _In_ uint32_t spacingMicroseconds,
        _In_ bool shuffleEnqueueOrder);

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
    // Set by RunBaselineScenario so a test can assert on the last run.
    double m_lastWorkerCpuPercent{ 0.0 };
    std::function<void(PVOID, UINT32, LONGLONG, LONGLONG)> m_MidiInCallback;
};

