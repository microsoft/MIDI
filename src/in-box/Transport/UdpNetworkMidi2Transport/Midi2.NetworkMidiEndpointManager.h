// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

#include "MidiEndpointMatchCriteria.h"
#include "MidiEndpointCustomProperties.h"



class CMidi2NetworkMidiEndpointManager :
    public Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        IMidiEndpointManager,
        IMidiSystemPowerEventSink>

{
public:
    STDMETHOD(Initialize(_In_ IMidiDeviceManager*, _In_ IMidiEndpointProtocolManager*));
    STDMETHOD(Shutdown)();

    // Sleep, hibernate and resume. In Midi2.NetworkMidiEndpointManagerPower.cpp.
    STDMETHOD(OnSystemPowerEvent)(
        _In_ MidiSystemPowerEvent powerEvent,
        _In_ MidiSystemPowerEventFlags flags,
        _In_ UINT64 sequence,
        _In_ UINT64 sleepDurationTicks,
        _In_ UINT32 deadlineMilliseconds) override;

    // True from the moment the PC starts to sleep until its hosts and clients have been put back
    // after it wakes. Nothing new is started meanwhile.
    bool IsSuspendedForSystemPower() const noexcept { return m_systemPowerSuspended.load(); }

    STDMETHOD(InitiateDiscoveryAndNegotiation(_In_ std::wstring const& endpointDeviceInterfaceId));

    // Defers the above to the background worker. Discovery and negotiation call into the
    // service and take service-wide locks, and endpoint creation raises PnP notifications whose
    // callbacks take those same locks. Doing that on the socket receive callback deadlocked the
    // whole receive path, so nothing on that thread may block on the service.
    HRESULT QueueDiscoveryAndNegotiation(_In_ std::wstring const& endpointDeviceInterfaceId);

    // Shutting a connection down joins its two worker threads, so it cannot be done on the
    // socket receive callback without stalling every other datagram behind it.
    HRESULT QueueConnectionShutdown(_In_ std::shared_ptr<MidiNetworkConnection> connection);

    // The host a client entry connects to said it is powering down. Its advertisement is dropped
    // here, so the host announcing itself when it is back counts as advertising again, even if its
    // goodbye was never seen.
    void ForgetAdvertisedHostForClient(_In_ winrt::guid const& clientEntryIdentifier) noexcept;

    // endpoint for a remote client connected to this host
    STDMETHOD(CreateNewHostEndpointToRemoteClient(
        _In_ std::wstring const& configIdentifier,
        _In_ std::wstring const& parentHostDeviceInstanceId,
        _In_ std::wstring const& endpointName,
        _In_ std::wstring const& remoteEndpointProductInstanceId,
        _In_ winrt::Windows::Networking::HostName const& hostName,
        _In_ std::wstring const& networkPort,
        _In_ bool umpOnly,
        _In_ uint8_t const fallbackMidi1PortCount,
        _Out_ std::wstring& createdNewDeviceInstanceId,
        _Out_ std::wstring& createdNewEndpointDeviceInterfaceId
    ));

    // endpoint for this client connected to a remote host
    STDMETHOD(CreateNewClientEndpointToRemoteHost(
        _In_ std::wstring const& configIdentifier,
        _In_ std::wstring const& endpointName,
        _In_ std::wstring const& remoteEndpointProductInstanceId,
        _In_ winrt::Windows::Networking::HostName const& hostName,
        _In_ std::wstring const& networkPort,
        _In_ bool umpOnly,
        _In_ uint8_t const fallbackMidi1PortCount,
        _Out_ std::wstring& createdNewDeviceInstanceId,
        _Out_ std::wstring& createdNewEndpointDeviceInterfaceId
    ));

    STDMETHOD(DeleteEndpoint(_In_ std::wstring deviceInstanceId));

    // The endpoint device id for a live endpoint matching these criteria, or empty. Used when a
    // customization arrives for something already connected, so a rename does not require the
    // connection to be torn down and rebuilt.
    winrt::hstring FindMatchingInstantiatedEndpoint(
        _In_ WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& criteria);

    // Rewrites the fallback group terminal blocks and the MIDI 1.0 port name table for an endpoint
    // which is already up. Both properties are ones the service watches, so writing them is what
    // makes it re-sync the MIDI 1.0 ports: a changed port count or group list takes effect, and a
    // renamed endpoint carries its new name down to its ports, without the connection being torn
    // down.
    //
    // Pass zero for the count to keep whatever the endpoint already spans, which is what a rename
    // wants. The groups are always read again from the entry the endpoint came from. Does nothing
    // for an endpoint with no block, which is how a UMP-only one is told apart, or when nothing it
    // would write has changed, because the write makes the service register the ports again.
    //
    // A caller which is applying a customization has to pass the name, because the endpoint's own
    // name does not reflect a custom name that was only just written. An empty string means the
    // custom name was cleared, so the device's own name is used again.
    HRESULT RefreshMidi1PortsForEndpoint(
        _In_ std::wstring const& endpointDeviceInterfaceId,
        _In_ uint8_t const fallbackMidi1PortCount,
        _In_ std::optional<std::wstring> const& portNameOverride = std::nullopt);

    STDMETHOD(StartRemoteHostWatcher)();
    STDMETHOD(StartBackgroundEndpointCreator)();

    STDMETHOD(StartBackgroundNegotiation)();
    HRESULT StartBackgroundEndpointWorker();

    bool IsInitialized() { return m_initialized; }

    STDMETHOD(WakeupBackgroundEndpointCreatorThread)();
    STDMETHOD(WakeupBackgroundNegotiationThread)();

    // Creating an endpoint takes over a second when several arrive at once, and it used to run
    // on the socket receive callback, so one burst of invitations stalled every datagram behind
    // it. The connection is answered with Invitation Reply: Pending and completed from here.
    HRESULT QueueHostEndpointCreation(
        _In_ std::shared_ptr<MidiNetworkHostConnection> connection,
        _In_ std::wstring const& clientUmpEndpointName,
        _In_ std::wstring const& clientProductInstanceId);

    // The same for a remote host which accepted our invitation.
    HRESULT QueueClientEndpointCreation(
        _In_ std::shared_ptr<MidiNetworkClientConnection> connection,
        _In_ std::wstring const& remoteHostUmpEndpointName,
        _In_ std::wstring const& remoteHostProductInstanceId);

    // Removing an endpoint blocks on the service, so a session's endpoint is removed by the
    // endpoint worker. Runs inline only on that worker, or once it has stopped.
    HRESULT RemoveEndpointForSession(_In_ std::wstring const& deviceInstanceId);

    // Created once per host and kept for the lifetime of the transport. There is deliberately no
    // matching delete: deactivating it leaves the instance id behind, which blocks activation and
    // leaves the host unable to build endpoints.
    HRESULT CreateParentDeviceForHost(
        _In_ winrt::hstring const& name,
        _In_ winrt::hstring const& id,
        _Inout_ std::wstring& createdNewDeviceInstanceId);

    // A host's DNS-SD registration, for the repeated announcements in midi_dnssd_announcer.h.
    // The label is the one actually on the network, and a host limited to one adapter passes it
    // so the repeats stay on that adapter. Withdraw it before the registration is.
    void OnHostRegistered(_In_ std::wstring_view const serviceInstanceLabel, _In_ winrt::guid const& networkAdapterId);
    void OnHostRegistrationEnding(_In_ std::wstring_view const serviceInstanceLabel) noexcept;

    // A host's adapter setting changed. The creator worker moves it on its next pass.
    void RequestNetworkAdapterReconcile() noexcept;


private:
    // Moves each host limited to an adapter onto it, onto every adapter, or into waiting, to
    // match the adapters there are now. Only EndpointCreatorWorker calls this.
    void ReconcileHostNetworkAdapters();

    // Set by an adapter gaining or losing an address, and by a changed adapter setting
    std::atomic<bool> m_networkAdapterReconcileRequested{ false };
    ::WindowsMidiServicesInternal::MidiNetworkChangeMonitor m_networkChangeMonitor;

    // Only EndpointCreatorWorker may call this, so two callers can't build the same client.
    // hostNameOrIPAddress is one of the remote's remoteAddressCount addresses.
    HRESULT StartNewClient(
        _In_ MidiNetworkClientDefinition const& clientDefinition,
        _In_ winrt::hstring const& hostNameOrIPAddress,
        _In_ uint16_t const hostPort,
        _In_ uint32_t const remoteAddressCount);

    // The two halves of each EndpointCreatorWorker pass
    void StartPendingHosts(_In_ std::stop_token const& stopToken);
    void StartPendingClients(_In_ std::stop_token const& stopToken);

    // Stops what Initialize starts. Used by Shutdown, and by Initialize when it fails part way.
    // False when the negotiation thread had to be abandoned and may still use service objects.
    bool StopBackgroundWork() noexcept;

    // Starts the search for advertised hosts while a client entry finds its host by mDNS, and
    // stops it once none does. Only EndpointCreatorWorker calls this.
    void UpdateRemoteHostWatcher();

    // Where a client definition should connect: the addresses of the advertised host it matches,
    // or of its direct target, in the order to try them. False when there is nowhere to connect yet.
    bool TryResolveClientTarget(
        _In_ MidiNetworkClientDefinition const& definition,
        _In_ std::stop_token const& stopToken,
        _Out_ std::vector<std::wstring>& addresses,
        _Out_ uint16_t& port);

    STDMETHOD(CreateNewEndpoint(
        _In_ MidiNetworkConnectionRole thisServiceRole,
        _In_ std::wstring const& configIdentifier,
        _In_ std::wstring const& parentId,
        _In_ std::wstring const& endpointName,
        _In_ std::wstring const& remoteEndpointProductInstanceId,
        _In_ winrt::Windows::Networking::HostName const& hostName,
        _In_ std::wstring const& networkPort,
        _In_ bool umpOnly,
        _In_ uint8_t const fallbackMidi1PortCount,
        _Out_ std::wstring& createdNewDeviceInstanceId,
        _Out_ std::wstring& createdNewEndpointDeviceInterfaceId
    ));

    // The name and description the user chose for an endpoint, and the cached customization to
    // write once it exists. A customization matched by the remote's identity wins over the name
    // on the configured entry.
    std::shared_ptr<WindowsMidiServicesPluginConfigurationLib::MidiEndpointCustomProperties> ResolveEndpointCustomization(
        _In_ MidiNetworkConnectionRole const thisServiceRole,
        _In_ std::wstring const& configIdentifier,
        _In_ WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& matchCriteria,
        _Out_ std::wstring& customName,
        _Out_ std::wstring& customDescription);

    // A remote has one session with this PC in one direction, per host here or per remote host.
    // True when a session which is up already covers what thisServiceRole is about to create:
    // - ConnectedInOtherRole: this remote has an endpoint here in the other role. Spec section 12
    //   has a device which is both a host and a client use one identity in both roles, so the
    //   devices it connects to can tell. The same remote on two of this PC's hosts is not this
    //   case: each host is an endpoint of its own.
    // - AlreadyConnected: an endpoint with this instance id is up. A host here: the remote is
    //   already connected to this host. A client here: this PC is already connected to that
    //   remote host through another client entry.
    // blockingEntryIdentifier is the host or client entry the session which is up belongs to.
    bool FindBlockingSession(
        _In_ MidiNetworkConnectionRole const thisServiceRole,
        _In_ std::wstring const& instanceId,
        _In_ std::wstring const& remoteEndpointName,
        _In_ std::wstring const& remoteProductInstanceId,
        _Out_ MidiNetworkSessionRefusalReason& reason,
        _Out_ winrt::guid& blockingEntryIdentifier);

    // Records why a session was declined, so Network MIDI Setup can say so: on the client entry,
    // which then waits for the other session to end, or in the host's list of recent refusals
    void RecordSessionRefusal(
        _In_ MidiNetworkConnectionRole const thisServiceRole,
        _In_ std::wstring const& configIdentifier,
        _In_ MidiNetworkSessionRefusalReason const reason,
        _In_ winrt::guid const& blockingEntryIdentifier,
        _In_ std::wstring const& remoteEndpointName,
        _In_ std::wstring const& remoteProductInstanceId,
        _In_ winrt::Windows::Networking::HostName const& remoteHostName) noexcept;

    // A client entry waiting for another session with its remote host is skipped until that
    // session has ended. True while it still has to wait.
    bool IsClientDefinitionStillWaiting(_In_ MidiNetworkClientDefinition const& definition);

    // The groups an endpoint gets MIDI 1.0 ports for when the remote declares no function blocks,
    // read from the stored definitions so a later change to them reaches it. A remote client of a
    // host uses its own list when it has one, and the host's otherwise. Empty means the count.
    internal::MidiNetworkMidi1PortGroupList ResolveFallbackMidi1PortGroups(
        _In_ MidiNetworkConnectionRole const thisServiceRole,
        _In_ std::wstring const& configIdentifier,
        _In_ std::wstring const& remoteEndpointName,
        _In_ std::wstring const& remoteEndpointProductInstanceId);

    // Shared by endpoint creation and the live refresh, so both produce the same blocks. The two
    // buffers are owned by the caller because the property entries point into them and must stay
    // valid until the device manager call returns. A non-empty group list is used instead of the
    // count.
    HRESULT BuildFallbackMidi1PortProperties(
        _In_ std::wstring const& portName,
        _In_ uint8_t const fallbackMidi1PortCount,
        _In_ internal::MidiNetworkMidi1PortGroupList const& fallbackMidi1PortGroups,
        _Inout_ std::vector<std::byte>& groupTerminalBlockData,
        _Inout_ WindowsMidiServicesNamingLib::MidiEndpointNameTable& nameTable,
        _Inout_ std::vector<DEVPROPERTY>& properties);

    ::WindowsMidiServicesInternal::MidiDnssdBrowser m_browser;

    // The search sends mDNS queries and takes in whatever any device on the network answers, so it
    // runs only while something needs it. The lock orders starting and stopping it with shutdown,
    // and its callbacks never take it.
    wil::critical_section m_remoteHostWatcherLock;
    bool m_remoteHostWatcherAllowed{ false };

    ::WindowsMidiServicesInternal::MidiDnssdFollowUpAnnouncer m_dnssdAnnouncer;

    void OnAdvertisedHostAdded(_In_ ::WindowsMidiServicesInternal::MidiDnssdService const& service);
    void OnAdvertisedHostUpdated(_In_ ::WindowsMidiServicesInternal::MidiDnssdService const& service);
    void OnAdvertisedHostRemoved(_In_ std::wstring const& fullName, _In_ std::wstring const& deviceId);

    // Keyed by the same id Windows.Devices.Enumeration used, because configuration files store
    // it as the client match id.
    mutable wil::srwlock m_advertisedHostsLock;
    std::map<std::wstring, ::WindowsMidiServicesInternal::MidiDnssdService> m_foundAdvertisedHosts;

    // A host's virtual parent is created once and lives for the lifetime of the transport, so the
    // id activation handed back is remembered here rather than rebuilt. It is keyed on service
    // instance name because that is what the parent is named after, and a host which is stopped,
    // or removed and created again under the same name, has to be given the same parent back.
    mutable wil::srwlock m_hostParentDeviceIdsLock;
    std::map<std::wstring, std::wstring> m_hostParentDeviceIds;

    // What each live endpoint was created from, so a customization arriving later can be matched
    // back to it. The remote's identity is not otherwise recoverable from an endpoint id.
    struct CreatedEndpointRecord
    {
        winrt::hstring EndpointDeviceId;
        winrt::hstring DeviceInstanceId;
        winrt::hstring TransportSuppliedEndpointName;
        winrt::hstring ProductInstanceId;

        // Groups the fallback block spans, so a refresh can keep the width without reading the
        // block back out of the device store. Zero means the endpoint was built UMP-only and has
        // no MIDI 1.0 ports to rebuild.
        uint8_t FallbackMidi1PortCount{ 0 };

        // Which end of the session this PC is. A remote may connect to more than one host here,
        // but not be a host and a client of this PC at the same time.
        MidiNetworkConnectionRole Role{ MidiNetworkConnectionRole::ConnectionWindowsIsClient };

        // The client or host entry the endpoint came from, so a refresh can find the groups that
        // entry has now
        std::wstring ConfigIdentifier{};

        // The groups the blocks were built from, so a refresh which would write the same thing
        // again can be skipped. Writing the blocks makes the service register every MIDI 1.0 port
        // again, and that drops what a MIDI 1.0 app has open on them.
        internal::MidiNetworkMidi1PortGroupList FallbackMidi1PortGroups{};
    };

    wil::critical_section m_createdEndpointsLock;
    std::vector<CreatedEndpointRecord> m_createdEndpoints;

    std::atomic<bool> m_initialized{ false };

    GUID m_transportId{ };
    std::wstring m_clientParentDeviceInstanceId{};

    HRESULT CreateParentDeviceForClients();

    wil::com_ptr_nothrow<IMidiDeviceManager> m_midiDeviceManager;

    // Writes each endpoint's measured latency. Runs on the endpoint worker, the same thread which
    // removes endpoints, so a refresh can't write back an entry that a removal has just cleared.
    void RefreshCalculatedLatencyProperties();

    // Last calculated latency written per endpoint, so the timer-driven refresh only writes on a
    // meaningful change. One millisecond at the 10 MHz clock the platform reports.
    wil::critical_section m_lastWrittenLatencyTicksLock;
    std::map<std::wstring, uint64_t> m_lastWrittenLatencyTicks;
    uint64_t m_latencyWriteThresholdTicks{ ::WindowsMidiServicesInternal::GetMidiTimestampFrequency() / 1000 };
    wil::com_ptr_nothrow<IMidiEndpointProtocolManager> m_midiProtocolManager;


    wil::slim_event_manual_reset m_backgroundEndpointCreatorThreadWakeup;
    HRESULT EndpointCreatorWorker(_In_ std::stop_token stopToken);

    wil::critical_section m_pendingNegotiationsLock;
    std::vector<std::wstring> m_pendingNegotiations;

    // Negotiation calls into the service and can block there indefinitely, so it gets its own
    // thread. On the endpoint creator thread a wedged negotiation stopped every configured
    // client from connecting.
    wil::slim_event_manual_reset m_backgroundNegotiationThreadWakeup;

    // Set by the worker as it leaves. Shutdown waits on this rather than joining the thread,
    // because a negotiation blocked in the service would otherwise hold up service stop.
    wil::slim_event_manual_reset m_negotiationThreadExitedEvent;

    HRESULT NegotiationWorker(_In_ std::stop_token stopToken);

    // One worker creates and removes the endpoints for sessions, and shuts down released
    // connections. An endpoint's instance id comes from the remote's identity, so a remote which
    // leaves and comes straight back asks for an id that can still be queued for removal. One
    // queue is what lets that removal run first. Otherwise creations run first, so a device
    // leaving never holds up an unrelated device arriving.
    enum class EndpointWorkKind
    {
        CreateHostEndpoint,
        CreateClientEndpoint,
        RemoveEndpoint,
        ShutdownConnection,
    };

    struct EndpointWorkItem
    {
        EndpointWorkKind Kind{ EndpointWorkKind::RemoveEndpoint };

        // not used by RemoveEndpoint
        std::shared_ptr<MidiNetworkConnection> Connection{ nullptr };

        // the remote's identity, for a creation
        std::wstring RemoteEndpointName{ };
        std::wstring RemoteProductInstanceId{ };

        // The id being removed, or the id a creation will be given
        std::wstring DeviceInstanceId{ };

        // Time to Invitation Reply: Accepted is queue wait plus activation, and only the
        // measurement tells us which of the two to attack.
        std::chrono::steady_clock::time_point QueuedAt{ std::chrono::steady_clock::now() };
    };

    HRESULT QueueEndpointWork(_In_ EndpointWorkItem item);
    bool TryTakeNextEndpointWork(_Out_ EndpointWorkItem& item);
    void RunEndpointWork(_In_ EndpointWorkItem const& item, _In_ bool const workerStopping);
    HRESULT EndpointWorker(_In_ std::stop_token stopToken);

    wil::critical_section m_endpointWorkLock;
    std::vector<EndpointWorkItem> m_endpointWork;

    // Guarded by m_endpointWorkLock. Cleared as the worker exits, after which callers do their
    // own removals and shutdowns, because nothing would take them from the queue.
    bool m_endpointWorkerAcceptingWork{ false };

    std::atomic<DWORD> m_endpointWorkerThreadId{ 0 };
    wil::slim_event_manual_reset m_endpointWorkerWakeup;

    // Sleep and resume. midisrv calls OnSystemPowerEvent on its own threads and waits only a short
    // time on a suspend, so the work is done by m_systemPowerThread, one request at a time.
    void SystemPowerWorker(_In_ std::stop_token stopToken) noexcept;
    HRESULT EnsureSystemPowerWorker();
    void StopSystemPowerWorker() noexcept;

    // Says goodbye on every session, stops every host and client, and leaves each client entry
    // which was connected pending, so it is invited again on resume
    void SuspendForSystemPower();

    // Waits for a network, then starts again the hosts the suspend stopped and lets the creator
    // worker invite the client entries again. False when a new suspend or a stop cut it short.
    bool RestoreAfterSystemPower(_In_ std::stop_token const& stopToken);

    // Starts any host the restore could not start
    void RetryAfterSystemPower(_In_ std::stop_token const& stopToken);

    // Waits up to the time given for an adapter with an address other devices can reach. False
    // when it gave up, or a new suspend or a stop came first.
    bool WaitForUsableNetwork(_In_ std::stop_token const& stopToken, _In_ uint32_t const timeoutMilliseconds);

    // True when a suspend arrived after the work in hand was taken, or the worker is stopping
    bool SystemPowerWorkInterrupted(_In_ std::stop_token const& stopToken);

    std::atomic<bool> m_systemPowerSuspended{ false };

    // Everything below is guarded by m_systemPowerLock
    std::mutex m_systemPowerLock;
    std::condition_variable_any m_systemPowerWorkChanged;
    std::condition_variable m_systemPowerSuspendDone;
    bool m_systemPowerWorkerStopped{ false };
    bool m_systemPowerSuspendRequested{ false };
    bool m_systemPowerRestoreRequested{ false };
    bool m_systemPowerRestoreRunning{ false };
    bool m_systemPowerRetryRequested{ false };
    uint64_t m_systemPowerSuspendGeneration{ 0 };
    uint64_t m_systemPowerSuspendDoneGeneration{ 0 };
    uint64_t m_systemPowerSuspendSequence{ 0 };
    std::optional<uint64_t> m_systemPowerLastResumedSequence{ };

    // Only the power worker reads or writes these
    std::vector<std::weak_ptr<MidiNetworkHost>> m_hostsStoppedForSystemPower;
    std::vector<winrt::guid> m_clientsDisconnectedForSystemPower;

    // Must remain the last members. Members are destroyed in reverse declaration order, so this
    // guarantees the workers are joined before the wakeup events they wait on are destroyed.
    std::jthread m_backgroundEndpointCreatorThread;
    std::jthread m_backgroundNegotiationThread;
    std::jthread m_endpointWorkerThread;
    std::jthread m_systemPowerThread;

};
