// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// Sleep, hibernate and resume.
//
// A connection can't survive the PC sleeping: the remote stops hearing clock sync and ends it, and
// the sockets and the DNS-SD registration may not work after the PC wakes on another network.
// Left alone, every endpoint stays listed after resume while it can carry nothing, and an app
// which opens one straight away fails.
//
// So on suspend every host and client node is stopped. That says goodbye (BY) to each remote,
// withdraws each host's advertisement, and removes each connection's endpoint. A client entry
// which was connected goes back to pending. On resume, once there is a network, the worker starts
// the hosts again on new sockets and invites the client entries again. Endpoints come back only as
// connections are made, so none is listed which can't carry data.
//
// An endpoint the customer chose to keep while its remote is away is the exception. It stays, as
// it does whenever its remote leaves, and its connection is handed back to it on resume.
// ============================================================================

#include "pch.h"

namespace
{
    // The longest a resume waits for an address before it starts the hosts anyway
    constexpr uint32_t SystemPowerNetworkWaitMilliseconds{ 30000 };
    constexpr uint32_t SystemPowerNetworkPollMilliseconds{ 250 };

    // A resume with no suspend before it, after a sleep shorter than this, leaves the connections
    // alone. Clock sync is missed several times before either end gives up, so they are still up.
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
            for (auto const& adapter : WindowsMidiServicesInternal::GetMidiNetworkAdapters())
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
CMidi2RtpMidiEndpointManager::OnSystemPowerEvent(
    MidiSystemPowerEvent powerEvent,
    MidiSystemPowerEventFlags flags,
    UINT64 sequence,
    UINT64 sleepDurationTicks,
    UINT32 deadlineMilliseconds)
{
    try
    {
        TraceLoggingWrite(
            MidiRtpMidiTransportTelemetryProvider::Provider(),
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

        if (!m_initialized.load())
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
                return S_OK;
            }

            // A restore which hasn't finished stops at its next step, and the suspend runs after it
            m_systemPowerSuspended = true;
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
                MidiRtpMidiTransportTelemetryProvider::Provider(),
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
                // a repeat
                return S_OK;
            }

            m_systemPowerLastResumedSequence = sequence;

            if (!m_systemPowerSuspended)
            {
                // No suspend reached this transport, so the connections were never ended here.
                // After a short sleep they are still up at the other end too.
                if (sleepDurationTicks != 0 && TicksToMilliseconds(sleepDurationTicks) < SystemPowerShortSleepMilliseconds)
                {
                    TraceLoggingWrite(
                        MidiRtpMidiTransportTelemetryProvider::Provider(),
                        MIDI_TRACE_EVENT_INFO,
                        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                        TraceLoggingPointer(this, "this"),
                        TraceLoggingWideString(L"Resumed after a short sleep with no suspend first. Connections left alone.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                        TraceLoggingUInt64(sequence, "sequence")
                    );

                    return S_OK;
                }

                // The remotes have given up on these connections without a word to us. End them,
                // so their endpoints go, and make them again.
                m_systemPowerSuspended = true;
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
    CATCH_RETURN();
}


HRESULT
CMidi2RtpMidiEndpointManager::EnsureSystemPowerWorker()
{
    try
    {
        std::scoped_lock lock{ m_systemPowerLock };

        RETURN_HR_IF(HRESULT_FROM_WIN32(ERROR_INVALID_STATE), m_systemPowerWorkerStopped);

        if (!m_systemPowerThread.joinable())
        {
            m_systemPowerThread = std::jthread([this](std::stop_token stopToken) { SystemPowerWorker(stopToken); });
            SetThreadDescription(m_systemPowerThread.native_handle(), L"rtpMIDI system power worker");
        }

        return S_OK;
    }
    CATCH_RETURN();
}


void
CMidi2RtpMidiEndpointManager::StopSystemPowerWorker() noexcept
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
CMidi2RtpMidiEndpointManager::SystemPowerWorkInterrupted(std::stop_token const& stopToken)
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
CMidi2RtpMidiEndpointManager::SystemPowerWorker(std::stop_token stopToken) noexcept
{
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

                StopNodesForSystemPower();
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
                RetryAfterSystemPower();
            }
        }
        catch (...)
        {
            TraceLoggingWrite(
                MidiRtpMidiTransportTelemetryProvider::Provider(),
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
CMidi2RtpMidiEndpointManager::StopNodesForSystemPower()
{
    std::vector<std::shared_ptr<RtpMidiNode>> nodes;
    uint32_t hostsStopped{ 0 };
    uint32_t clientsDisconnected{ 0 };

    {
        auto lock = m_runtimeLock.lock_exclusive();

        for (auto& entry : m_hosts)
        {
            auto& runtime = entry.second;

            if (runtime.Node != nullptr)
            {
                nodes.push_back(std::move(runtime.Node));
                runtime.Node = nullptr;
                hostsStopped++;
            }

            // started again as soon as the worker may
            runtime.NextAttemptTick = 0;
        }

        for (auto& entry : m_clients)
        {
            auto& runtime = entry.second;

            if (runtime.Node != nullptr)
            {
                nodes.push_back(std::move(runtime.Node));
                runtime.Node = nullptr;
            }

            // The node's own report of its invitation ending is ignored once it is no longer the
            // entry's node, so the entry is set here. One which was connected, or was inviting, is
            // invited again. One which failed or was disconnected here keeps its state.
            if (runtime.State == ClientEntryState::Live || runtime.InvitationOutstanding)
            {
                if (runtime.State == ClientEntryState::Live)
                {
                    clientsDisconnected++;

                    if (std::find_if(m_clientsDisconnectedForSystemPower.begin(), m_clientsDisconnectedForSystemPower.end(),
                        [&entry](GUID const& id) { return IsEqualGUID(id, entry.first); }) == m_clientsDisconnectedForSystemPower.end())
                    {
                        m_clientsDisconnectedForSystemPower.push_back(entry.first);
                    }
                }

                runtime.State = ClientEntryState::Pending;
                runtime.InvitationOutstanding = false;
                runtime.NextAttemptTick = 0;
                runtime.LastError = S_OK;
            }
        }
    }

    // Each says goodbye to every remote first, then withdraws its advertisement, which sends the
    // DNS-SD goodbye. Every connection reported up is reported down, which removes its endpoint.
    for (auto const& node : nodes)
    {
        try
        {
            if (node->IsAdvertised()) m_announcer.RemoveRegistration(node->AdvertisedLabel());
        }
        CATCH_LOG();

        node->Stop();
    }

    // the endpoint removals the stops queued
    WakeWorker();

    TraceLoggingWrite(
        MidiRtpMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Connections ended for sleep", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(hostsStopped, "hosts stopped"),
        TraceLoggingUInt32(clientsDisconnected, "client entries disconnected"),
        TraceLoggingUInt64(static_cast<uint64_t>(nodes.size()), "nodes stopped")
    );
}


_Use_decl_annotations_
bool
CMidi2RtpMidiEndpointManager::WaitForUsableNetwork(std::stop_token const& stopToken, uint32_t const timeoutMilliseconds)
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
CMidi2RtpMidiEndpointManager::RestoreAfterSystemPower(std::stop_token const& stopToken)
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
        MidiRtpMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(networkReady ?
            L"Network available after resume. Starting hosts and clients again." :
            L"No network after resume. Starting hosts and clients again anyway.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - waitStarted).count()), "waited ms")
    );

    // A worker pass already under way when the suspend came can have started a node after the
    // suspend went through them. Its sockets are from before the sleep, so it's made again too.
    StopNodesForSystemPower();

    {
        std::scoped_lock lock{ m_systemPowerLock };

        if (m_systemPowerSuspendRequested)
        {
            return false;
        }

        m_systemPowerSuspended = false;
    }

    // The adapters may not be the ones there were before the sleep
    m_networkAdaptersChanged = true;

    // The worker starts the hosts on new sockets, advertises them again, and invites the client
    // entries the suspend left pending. Each one's endpoint is made once its connection is.
    WakeWorker();

    return true;
}


void
CMidi2RtpMidiEndpointManager::RetryAfterSystemPower()
{
    if (IsSuspendedForSystemPower())
    {
        return;
    }

    {
        auto lock = m_runtimeLock.lock_exclusive();

        for (auto& entry : m_hosts)
        {
            if (entry.second.Node == nullptr) entry.second.NextAttemptTick = 0;
        }

        // only the entries the suspend took down, so a remote which refused this PC isn't asked sooner
        for (auto const& id : m_clientsDisconnectedForSystemPower)
        {
            auto const it = m_clients.find(id);

            if (it != m_clients.end() && it->second.State != ClientEntryState::Live && !it->second.InvitationOutstanding)
            {
                it->second.NextAttemptTick = 0;
            }
        }

        m_clientsDisconnectedForSystemPower.clear();
    }

    WakeWorker();
}
