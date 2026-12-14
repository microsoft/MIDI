// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Sleep and resume, as midisrv reports them through IMidiSystemPowerEventSink. On suspend every
// session ends with a Bye saying Power Down (0x02), its endpoint goes, and each host stops. A
// client entry which was connected waits as pending, not as ended by the remote. On resume the
// hosts start again and only those entries are invited again.
//
// Runs the transport in the test process (see NetworkMidiTestInProcess.h) against a fake device.
class NetworkMidiPowerTests
    : public WEX::TestClass<NetworkMidiPowerTests>
{
public:

    BEGIN_TEST_CLASS(NetworkMidiPowerTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Midi2.NetworkMidiTransport.dll")
    END_TEST_CLASS()

    // A connected entry is told Power Down and waits as pending. One the remote had ended stays
    // ended. Nothing is invited while suspended. Resume invites only the connected one again.
    TEST_METHOD(SuspendEndsSessionsAndResumeInvitesOnlyConnectedEntries);

    // The same Resumed twice, and a ResumeSettled after it, leave the new session alone
    TEST_METHOD(RepeatedResumeIsHarmless);

    // A resume with no suspend before it: a short sleep leaves the session alone, one of unknown
    // length ends it and invites again
    TEST_METHOD(ResumeWithoutSuspendDependsOnHowLongThePcSlept);
};
