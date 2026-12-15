// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================
// Sleep and resume, as midisrv reports them through IMidiSystemPowerEventSink. On suspend every
// connection ends with a goodbye (BY), its endpoint goes, and the hosts stop. A client entry which
// was connected waits as pending. On resume the hosts start again and only those entries are
// invited again.
// ============================================================================

#include "pch.h"
#include "RtpMidiTransportTests.h"

#include "Feature_Servicing_MIDI2SystemPowerEvents.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;

using RtpMidiTest::Command;
using RtpMidiTest::EntryState;
using RtpMidiTest::IsSuccess;
using RtpMidiTest::NewGuidText;
using RtpMidiTest::Peer;
using RtpMidiTest::SameText;
using RtpMidiTest::WaitFor;

namespace
{
    // what midisrv gives the plugins to finish a suspend
    constexpr uint32_t SuspendDeadlineMilliseconds{ 1000 };

    // A resume waits up to 30 seconds for a network address other devices can reach
    constexpr uint32_t ReconnectAfterResumeMilliseconds{ 45000 };

    // long enough for the worker to have invited anything it was going to
    constexpr DWORD QuietMilliseconds{ 2500 };

    // removes what a test made however it ends
    template <typename Action>
    class AtExit
    {
    public:
        explicit AtExit(_In_ Action action) : m_action(std::move(action)) {}
        ~AtExit() { try { m_action(); } catch (...) {} }

        AtExit(AtExit const&) = delete;
        AtExit& operator=(AtExit const&) = delete;

    private:
        Action m_action;
    };

    uint64_t SecondsOfSleep(_In_ uint64_t const seconds)
    {
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);

        return static_cast<uint64_t>(frequency.QuadPart) * seconds;
    }

    std::wstring ClientSection(_In_ std::wstring const& clientId, _In_ std::wstring const& name, _In_ uint16_t const port, _In_ std::wstring const& extraFields = L"")
    {
        return L"{\"create\":{\"clients\":{\"" + clientId + L"\":{\"name\":\"" + name + L"\",\"remoteAddress\":\"::1\",\"remotePort\":" +
            std::to_wstring(port) + extraFields + L"}}}}";
    }

    size_t LiveEndpointsNamed(_In_ std::vector<RtpMidiTest::ActivatedEndpoint> const& endpoints, _In_ std::wstring const& name)
    {
        return static_cast<size_t>(std::count_if(endpoints.begin(), endpoints.end(),
            [&](RtpMidiTest::ActivatedEndpoint const& endpoint) { return !endpoint.Removed && endpoint.EndpointName == name; }));
    }

    size_t EndpointsNamed(_In_ std::vector<RtpMidiTest::ActivatedEndpoint> const& endpoints, _In_ std::wstring const& name)
    {
        return static_cast<size_t>(std::count_if(endpoints.begin(), endpoints.end(),
            [&](RtpMidiTest::ActivatedEndpoint const& endpoint) { return endpoint.EndpointName == name; }));
    }
}


_Use_decl_annotations_
HRESULT RtpMidiTransportTests::SendPowerEvent(
    MidiSystemPowerEvent const powerEvent,
    MidiSystemPowerEventFlags const flags,
    uint64_t const sequence,
    uint64_t const sleepDurationTicks,
    uint32_t const deadlineMilliseconds)
{
    IMidiSystemPowerEventSink* sink{ nullptr };

    auto const hr = m_endpointManager->QueryInterface(__uuidof(IMidiSystemPowerEventSink), reinterpret_cast<void**>(&sink));
    if (FAILED(hr) || sink == nullptr) return FAILED(hr) ? hr : E_NOINTERFACE;

    auto const started = GetTickCount64();
    auto const result = sink->OnSystemPowerEvent(powerEvent, flags, sequence, sleepDurationTicks, deadlineMilliseconds);
    auto const took = GetTickCount64() - started;

    sink->Release();

    Log::Comment(String().Format(L"Power event %u, sequence %llu, returned 0x%08X after %llu ms", static_cast<uint32_t>(powerEvent), sequence, result, took));

    if (powerEvent == MidiSystemPowerEvent_Suspending)
    {
        VERIFY_IS_TRUE(took <= deadlineMilliseconds, L"Suspending returns within midisrv's deadline");
    }
    else
    {
        VERIFY_IS_TRUE(took < 500, L"Resumed and ResumeSettled return at once");
    }

    return result;
}

void RtpMidiTransportTests::NoteSharedHostAfterResume()
{
    VERIFY_IS_TRUE(WaitFor([&]()
    {
        auto const host = FindHost(m_hostId);
        if (host == nullptr || !host.GetNamedBoolean(L"hasStarted", false)) return false;

        m_hostPort = static_cast<uint16_t>(host.GetNamedNumber(L"actualPort", 0));
        return m_hostPort != 0;
    }, ReconnectAfterResumeMilliseconds), L"the shared host starts again");
}

