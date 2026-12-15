// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#include "pch.h"

#include "Feature_Servicing_MIDI2SystemPowerEvents.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace NetworkMidiTest;

namespace
{
    constexpr auto InvitationTimeout{ std::chrono::seconds(15) };
    constexpr auto ReplyTimeout{ std::chrono::seconds(10) };
    constexpr auto StateTimeout{ std::chrono::seconds(10) };

    // A resume waits up to 30 seconds for a network address other devices can reach
    constexpr auto InvitationAfterResumeTimeout{ std::chrono::seconds(45) };

    // Several scans at the interval below, so an entry which was going to be invited would have been
    constexpr auto QuietPeriod{ std::chrono::seconds(3) };

    constexpr uint32_t ScanIntervalMilliseconds{ 500 };

    // so no session ends on its own for missed pings while a test runs
    constexpr uint32_t PingIntervalMilliseconds{ 60000 };

    // what midisrv gives the plugins to finish a suspend
    constexpr uint32_t SuspendDeadlineMilliseconds{ 1000 };

    // NETWORK_ERROR_CODE_INVITATION_ENDED_BY_HOST
    constexpr double EndedByHostErrorCode{ 0x78 };

    bool StartTransport(_In_ InProcessTransport& transport)
    {
        if (!transport.Start()) return false;

        auto const response = transport.Configure(
            L"{\"transportSettings\":{\"outboundPingInterval\":" + std::to_wstring(PingIntervalMilliseconds) +
            L",\"directConnectionScanInterval\":" + std::to_wstring(ScanIntervalMilliseconds) + L"}}");

        return response.has_value();
    }

    // The transport's settings outlive the transport in this process
    void RestoreDefaultSettings(_In_ InProcessTransport& transport)
    {
        transport.Configure(
            L"{\"transportSettings\":{\"outboundPingInterval\":2000,\"directConnectionScanInterval\":20000}}");
    }

    uint64_t SecondsOfSleep(_In_ uint64_t const seconds)
    {
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);

