// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

// Sleep, hibernate and resume.
//
// A session can't survive the PC sleeping: the remote stops hearing pings and ends it, and the
// sockets and the DNS-SD registration may not work after the PC wakes on another network. Left
// alone, every endpoint stays listed after resume while it can carry nothing, and an app which
// opens one straight away fails.
//
// So on suspend every session is ended with a Bye saying the PC is powering down, every host is
// stopped, which withdraws its advertisement and removes its endpoints, and every client entry
// which was connected goes back to pending. On resume, once there is a network, the hosts are
// started again on new sockets and the client entries are invited again. Endpoints come back only
// as sessions open, so none is listed which can't carry data.

#include "pch.h"
#include "Feature_Servicing_MIDI2SystemPowerEvents.h"

namespace
{
    // The longest a resume waits for an address before it starts the hosts anyway
    constexpr uint32_t SystemPowerNetworkWaitMilliseconds{ 30000 };
    constexpr uint32_t SystemPowerNetworkPollMilliseconds{ 250 };

    // A resume with no suspend before it, after a sleep shorter than this, leaves the sessions
    // alone. A remote waits several missed pings before it ends a session, so they are still up.
    // A longer sleep, or one of unknown length, has outlasted that, so they are ended and made again.
    constexpr uint64_t SystemPowerShortSleepMilliseconds{ 5000 };

    // Part of midisrv's deadline is kept back, so this returns before midisrv stops waiting
    uint32_t SuspendWaitMilliseconds(_In_ uint32_t const deadlineMilliseconds) noexcept
    {
        return deadlineMilliseconds - (deadlineMilliseconds / 4);
    }

    uint64_t TicksToMilliseconds(_In_ uint64_t const ticks) noexcept
    {
        auto const frequency = internal::GetMidiTimestampFrequency();

        if (frequency == 0)
        {
            return 0;
        }

        return (ticks / frequency) * 1000 + ((ticks % frequency) * 1000) / frequency;
    }

    // A link-local address is there as soon as an adapter is up, before DHCP has answered, so it
    // says nothing about whether other devices can reach this PC yet
    bool IsRoutableAddress(_In_ std::wstring const& address) noexcept
    {
        if (address.empty())
        {
            return false;
        }

        if (address.rfind(L"169.254.", 0) == 0)
        {
            return false;
        }

        if (address.size() >= 5 && _wcsnicmp(address.c_str(), L"fe80:", 5) == 0)
        {
            return false;
        }

        return true;
    }

    bool HasUsableNetwork() noexcept
    {
        try
        {
            for (auto const& adapter : ::WindowsMidiServicesInternal::GetMidiNetworkAdapters())
            {
                if (!adapter.IsUsable())
                {
                    continue;
                }

                if (std::any_of(adapter.IPv4Addresses.begin(), adapter.IPv4Addresses.end(), IsRoutableAddress) ||
                    std::any_of(adapter.IPv6Addresses.begin(), adapter.IPv6Addresses.end(), IsRoutableAddress))
                {
                    return true;
                }
            }
        }
        CATCH_LOG();

        return false;
    }
}


_Use_decl_annotations_
HRESULT
CMidi2NetworkMidiEndpointManager::OnSystemPowerEvent(
    MidiSystemPowerEvent powerEvent,
    MidiSystemPowerEventFlags flags,
    UINT64 sequence,
    UINT64 sleepDurationTicks,
    UINT32 deadlineMilliseconds)