void RtpMidiTransportTests::TestSuspendEndsConnectionsAndResumeMakesThemAgain()
{
    if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
        return;
    }

    std::wstring const remoteHostName{ L"Power Remote Host" };

    // a client entry connected to a remote host
    Peer remoteHost("Power Remote Host", true);
    VERIFY_IS_TRUE(remoteHost.Start(), L"the remote host binds a loopback port pair");

    auto const clientId = NewGuidText();
    AtExit removeClient{ [&]() { Send(Command(L"removeClient", { { L"entryIdentifier", clientId } })); } };

    VERIFY_IS_TRUE(IsSuccess(Send(ClientSection(clientId, L"Power Client", remoteHost.ControlPort()))), L"a client is accepted");
    VERIFY_IS_TRUE(WaitFor([&]() { return LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 1; }, 8000), L"the client connection has an endpoint");

    auto const firstEndpoint = [&]()
    {
        for (auto const& endpoint : m_deviceManager->Endpoints()) if (!endpoint.Removed && endpoint.EndpointName == remoteHostName) return endpoint;
        return RtpMidiTest::ActivatedEndpoint{};
    }();

    // a client entry its remote ended, which doesn't connect again by itself
    Peer endingHost("Power Ending Host", true);
    VERIFY_IS_TRUE(endingHost.Start(), L"the second remote host binds a loopback port pair");

    auto const endedClientId = NewGuidText();
    AtExit removeEndedClient{ [&]() { Send(Command(L"removeClient", { { L"entryIdentifier", endedClientId } })); } };

    VERIFY_IS_TRUE(IsSuccess(Send(ClientSection(endedClientId, L"Power Ended Client", endingHost.ControlPort(), L",\"autoReconnect\":false"))),
        L"a client which doesn't reconnect by itself is accepted");
    VERIFY_IS_TRUE(WaitFor([&]() { return endingHost.ConnectedCount() == 1; }, 8000), L"it connects");

    endingHost.EndAll();
    VERIFY_IS_TRUE(WaitFor([&]() { return EntryState(FindClient(endedClientId)) == L"unavailable"; }, 5000), L"its remote ended it");

    // a remote connected to the shared host
    Peer remoteClient("Power Remote Client", false);
    VERIFY_IS_TRUE(remoteClient.Start(), L"the remote client binds a loopback port pair");
    remoteClient.Invite(m_hostPort);
    VERIFY_IS_TRUE(WaitFor([&]() { return LiveEndpointsNamed(m_deviceManager->Endpoints(), L"Power Remote Client") == 1; }, 8000),
        L"the remote's connection to the host has an endpoint");

    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Suspending, MidiSystemPowerEventFlags_None, 101, 0, SuspendDeadlineMilliseconds));

    VERIFY_IS_TRUE(WaitFor([&]() { return !remoteHost.Ended().empty(); }, 3000), L"the remote host is told");
    VERIFY_IS_TRUE(remoteHost.Ended().front() == RtpMidi::EndReason::RemoteEndedSession, L"with a goodbye");
    VERIFY_IS_TRUE(WaitFor([&]() { return !remoteClient.Ended().empty(); }, 3000), L"the remote client is told");

    VERIFY_IS_TRUE(WaitFor([&]()
    {
        auto const endpoints = m_deviceManager->Endpoints();
        return LiveEndpointsNamed(endpoints, remoteHostName) == 0 && LiveEndpointsNamed(endpoints, L"Power Remote Client") == 0;
    }, 5000), L"no endpoint is left that can't carry data");

    VERIFY_IS_TRUE(EntryState(FindClient(clientId)) == L"pending", L"the connected entry waits to be invited again");
    VERIFY_IS_TRUE(EntryState(FindClient(endedClientId)) == L"unavailable", L"the entry its remote ended stays as it was");
    VERIFY_IS_FALSE(FindHost(m_hostId).GetNamedBoolean(L"hasStarted", true), L"the shared host stopped");

    Sleep(QuietMilliseconds);
    VERIFY_ARE_EQUAL(remoteHost.ConnectedCount(), static_cast<size_t>(0), L"nothing is invited while suspended");

    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_None, 101, SecondsOfSleep(60), 0));

    VERIFY_IS_TRUE(WaitFor([&]() { return remoteHost.ConnectedCount() == 1; }, ReconnectAfterResumeMilliseconds), L"the connected entry is invited again");
    VERIFY_IS_TRUE(WaitFor([&]() { return LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 1; }, 8000), L"its endpoint is back with the connection");

    for (auto const& endpoint : m_deviceManager->Endpoints())
    {
        if (!endpoint.Removed && endpoint.EndpointName == remoteHostName)
        {
            VERIFY_IS_TRUE(SameText(endpoint.InstanceId, firstEndpoint.InstanceId), L"with the instance id it had");
        }
    }

    NoteSharedHostAfterResume();

    Sleep(QuietMilliseconds);
    VERIFY_ARE_EQUAL(endingHost.ConnectedCount(), static_cast<size_t>(0), L"the entry its remote ended is not invited");
    VERIFY_IS_TRUE(EntryState(FindClient(endedClientId)) == L"unavailable", L"and stays as it was");
}