        return static_cast<uint64_t>(frequency.QuadPart) * seconds;
    }

    bool WaitUntil(_In_ std::function<bool()> const& condition, _In_ std::chrono::milliseconds const timeout)
    {
        auto const deadline = std::chrono::steady_clock::now() + timeout;

        while (std::chrono::steady_clock::now() < deadline)
        {
            if (condition()) return true;

            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        return condition();
    }

    std::optional<winrt::Windows::Data::Json::JsonObject> WaitForClientEntry(
        _In_ InProcessTransport& transport,
        _In_ std::wstring const& entryIdentifier,
        _In_ std::function<bool(winrt::Windows::Data::Json::JsonObject const&)> const& condition)
    {
        std::optional<winrt::Windows::Data::Json::JsonObject> entry{};

        auto const found = WaitUntil([&]()
            {
                entry = transport.FindClientEntry(entryIdentifier);
                return entry.has_value() && condition(entry.value());
            }, std::chrono::duration_cast<std::chrono::milliseconds>(StateTimeout));

        if (!found && entry.has_value())
        {
            Log::Comment(String().Format(L"Last state of %s: %s", entryIdentifier.c_str(), entry->Stringify().c_str()));
        }

        return found ? entry : std::nullopt;
    }

    bool IsConnected(_In_ winrt::Windows::Data::Json::JsonObject const& entry)
    {
        return entry.GetNamedBoolean(L"sessionActive", false);
    }

    bool IsEndedByHost(_In_ winrt::Windows::Data::Json::JsonObject const& entry)
    {
        return entry.GetNamedString(L"entryState", L"") == L"failed" &&
            entry.GetNamedNumber(L"lastErrorCode", 0) == EndedByHostErrorCode &&
            !entry.GetNamedBoolean(L"sessionActive", false);
    }

    // Ended by this PC for sleep: waiting to be invited again, and not marked as ended by the remote
    bool IsWaitingAfterSuspend(_In_ winrt::Windows::Data::Json::JsonObject const& entry)
    {
        return entry.GetNamedString(L"entryState", L"") == L"pending" &&
            entry.GetNamedNumber(L"lastErrorCode", 0) != EndedByHostErrorCode &&
            !entry.GetNamedBoolean(L"sessionActive", false);
    }

    bool HostHasStarted(_In_ InProcessTransport& transport, _In_ std::wstring const& hostEntry)
    {
        auto const host = transport.FindHostEntry(hostEntry);

        return host.has_value() && host->GetNamedBoolean(L"hasStarted", false);
    }

    size_t CountCommands(_In_ std::vector<RawUdpPeer::Received> const& received, _In_ CommandCode const code)
    {
        size_t count{ 0 };

        for (auto const& entry : received)
        {
            count += entry.Packet.Count(code);
        }

        return count;
    }

    // Accepts the invitation and waits until the entry has a session
    bool Accept(
        _In_ InProcessTransport& transport,
        _In_ RawUdpPeer& device,
        _In_ RawUdpPeer::Received const& invitation,
        _In_ std::wstring const& clientEntry,
        _In_ std::string const& name,
        _In_ std::string const& productInstanceId)
    {
        PacketBuilder accepted;
        accepted.StartPacket().AddInvitationReplyAccepted(name, productInstanceId);

        if (!device.SendToSender(invitation, accepted.Bytes())) return false;

        return WaitForClientEntry(transport, clientEntry, IsConnected).has_value();
    }

    // Connected by address. Returns the invitation the session was opened from.
    std::optional<RawUdpPeer::Received> ConnectAndAccept(
        _In_ InProcessTransport& transport,
        _In_ RawUdpPeer& device,
        _In_ std::wstring const& clientEntry,
        _In_ std::string const& name,
        _In_ std::string const& productInstanceId)
    {
        if (!transport.ConnectDirect(clientEntry, L"127.0.0.1", device.Port())) return std::nullopt;

        auto const invitation = device.WaitFor(CommandCode::Invitation, 0, InvitationTimeout);

        if (!invitation.has_value()) return std::nullopt;

        if (!Accept(transport, device, invitation.value(), clientEntry, name, productInstanceId)) return std::nullopt;

        return invitation;
    }

    // Says Bye from the remote host, and waits for the client's Bye Reply
    void EndFromTheHost(_In_ RawUdpPeer& device, _In_ RawUdpPeer::Received const& session, _In_ ByeReason const reason)
    {
        PacketBuilder bye;
        bye.StartPacket().AddBye(reason, "Ended by the test.");

        VERIFY_IS_TRUE(device.SendToSender(session, bye.Bytes()));
        VERIFY_IS_TRUE(device.WaitFor(CommandCode::ByeReply, session.FromPort, ReplyTimeout).has_value(), L"The client answered the Bye");
    }

    // The Bye the client sends the device, and the reason it gives
    std::optional<ByeReason> WaitForBye(_In_ RawUdpPeer& device, _In_ uint16_t const fromPort)
    {
        auto const received = device.WaitFor(CommandCode::Bye, fromPort, ReplyTimeout);

        if (!received.has_value()) return std::nullopt;

        auto const bye = received->Packet.Find(CommandCode::Bye);

        if (bye == nullptr) return std::nullopt;

        return bye->GetByeReason();
    }

    HRESULT Suspend(_In_ InProcessTransport& transport, _In_ uint64_t const sequence)
    {
        auto const started = std::chrono::steady_clock::now();

        auto const hr = transport.SendSystemPowerEvent(MidiSystemPowerEvent_Suspending, MidiSystemPowerEventFlags_None, sequence, 0, SuspendDeadlineMilliseconds);

        auto const took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();

        Log::Comment(String().Format(L"Suspending returned 0x%08X after %lld ms", hr, static_cast<long long>(took)));

        VERIFY_IS_TRUE(took <= SuspendDeadlineMilliseconds, L"Suspending returns within midisrv's deadline");

        return hr;
    }
}