try
{
    TraceLoggingWrite(
        MidiNetworkMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"System power event", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(static_cast<uint32_t>(powerEvent), "event"),
        TraceLoggingUInt32(static_cast<uint32_t>(flags), "flags"),
        TraceLoggingUInt64(sequence, "sequence"),
        TraceLoggingUInt64(TicksToMilliseconds(sleepDurationTicks), "sleep duration ms"),
        TraceLoggingUInt32(deadlineMilliseconds, "deadline ms")
    );

    if (!m_initialized)
    {
        return S_FALSE;
    }

    RETURN_IF_FAILED(EnsureSystemPowerWorker());

    switch (powerEvent)
    {
    case MidiSystemPowerEvent_Suspending:
    {
        std::unique_lock lock{ m_systemPowerLock };

        if (m_systemPowerWorkerStopped)
        {
            return S_FALSE;
        }

        // Already suspended and nothing put back since: a repeat, or a suspend after a resume
        // which never arrived. Everything is stopped already.
        if (m_systemPowerSuspended && !m_systemPowerRestoreRequested && !m_systemPowerRestoreRunning)
        {
            TraceLoggingWrite(
                MidiNetworkMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Already suspended. Nothing to do.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingUInt64(sequence, "sequence")
            );

            return S_OK;
        }

        // A restore which hasn't finished stops at its next step, and the suspend runs after it
        m_systemPowerSuspended = true;
        m_systemPowerSuspendSequence = sequence;
        m_systemPowerSuspendRequested = true;
        m_systemPowerRestoreRequested = false;
        m_systemPowerRetryRequested = false;

        auto const generation = ++m_systemPowerSuspendGeneration;

        m_systemPowerWorkChanged.notify_all();

        // Sleep is never held up. Whatever isn't finished by then finishes when the PC wakes,
        // before anything is put back.
        auto const finished = m_systemPowerSuspendDone.wait_for(
            lock,
            std::chrono::milliseconds(SuspendWaitMilliseconds(deadlineMilliseconds)),
            [&]() { return m_systemPowerSuspendDoneGeneration >= generation || m_systemPowerWorkerStopped; });

        TraceLoggingWrite(
            MidiNetworkMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Suspend handled", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt64(sequence, "sequence"),
            TraceLoggingBool(finished, "finished before the deadline")
        );

        return S_OK;
    }

    case MidiSystemPowerEvent_Resumed:
    {
        std::scoped_lock lock{ m_systemPowerLock };

        if (m_systemPowerWorkerStopped)
        {
            return S_FALSE;
        }

        if (m_systemPowerLastResumedSequence.has_value() && m_systemPowerLastResumedSequence.value() == sequence)
        {
            TraceLoggingWrite(
                MidiNetworkMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Resume already handled. Ignoring the repeat.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingUInt64(sequence, "sequence")
            );

            return S_OK;
        }

        m_systemPowerLastResumedSequence = sequence;

        if (!m_systemPowerSuspended)
        {
            // No suspend reached this transport, so the sessions were never ended here. After a
            // short sleep they are still up at the other end too.
            if (sleepDurationTicks != 0 && TicksToMilliseconds(sleepDurationTicks) < SystemPowerShortSleepMilliseconds)
            {
                TraceLoggingWrite(
                    MidiNetworkMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Resumed after a short sleep with no suspend first. Sessions left alone.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingUInt64(sequence, "sequence")
                );

                return S_OK;
            }

            // The remotes have given up on these sessions without a word to us. End them, so
            // their endpoints go, and make them again.
            m_systemPowerSuspended = true;
            m_systemPowerSuspendSequence = sequence;
            m_systemPowerSuspendRequested = true;
            ++m_systemPowerSuspendGeneration;
        }
        else if (m_systemPowerRestoreRequested || m_systemPowerRestoreRunning)
        {
            // already on its way
            return S_OK;
        }

        m_systemPowerRestoreRequested = true;
        m_systemPowerWorkChanged.notify_all();

        return S_OK;
    }

    case MidiSystemPowerEvent_ResumeSettled:
    {
        std::scoped_lock lock{ m_systemPowerLock };

        if (m_systemPowerWorkerStopped)
        {
            return S_FALSE;
        }

        if (m_systemPowerSuspended && !m_systemPowerRestoreRequested && !m_systemPowerRestoreRunning)
        {
            // the Resumed for this suspend never arrived
            m_systemPowerLastResumedSequence = sequence;
            m_systemPowerRestoreRequested = true;
        }
        else
        {
            m_systemPowerRetryRequested = true;
        }

        m_systemPowerWorkChanged.notify_all();

        return S_OK;
    }

    default:
        return S_FALSE;
    }
}
CATCH_RETURN()


