// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

#include "RtpMidiTestMocks.h"
#include "RtpMidiTestPeer.h"
#include "RtpMidiTestJson.h"

// The service transport DLL, loaded into this process through DllGetClassObject and handed mock
// service interfaces. Remote devices are real protocol engines talking to it over loopback.
//
// The transport keeps process-wide state, as it would in the service, so the class shares one
// transport and one host across its tests. Each test looks only at the endpoints it caused.
class RtpMidiTransportTests
    : public WEX::TestClass<RtpMidiTransportTests>
{
public:

    BEGIN_TEST_CLASS(RtpMidiTransportTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"ThreadingModel", L"MTA")
    END_TEST_CLASS()

    TEST_CLASS_SETUP(ClassSetup);
    TEST_CLASS_CLEANUP(ClassCleanup);

    TEST_METHOD(TestHostDefinedBeforeTheEndpointManagerStarts);
    TEST_METHOD(TestRemoteInvitesHost);
    TEST_METHOD(TestClientConnectsToRemoteHost);
    TEST_METHOD(TestClientInvitesTheAddressWindowsPrefers);
    TEST_METHOD(TestClientTriesTheNextAddressWhenOneDoesNotAnswer);
    TEST_METHOD(TestSameNameFromTwoRemotesGetsTwoEndpoints);
    TEST_METHOD(TestRestartedRemoteReplacesItsOldConnection);
    TEST_METHOD(TestEndpointOpenedAgainBeforeTheOldOneCloses);
    TEST_METHOD(TestEndpointOpenedWhileItIsBeingActivated);
    TEST_METHOD(TestHostileConfigurationIsRejected);
    TEST_METHOD(TestDeeplyNestedJsonIsRejected);
    TEST_METHOD(TestEightRemotesWithMidiBothWays);
    TEST_METHOD(TestConnectionChurn);
    TEST_METHOD(TestRemoveHost);
    TEST_METHOD(TestAutomaticHostReportsMissingTheDefaultPort);

    // who may connect, in RtpMidiApprovalTests.cpp
    TEST_METHOD(TestInvitationIsHeldUntilApprovedOnce);
    TEST_METHOD(TestApproveAlwaysIsRemembered);
    TEST_METHOD(TestApproveUntilRestartBeforeTheRemoteAsks);
    TEST_METHOD(TestDenyOnceRefusesTheWaitingRemote);
    TEST_METHOD(TestDenyAlwaysEndsTheConnectionAndRefusesFromThenOn);
    TEST_METHOD(TestForgettingADecisionAsksAgain);
    TEST_METHOD(TestRememberedDecisionsFromTheConfigurationFile);
    TEST_METHOD(TestDeniedRemoteIsRefusedByAHostWhichAllowsAnyone);
    TEST_METHOD(TestUnrecognizedPolicyRequiresApproval);
    TEST_METHOD(TestApprovalCommandsCheckTheirArguments);
    TEST_METHOD(TestNamesDefaultToThisPcName);
    TEST_METHOD(TestApprovalHoldsForTheAddressItShowed);

    // the send speed limit, in RtpMidiSendSpeedTests.cpp
    TEST_METHOD(TestSendSpeedLimitPacesALargeSysEx);
    TEST_METHOD(TestSendSpeedLimitNeverDelaysAQuietConnection);
    TEST_METHOD(TestSendSpeedLimitChangesWithoutReconnecting);
    TEST_METHOD(TestSendSpeedLimitSlowsAFastSenderWithoutLosingAnything);
    TEST_METHOD(TestSendSpeedLimitThinsABackedUpSweep);
    TEST_METHOD(TestSendSpeedLimitSendsEveryValueWithSkippingOff);
    TEST_METHOD(TestSendSpeedLimitReadsAnythingAboveTheMaximumAsUnlimited);

    // a speed of a remote's own on a host, also in RtpMidiSendSpeedTests.cpp
    TEST_METHOD(TestRemoteClientSpeedIsUsedInsteadOfTheHostSpeed);
    TEST_METHOD(TestRemoteClientSpeedChangesWithoutReconnecting);
    TEST_METHOD(TestRemoteClientSpeedsAreCheckedAndKeptWithTheHost);
    TEST_METHOD(TestRemoteClientCanTurnOffSkipping);

    // the channel notes carry on the wire, and a host without a journal, in RtpMidiChannelTests.cpp
    TEST_METHOD(TestNotesKeepTheirChannelOnTheWire);
    TEST_METHOD(TestHostWithoutJournalSendsNone);

    // a client which keeps its endpoint while its remote is away, in RtpMidiKeptEndpointTests.cpp
    TEST_METHOD(TestKeptEndpointIsThereBeforeTheRemote);
    TEST_METHOD(TestKeptEndpointStaysWhileTheRemoteIsAway);
    TEST_METHOD(TestKeptEndpointRunsOutAfterItsRetention);
    TEST_METHOD(TestKeepingCanBeTurnedOnAndOffWhileConnected);
    TEST_METHOD(TestOfflineRetentionValuesAreChecked);

    // a host which keeps a remote's endpoint while it is away, in RtpMidiHostKeptEndpointTests.cpp
    TEST_METHOD(TestHostKeptEndpointIsThereBeforeTheRemote);
    TEST_METHOD(TestHostKeepsAnEndpointChosenWhileConnected);
    TEST_METHOD(TestHostKeptEndpointGoesWithItsSettingsAndItsHost);
    TEST_METHOD(TestOnlyOneRemoteOfANameIsKept);
    TEST_METHOD(TestDisconnectingARemoteHereEndsItsTimedEndpoint);
    TEST_METHOD(TestRestartedRemoteKeepsItsHostEndpoint);
    TEST_METHOD(TestHostOfflineRetentionValuesAreChecked);
    TEST_METHOD(TestKeptHostEndpointGoesBackOnlyToItsAddress);

    // sleep and resume, in RtpMidiPowerTests.cpp
    TEST_METHOD(TestSuspendEndsConnectionsAndResumeMakesThemAgain);
    TEST_METHOD(TestRepeatedResumeIsHarmless);
    TEST_METHOD(TestResumeWithoutSuspendDependsOnHowLongThePcSlept);

private:
    // What midisrv calls around sleep and resume. In RtpMidiPowerTests.cpp.
    HRESULT SendPowerEvent(_In_ MidiSystemPowerEvent const powerEvent, _In_ MidiSystemPowerEventFlags const flags, _In_ uint64_t const sequence, _In_ uint64_t const sleepDurationTicks, _In_ uint32_t const deadlineMilliseconds);

    // The shared host starts again on resume, maybe on another port
    void NoteSharedHostAfterResume();

    winrt::Windows::Data::Json::JsonObject Send(std::wstring const& text, HRESULT* result = nullptr);
    winrt::Windows::Data::Json::JsonObject FindHost(std::wstring const& hostId);
    winrt::Windows::Data::Json::JsonObject FindClient(std::wstring const& clientId);

    // A host of the test's own, so its decisions and connections are not shared. Never advertised.
    std::wstring CreateHost(std::wstring const& fields, uint16_t& port);
    void RemoveHost(std::wstring const& hostId);

    winrt::Windows::Data::Json::JsonObject Decide(std::wstring const& verb, std::wstring const& hostId, std::wstring const& remoteName, std::wstring const& scope);
    winrt::Windows::Data::Json::JsonObject FindPending(std::wstring const& hostId, std::wstring const& remoteName);

    IMidiTransport* m_transport{ nullptr };
    IMidiTransportConfigurationManager* m_configuration{ nullptr };
    IMidiEndpointManager* m_endpointManager{ nullptr };

    // never freed: the transport's process-wide state outlives this class and keeps them
    RtpMidiTest::MockDeviceManager* m_deviceManager{ nullptr };
    RtpMidiTest::MockProtocolManager* m_protocolManager{ nullptr };

    std::wstring m_hostId;
    uint16_t m_hostPort{ 0 };

    // A client in place before the endpoint manager starts, as one saved in the configuration file
    // is, whose remote does not answer yet. In RtpMidiKeptEndpointTests.cpp.
    void DefineKeptClientBeforeStart();
    void NoteKeptEndpointAfterStart();

    std::wstring m_keptClientId;

    // the interface id of its endpoint when Initialize returned, empty when there was none
    std::wstring m_keptEndpointAtStart;

    // A remote whose endpoint the shared host keeps always, set before the endpoint manager
    // starts, which has never connected. In RtpMidiHostKeptEndpointTests.cpp.
    void DefineKeptHostRemoteBeforeStart();
    void NoteKeptHostEndpointAfterStart();

    std::wstring m_keptHostEndpointAtStart;
};