void NetworkMidiPowerTests::SuspendEndsSessionsAndResumeInvitesOnlyConnectedEntries()
{
    if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
        return;
    }

    InProcessTransport transport;
    VERIFY_IS_TRUE(StartTransport(transport), L"The transport started in the test process");
    auto restoreSettings = wil::scope_exit([&transport]() { RestoreDefaultSettings(transport); });

    std::string const name{ "Power Device" };
    std::string const productInstanceId{ "power-device" };

    RawUdpPeer device;
    VERIFY_IS_TRUE(device.Open());

    auto const connectedEntry = MakeEntryIdentifier();
    auto const session = ConnectAndAccept(transport, device, connectedEntry, name, productInstanceId);
    VERIFY_IS_TRUE(session.has_value(), L"The first entry is connected");

    if (!session.has_value()) return;

    // A second entry, whose remote ended the session itself before the PC slept
    RawUdpPeer endedDevice;
    VERIFY_IS_TRUE(endedDevice.Open());

    auto const endedEntry = MakeEntryIdentifier();
    auto const endedSession = ConnectAndAccept(transport, endedDevice, endedEntry, "Power Ended Device", "power-ended-device");
    VERIFY_IS_TRUE(endedSession.has_value(), L"The second entry is connected");

    if (!endedSession.has_value()) return;

    EndFromTheHost(endedDevice, endedSession.value(), ByeReason::UserTerminated);
    VERIFY_IS_TRUE(WaitForClientEntry(transport, endedEntry, IsEndedByHost).has_value(), L"The second entry was ended by its host");

    auto const hostEntry = MakeEntryIdentifier();
    VERIFY_ARE_NOT_EQUAL(static_cast<uint16_t>(0), transport.CreateHostAndWait(hostEntry, L"nm2-power-host", false), L"A host started");

    VERIFY_IS_TRUE(WaitUntil([&]() { return transport.DeviceManager().ActiveEndpointCount() == 1; }, std::chrono::seconds(10)),
        L"The connected entry has an endpoint");

    VERIFY_SUCCEEDED(Suspend(transport, 1));

    auto const reason = WaitForBye(device, session->FromPort);
    VERIFY_IS_TRUE(reason.has_value(), L"The device was told the session ended");

    if (reason.has_value())
    {
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(ByeReason::PowerDown), static_cast<uint32_t>(reason.value()), L"The Bye says Power Down");
    }

    VERIFY_IS_TRUE(WaitForClientEntry(transport, connectedEntry, IsWaitingAfterSuspend).has_value(),
        L"The connected entry waits as pending, not as ended by its host");

    auto const ended = transport.FindClientEntry(endedEntry);
    VERIFY_IS_TRUE(ended.has_value() && IsEndedByHost(ended.value()), L"The entry its host ended stays ended");

    VERIFY_IS_FALSE(HostHasStarted(transport, hostEntry), L"The host stopped");

    VERIFY_IS_TRUE(WaitUntil([&]() { return transport.DeviceManager().ActiveEndpointCount() == 0; }, std::chrono::seconds(10)),
        L"No endpoint is left that can't carry data");

    VERIFY_ARE_EQUAL(static_cast<size_t>(0), CountCommands(device.ReceiveFor(QuietPeriod), CommandCode::Invitation), L"Nothing is invited while suspended");

    VERIFY_SUCCEEDED(transport.SendSystemPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_None, 1, SecondsOfSleep(60), 0));

    auto const again = device.WaitFor(CommandCode::Invitation, 0, InvitationAfterResumeTimeout);
    VERIFY_IS_TRUE(again.has_value(), L"The connected entry is invited again after resume");

    if (again.has_value())
    {
        VERIFY_IS_TRUE(Accept(transport, device, again.value(), connectedEntry, name, productInstanceId), L"Connected again");
    }

    VERIFY_IS_TRUE(WaitUntil([&]() { return transport.DeviceManager().ActiveEndpointCount() == 1; }, std::chrono::seconds(10)),
        L"Its endpoint is back once the session is");

    VERIFY_IS_TRUE(WaitUntil([&]() { return HostHasStarted(transport, hostEntry); }, std::chrono::seconds(10)), L"The host started again");

    VERIFY_ARE_EQUAL(static_cast<size_t>(0), CountCommands(endedDevice.ReceiveFor(QuietPeriod), CommandCode::Invitation),
        L"The entry its host ended is not invited again");

    transport.DisconnectClient(connectedEntry);
    transport.DisconnectClient(endedEntry);
    transport.RemoveHost(hostEntry);
}


void NetworkMidiPowerTests::RepeatedResumeIsHarmless()
{
    if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
        return;
    }

    InProcessTransport transport;
    VERIFY_IS_TRUE(StartTransport(transport), L"The transport started in the test process");
    auto restoreSettings = wil::scope_exit([&transport]() { RestoreDefaultSettings(transport); });

    std::string const name{ "Power Repeat Device" };
    std::string const productInstanceId{ "power-repeat-device" };

    RawUdpPeer device;
    VERIFY_IS_TRUE(device.Open());

    auto const clientEntry = MakeEntryIdentifier();
    auto const session = ConnectAndAccept(transport, device, clientEntry, name, productInstanceId);
    VERIFY_IS_TRUE(session.has_value(), L"The entry is connected");

    if (!session.has_value()) return;

    VERIFY_SUCCEEDED(Suspend(transport, 7));

    // a repeat of the same suspend does nothing more
    VERIFY_SUCCEEDED(Suspend(transport, 7));

    VERIFY_IS_TRUE(WaitForBye(device, session->FromPort).has_value(), L"The device was told the session ended");

    VERIFY_SUCCEEDED(transport.SendSystemPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_None, 7, SecondsOfSleep(60), 0));

    auto const again = device.WaitFor(CommandCode::Invitation, 0, InvitationAfterResumeTimeout);
    VERIFY_IS_TRUE(again.has_value(), L"Invited again after resume");

    if (!again.has_value()) return;

    VERIFY_IS_TRUE(Accept(transport, device, again.value(), clientEntry, name, productInstanceId), L"Connected again");

    VERIFY_SUCCEEDED(transport.SendSystemPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_None, 7, SecondsOfSleep(60), 0));
    VERIFY_SUCCEEDED(transport.SendSystemPowerEvent(MidiSystemPowerEvent_ResumeSettled, MidiSystemPowerEventFlags_None, 7, SecondsOfSleep(60), 0));

    auto const afterRepeat = device.ReceiveFor(QuietPeriod);

    VERIFY_ARE_EQUAL(static_cast<size_t>(0), CountCommands(afterRepeat, CommandCode::Bye), L"The new session is not ended");
    VERIFY_ARE_EQUAL(static_cast<size_t>(0), CountCommands(afterRepeat, CommandCode::Invitation), L"Nothing is invited again");

    auto const entry = transport.FindClientEntry(clientEntry);
    VERIFY_IS_TRUE(entry.has_value() && IsConnected(entry.value()), L"The entry is still connected");

    VERIFY_ARE_EQUAL(static_cast<size_t>(1), transport.DeviceManager().ActiveEndpointCount(), L"One endpoint, the session's");

    transport.DisconnectClient(clientEntry);
}