HRESULT
CMidi2NetworkMidiEndpointManager::EnsureSystemPowerWorker()
try
{
    std::scoped_lock lock{ m_systemPowerLock };

    RETURN_HR_IF(HRESULT_FROM_WIN32(ERROR_INVALID_STATE), m_systemPowerWorkerStopped);

    if (!m_systemPowerThread.joinable())
    {
        m_systemPowerThread = std::jthread([this](std::stop_token stopToken) { SystemPowerWorker(stopToken); });
    }

    return S_OK;
}
CATCH_RETURN()


void
CMidi2NetworkMidiEndpointManager::StopSystemPowerWorker() noexcept
{
    try
    {
        std::jthread worker{};

        {
            std::scoped_lock lock{ m_systemPowerLock };

            m_systemPowerWorkerStopped = true;
            worker.swap(m_systemPowerThread);
        }

        // a suspend still waiting gives up now
        m_systemPowerSuspendDone.notify_all();

        if (worker.joinable())
        {
            // the condition variable wakes for the stop by itself
            worker.request_stop();

            if (worker.get_id() != std::this_thread::get_id())
            {
                worker.join();
            }
            else
            {
                worker.detach();
            }
        }
    }
    CATCH_LOG();
}


_Use_decl_annotations_
bool
CMidi2NetworkMidiEndpointManager::SystemPowerWorkInterrupted(std::stop_token const& stopToken)
{
    if (stopToken.stop_requested())
    {
        return true;
    }

    std::scoped_lock lock{ m_systemPowerLock };

    return m_systemPowerSuspendRequested;
}


_Use_decl_annotations_
void
CMidi2NetworkMidiEndpointManager::SystemPowerWorker(std::stop_token stopToken) noexcept
{
    try
    {
        winrt::init_apartment();
    }
    CATCH_LOG();

    while (!stopToken.stop_requested())
    {
        // One failed pass must not end the worker. An exception leaving this thread would
        // terminate the service.
        try
        {
            bool suspend{ false };
            bool restore{ false };
            bool retry{ false };
            uint64_t generation{ 0 };

            {
                std::unique_lock lock{ m_systemPowerLock };

                m_systemPowerWorkChanged.wait(lock, stopToken, [&]()
                    {
                        return m_systemPowerSuspendRequested || m_systemPowerRestoreRequested || m_systemPowerRetryRequested;
                    });

                if (stopToken.stop_requested())
                {
                    break;
                }

                // A suspend always goes first, so whatever a restore did is undone before sleep
                if (m_systemPowerSuspendRequested)
                {
                    suspend = true;
                    m_systemPowerSuspendRequested = false;
                    generation = m_systemPowerSuspendGeneration;
                }
                else if (m_systemPowerRestoreRequested)
                {
                    restore = true;
                    m_systemPowerRestoreRequested = false;
                    m_systemPowerRestoreRunning = true;
                }
                else
                {
                    retry = true;
                    m_systemPowerRetryRequested = false;
                }
            }

            if (suspend)
            {
                auto signalDone = wil::scope_exit([&]() noexcept
                    {
                        try
                        {
                            {
                                std::scoped_lock lock{ m_systemPowerLock };
                                m_systemPowerSuspendDoneGeneration = generation;
                            }

                            m_systemPowerSuspendDone.notify_all();
                        }
                        CATCH_LOG();
                    });

                SuspendForSystemPower();
            }
            else if (restore)
            {
                auto clearRunning = wil::scope_exit([&]() noexcept
                    {
                        try
                        {
                            std::scoped_lock lock{ m_systemPowerLock };
                            m_systemPowerRestoreRunning = false;
                        }
                        CATCH_LOG();
                    });

                (void)RestoreAfterSystemPower(stopToken);
            }
            else if (retry)
            {
                RetryAfterSystemPower(stopToken);
            }
        }
        catch (...)
        {
            TraceLoggingWrite(
                MidiNetworkMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Exception handling a system power event. Continuing.", MIDI_TRACE_EVENT_MESSAGE_FIELD)
            );
        }
    }
}