void RtpMidiTransportTests::TestRepeatedResumeIsHarmless()
{
    if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
        return;
    }

    std::wstring const remoteHostName{ L"Power Repeat Host" };

    Peer remoteHost("Power Repeat Host", true);
    VERIFY_IS_TRUE(remoteHost.Start(), L"the remote host binds a loopback port pair");

    auto const clientId = NewGuidText();
    AtExit removeClient{ [&]() { Send(Command(L"removeClient", { { L"entryIdentifier", clientId } })); } };

    VERIFY_IS_TRUE(IsSuccess(Send(ClientSection(clientId, L"Power Repeat Client", remoteHost.ControlPort()))), L"a client is accepted");
    VERIFY_IS_TRUE(WaitFor([&]() { return LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 1; }, 8000), L"it connects");

    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Suspending, MidiSystemPowerEventFlags_None, 102, 0, SuspendDeadlineMilliseconds));
    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Suspending, MidiSystemPowerEventFlags_None, 102, 0, SuspendDeadlineMilliseconds));

    VERIFY_IS_TRUE(WaitFor([&]() { return remoteHost.Ended().size() == 1; }, 3000), L"the remote host is told once");

    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_None, 102, SecondsOfSleep(60), 0));
    VERIFY_IS_TRUE(WaitFor([&]() { return remoteHost.ConnectedCount() == 1; }, ReconnectAfterResumeMilliseconds), L"invited again");
    VERIFY_IS_TRUE(WaitFor([&]() { return LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 1; }, 8000), L"its endpoint is back");

    auto const endpointsBefore = EndpointsNamed(m_deviceManager->Endpoints(), remoteHostName);

    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_None, 102, SecondsOfSleep(60), 0));
    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_ResumeSettled, MidiSystemPowerEventFlags_None, 102, SecondsOfSleep(60), 0));

    Sleep(QuietMilliseconds);

    VERIFY_ARE_EQUAL(remoteHost.Ended().size(), static_cast<size_t>(1), L"the new connection is not ended");
    VERIFY_ARE_EQUAL(remoteHost.ConnectedCount(), static_cast<size_t>(1), L"still connected");
    VERIFY_ARE_EQUAL(EndpointsNamed(m_deviceManager->Endpoints(), remoteHostName), endpointsBefore, L"no endpoint is made again");
    VERIFY_ARE_EQUAL(LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName), static_cast<size_t>(1), L"and the one there is stays");

    NoteSharedHostAfterResume();
}

void RtpMidiTransportTests::TestResumeWithoutSuspendDependsOnHowLongThePcSlept()
{
    if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
        return;
    }

    std::wstring const remoteHostName{ L"Power No Suspend Host" };

    Peer remoteHost("Power No Suspend Host", true);
    VERIFY_IS_TRUE(remoteHost.Start(), L"the remote host binds a loopback port pair");

    auto const clientId = NewGuidText();
    AtExit removeClient{ [&]() { Send(Command(L"removeClient", { { L"entryIdentifier", clientId } })); } };

    VERIFY_IS_TRUE(IsSuccess(Send(ClientSection(clientId, L"Power No Suspend Client", remoteHost.ControlPort()))), L"a client is accepted");
    VERIFY_IS_TRUE(WaitFor([&]() { return LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 1; }, 8000), L"it connects");

    auto const noSuspend = static_cast<MidiSystemPowerEventFlags>(MidiSystemPowerEventFlags_Detected | MidiSystemPowerEventFlags_NoMatchingSuspend);

    // One second asleep: the remote hasn't given up on the connection
    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Resumed, noSuspend, 103, SecondsOfSleep(1), 0));

    Sleep(QuietMilliseconds);
    VERIFY_IS_TRUE(remoteHost.Ended().empty(), L"a short sleep leaves the connection alone");
    VERIFY_ARE_EQUAL(LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName), static_cast<size_t>(1), L"and its endpoint");

    // Asleep for an unknown time: the connection is ended and made again
    VERIFY_SUCCEEDED(SendPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_NoMatchingSuspend, 104, 0, 0));

    VERIFY_IS_TRUE(WaitFor([&]() { return remoteHost.Ended().size() == 1; }, 5000), L"the remote host is told");
    VERIFY_IS_TRUE(WaitFor([&]() { return remoteHost.ConnectedCount() == 1; }, ReconnectAfterResumeMilliseconds), L"invited again");
    VERIFY_IS_TRUE(WaitFor([&]() { return EndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 2 && LiveEndpointsNamed(m_deviceManager->Endpoints(), remoteHostName) == 1; }, 8000),
        L"its endpoint went and came back with the connection");

    NoteSharedHostAfterResume();
}