void NetworkMidiPowerTests::ResumeWithoutSuspendDependsOnHowLongThePcSlept()
{
    if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
        return;
    }

    InProcessTransport transport;
    VERIFY_IS_TRUE(StartTransport(transport), L"The transport started in the test process");
    auto restoreSettings = wil::scope_exit([&transport]() { RestoreDefaultSettings(transport); });

    std::string const name{ "Power No Suspend Device" };
    std::string const productInstanceId{ "power-no-suspend-device" };

    RawUdpPeer device;
    VERIFY_IS_TRUE(device.Open());

    auto const clientEntry = MakeEntryIdentifier();
    auto const session = ConnectAndAccept(transport, device, clientEntry, name, productInstanceId);
    VERIFY_IS_TRUE(session.has_value(), L"The entry is connected");

    if (!session.has_value()) return;

    auto const noSuspend = static_cast<MidiSystemPowerEventFlags>(MidiSystemPowerEventFlags_Detected | MidiSystemPowerEventFlags_NoMatchingSuspend);

    // One second asleep: the remote hasn't given up on the session
    VERIFY_SUCCEEDED(transport.SendSystemPowerEvent(MidiSystemPowerEvent_Resumed, noSuspend, 20, SecondsOfSleep(1), 0));

    auto const afterShortSleep = device.ReceiveFor(QuietPeriod);
    VERIFY_ARE_EQUAL(static_cast<size_t>(0), CountCommands(afterShortSleep, CommandCode::Bye), L"A short sleep leaves the session alone");

    auto const entry = transport.FindClientEntry(clientEntry);
    VERIFY_IS_TRUE(entry.has_value() && IsConnected(entry.value()), L"The entry is still connected");

    // Asleep for an unknown time: the session is ended and made again. The Bye and the new
    // invitation can arrive together, so both are looked for in what arrives.
    VERIFY_SUCCEEDED(transport.SendSystemPowerEvent(MidiSystemPowerEvent_Resumed, MidiSystemPowerEventFlags_NoMatchingSuspend, 21, 0, 0));

    std::optional<ByeReason> reason{};
    std::optional<RawUdpPeer::Received> again{};

    auto const deadline = std::chrono::steady_clock::now() + InvitationAfterResumeTimeout;

    while ((!reason.has_value() || !again.has_value()) && std::chrono::steady_clock::now() < deadline)
    {
        for (auto& received : device.ReceiveFor(std::chrono::milliseconds(100)))
        {
            if (!reason.has_value() && received.FromPort == session->FromPort)
            {
                if (auto const bye = received.Packet.Find(CommandCode::Bye); bye != nullptr)
                {
                    reason = bye->GetByeReason();
                }
            }

            if (reason.has_value() && !again.has_value() && received.Packet.Contains(CommandCode::Invitation))
            {
                again = received;
            }
        }
    }

    VERIFY_IS_TRUE(reason.has_value(), L"The device was told the session ended");

    if (reason.has_value())
    {
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(ByeReason::PowerDown), static_cast<uint32_t>(reason.value()), L"The Bye says Power Down");
    }

    VERIFY_IS_TRUE(again.has_value(), L"Invited again");

    if (again.has_value())
    {
        VERIFY_IS_TRUE(Accept(transport, device, again.value(), clientEntry, name, productInstanceId), L"Connected again");
    }

    transport.DisconnectClient(clientEntry);
}