void
CMidi2NetworkMidiEndpointManager::SuspendForSystemPower()
{
    auto& state = TransportState::Current();

    auto const hosts = state.GetHosts();
    auto const clients = state.GetClients();

    // Every remote hears first, so no Bye waits behind another session's teardown. The Bye says
    // Power Down (M2-124 6.16, reason 0x02), and isn't waited on.
    for (auto const& host : hosts)
    {
        if (host == nullptr) continue;

        for (auto const& connection : state.GetAllNetworkConnectionsForHost(host->EntryIdentifier()))
        {
            if (connection != nullptr)
            {
                LOG_IF_FAILED(connection->SendShutdownBye());
            }
        }
    }

    for (auto const& client : clients)
    {
        if (client == nullptr) continue;

        for (auto const& connection : state.GetAllNetworkConnectionsForClient(client->EntryIdentifier()))
        {
            if (connection != nullptr)
            {
                LOG_IF_FAILED(connection->SendShutdownBye());
            }
        }
    }

    uint32_t hostsStopped{ 0 };
    uint32_t clientsDisconnected{ 0 };

    // Stopping a host withdraws its DNS-SD registration, which sends the goodbye, ends its
    // sessions and queues the removal of their endpoints. A host which wasn't running, because it
    // was stopped or waits for its adapter, is left as it is.
    for (auto const& host : hosts)
    {
        if (host == nullptr || !host->HasStarted()) continue;

        auto const alreadyRecorded = std::any_of(
            m_hostsStoppedForSystemPower.begin(),
            m_hostsStoppedForSystemPower.end(),
            [&host](std::weak_ptr<MidiNetworkHost> const& recorded) { return recorded.lock() == host; });

        if (!alreadyRecorded)
        {
            m_hostsStoppedForSystemPower.push_back(host);
        }

        LOG_IF_FAILED(host->Stop());

        hostsStopped++;
    }

    // Only an entry which was live goes back to pending. One the remote had ended, or which had
    // failed, stays as it was, and its client is left alone.
    for (auto const& client : clients)
    {
        if (client == nullptr) continue;

        auto const entryIdentifier = client->EntryIdentifier();

        if (state.MarkClientDefinitionSuspendedForSystemPower(entryIdentifier) != S_OK) continue;

        if (std::find(m_clientsDisconnectedForSystemPower.begin(), m_clientsDisconnectedForSystemPower.end(), entryIdentifier) ==
            m_clientsDisconnectedForSystemPower.end())
        {
            m_clientsDisconnectedForSystemPower.push_back(entryIdentifier);
        }

        // Shut down as this transport's own decision, so nothing marks the entry as ended by the
        // remote. Its endpoint removal is queued for the endpoint worker.
        LOG_IF_FAILED(state.RemoveLiveClient(entryIdentifier));
        LOG_IF_FAILED(client->Shutdown());

        clientsDisconnected++;
    }

    TraceLoggingWrite(
        MidiNetworkMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Sessions ended for sleep", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(hostsStopped, "hosts stopped"),
        TraceLoggingUInt32(clientsDisconnected, "client entries disconnected")
    );
}


_Use_decl_annotations_
bool
CMidi2NetworkMidiEndpointManager::WaitForUsableNetwork(std::stop_token const& stopToken, uint32_t const timeoutMilliseconds)
{
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMilliseconds);

    for (;;)
    {
        if (HasUsableNetwork())
        {
            return true;
        }

        auto const now = std::chrono::steady_clock::now();

        if (now >= deadline)
        {
            return false;
        }

        auto const wakeAt = (std::min)(now + std::chrono::milliseconds(SystemPowerNetworkPollMilliseconds), deadline);

        std::unique_lock lock{ m_systemPowerLock };

        if (m_systemPowerWorkChanged.wait_until(lock, stopToken, wakeAt, [&]() { return m_systemPowerSuspendRequested; }) ||
            stopToken.stop_requested())
        {
            return false;
        }
    }
}


_Use_decl_annotations_
bool
CMidi2NetworkMidiEndpointManager::RestoreAfterSystemPower(std::stop_token const& stopToken)
{
    if (!IsSuspendedForSystemPower())
    {
        // put back already
        return true;
    }

    auto const waitStarted = std::chrono::steady_clock::now();

    auto const networkReady = WaitForUsableNetwork(stopToken, SystemPowerNetworkWaitMilliseconds);

    if (SystemPowerWorkInterrupted(stopToken))
    {
        return false;
    }

    TraceLoggingWrite(
        MidiNetworkMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(networkReady ?
            L"Network available after resume. Starting hosts and clients again." :
            L"No network after resume. Starting hosts and clients again anyway.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - waitStarted).count()), "waited ms")
    );

    auto& state = TransportState::Current();

    // A creator pass already under way when the suspend came can have started a client after the
    // suspend went through them. Its socket is from before the sleep, so it's made again too.
    for (auto const& client : state.GetClients())
    {
        if (client == nullptr) continue;

        auto const entryIdentifier = client->EntryIdentifier();

        if (state.MarkClientDefinitionSuspendedForSystemPower(entryIdentifier) != S_OK) continue;

        LOG_IF_FAILED(state.RemoveLiveClient(entryIdentifier));
        LOG_IF_FAILED(client->Shutdown());
    }

    std::vector<std::shared_ptr<MidiNetworkHost>> hosts{};

    for (auto const& recorded : m_hostsStoppedForSystemPower)
    {
        if (auto host = recorded.lock(); host != nullptr)
        {
            hosts.push_back(host);
        }
    }

    std::vector<std::weak_ptr<MidiNetworkHost>> notStarted{};

    for (auto const& host : hosts)
    {
        if (SystemPowerWorkInterrupted(stopToken))
        {
            return false;
        }

        // started meanwhile, on a socket from before the sleep
        if (host->HasStarted())
        {
            LOG_IF_FAILED(host->Stop());
        }

        // A new socket, bound to the addresses there are now, and advertised again
        auto const startResult = host->Start(stopToken);

        if (SUCCEEDED(startResult))
        {
            continue;
        }

        // Removed while the PC slept. Nothing more to do for it.
        if (startResult == HRESULT_FROM_WIN32(ERROR_INVALID_STATE))
        {
            continue;
        }

        // Its adapter isn't back. The creator worker starts it once the adapter is.
        if (host->IsWaitingForNetworkAdapter())
        {
            continue;
        }

        LOG_IF_FAILED(startResult);

        notStarted.push_back(host);
    }

    {
        std::scoped_lock lock{ m_systemPowerLock };

        if (m_systemPowerSuspendRequested)
        {
            return false;
        }

        m_hostsStoppedForSystemPower = std::move(notStarted);
        m_clientsDisconnectedForSystemPower.clear();

        m_systemPowerSuspended = false;
    }

    // The client entries the suspend left pending are invited now. Each one's endpoint is created
    // once its session opens.
    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());

    // a host waiting for its adapter is looked at again
    RequestNetworkAdapterReconcile();

    TraceLoggingWrite(
        MidiNetworkMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Hosts and clients started again after resume", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(static_cast<uint64_t>(hosts.size()), "hosts"),
        TraceLoggingUInt64(static_cast<uint64_t>(m_hostsStoppedForSystemPower.size()), "hosts still to start")
    );

    return true;
}


_Use_decl_annotations_
void
CMidi2NetworkMidiEndpointManager::RetryAfterSystemPower(std::stop_token const& stopToken)
{
    if (IsSuspendedForSystemPower())
    {
        return;
    }

    std::vector<std::weak_ptr<MidiNetworkHost>> notStarted{};

    for (auto const& recorded : m_hostsStoppedForSystemPower)
    {
        if (SystemPowerWorkInterrupted(stopToken))
        {
            return;
        }

        auto host = recorded.lock();

        if (host == nullptr || host->HasStarted() || host->IsWaitingForNetworkAdapter())
        {
            continue;
        }

        auto const startResult = host->Start(stopToken);

        if (FAILED(startResult) && startResult != HRESULT_FROM_WIN32(ERROR_INVALID_STATE) && !host->IsWaitingForNetworkAdapter())
        {
            LOG_IF_FAILED(startResult);
            notStarted.push_back(host);
        }
    }

    {
        std::scoped_lock lock{ m_systemPowerLock };

        if (!m_systemPowerSuspended && !m_systemPowerSuspendRequested)
        {
            m_hostsStoppedForSystemPower = std::move(notStarted);
        }
    }

    // A client entry which found no network on its first try after resume is tried again now
    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}
