// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once



class CMidi2BluetoothMidiEndpointManager :
    public Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        IMidiEndpointManager,
        IMidiSystemPowerEventSink>

{
public:
    STDMETHOD(Initialize(_In_ IMidiDeviceManager*, _In_ IMidiEndpointProtocolManager*));
    STDMETHOD(Shutdown)();

    // Returns at once. The work is queued for the background worker.
    STDMETHOD(OnSystemPowerEvent)(
        _In_ MidiSystemPowerEvent powerEvent,
        _In_ MidiSystemPowerEventFlags flags,
        _In_ UINT64 sequence,
        _In_ UINT64 sleepDurationTicks,
        _In_ UINT32 deadlineMilliseconds);

    STDMETHOD(InitiateDiscoveryAndNegotiation(_In_ std::wstring const& endpointDeviceInterfaceId));

    // Negotiation calls back into the service, which must never happen on a Bluetooth callback
    // thread, so reconnects queue it for the background worker instead.
    STDMETHOD(QueueDiscoveryAndNegotiation)(_In_ std::wstring const& endpointDeviceInterfaceId);

    STDMETHOD(DeleteEndpoint(_In_ std::wstring deviceInstanceId));

    STDMETHOD(StartAdvertisementWatcher)();
    STDMETHOD(StartGattServiceWatcher)();
    STDMETHOD(StartBackgroundEndpointCreator)();

    bool IsInitialized() const noexcept { return m_initialized; }

    std::vector<MidiBleProtocol::DiscoveredDevice> GetDiscoveredDevices();

    // Both take the 12 hex digit Bluetooth address this transport uses as a device id.
    STDMETHOD(ConnectDevice)(_In_ winrt::hstring const& deviceId);
    STDMETHOD(DisconnectDevice)(_In_ winrt::hstring const& deviceId);

    STDMETHOD(ConnectConfiguredDevices)();

    // Publishes this PC as a BLE MIDI Peripheral and gives it an endpoint, so an app can open it
    // and be ready before a remote Central ever connects.
    STDMETHOD(StartPeripheral)(_In_ MidiBleProtocol::Protocol const protocol);
    STDMETHOD(StopPeripheral)();

    // Re-runs the check which decides whether the Central on the link gets an endpoint. Also
    // called after a user approves or denies one, which is why it is not private.
    void OnPeripheralClientChanged();

    // Lets a customization find an endpoint which already exists, so a rename does not require
    // disconnecting the device.
    winrt::hstring FindMatchingInstantiatedEndpoint(
        _In_ WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& criteria);

    // A rename has to reach the MIDI 1.0 ports as well as the endpoint node, and those are named
    // from the group terminal blocks and the port name table rather than from the endpoint name.
    STDMETHOD(RefreshMidi1PortsForRenamedEndpoint)(
        _In_ winrt::hstring const& endpointDeviceInterfaceId,
        _In_opt_ std::shared_ptr<WindowsMidiServicesPluginConfigurationLib::MidiEndpointCustomProperties> const customProperties);

    STDMETHOD(WakeupBackgroundEndpointCreatorThread)();

    // The link for an already-connected device went down. Windows retries the link itself, so this
    // only records it and wakes the worker; the endpoint is deliberately left in place.
    void OnConnectionDropped(_In_ winrt::hstring const& deviceId);

    // The link came back but would not take the notification subscription again, so the endpoint
    // delivers nothing. Rebuilds the connection, as Disconnect and then Connect would by hand.
    void OnNotificationSubscriptionLost(_In_ winrt::hstring const& deviceId);

    // Publishes the mean outbound wait for this link so the scheduler can send that much earlier.
    void UpdateCalculatedLatency(
        _In_ std::wstring const& endpointDeviceInterfaceId,
        _In_ uint16_t const connectionIntervalUnits);

private:
    // Why an attempt is being queued, which decides how soon it may run and where it goes in line.
    enum class ConnectTrigger
    {
        DeviceHeard,    // an advertisement, so the device is awake right now
        Requested,      // asked for, or newly known to the system
        Retry           // the periodic sweep, with no sign the device is around
    };

    HRESULT CreateParentDevice();

    void OnAdvertisementReceived(
        _In_ bt::Advertisement::BluetoothLEAdvertisementWatcher const& sender,
        _In_ bt::Advertisement::BluetoothLEAdvertisementReceivedEventArgs const& args);

    void OnAdvertisementWatcherStopped(
        _In_ bt::Advertisement::BluetoothLEAdvertisementWatcher const& sender,
        _In_ bt::Advertisement::BluetoothLEAdvertisementWatcherStoppedEventArgs const& args);

    HRESULT OnDeviceWatcherAdded(_In_ enumeration::DeviceWatcher const&, _In_ enumeration::DeviceInformation const& args);
    HRESULT OnDeviceWatcherUpdated(_In_ enumeration::DeviceWatcher const&, _In_ enumeration::DeviceInformationUpdate const& args);
    HRESULT OnDeviceWatcherRemoved(_In_ enumeration::DeviceWatcher const&, _In_ enumeration::DeviceInformationUpdate const& args);

    HRESULT EndpointCreatorWorker(_In_ std::stop_token stopToken);

    // Writing the property calls into the service, so only the background worker does it.
    void WriteCalculatedLatency(
        _In_ std::wstring const& endpointDeviceInterfaceId,
        _In_ uint16_t const connectionIntervalUnits);

    // Copies taken under a lock, because a failed Initialize releases them while a configuration
    // call may already hold this object.
    wil::com_ptr_nothrow<IMidiDeviceManager> DeviceManager();
    wil::com_ptr_nothrow<IMidiEndpointProtocolManager> ProtocolManager();

    // Stops whatever Initialize had started and releases the service pointers, so a transport which
    // failed to start leaves nothing running and nothing in the TransportState static.
    void UndoFailedInitialize() noexcept;

    // Devices which must never be dropped from the discovered table to make room: wanted, being
    // connected, queued, or holding a connection. Taken before the discovery lock, because the
    // two locks are never held together.
    std::set<winrt::hstring> GetDiscoveredDeviceIdsToKeep();

    // Drops what the worker still holds for devices removed from the discovered table.
    void ForgetEvictedDevices(_In_ std::vector<winrt::hstring> const& deviceIds);

    HRESULT ConnectDeviceInternal(_In_ winrt::hstring const& deviceId);
    HRESULT ConnectDeviceCore(_In_ winrt::hstring const& deviceId, _Out_ winrt::hstring& failureDetail, _Out_ uint32_t& errorCode);

    // Connecting runs several GATT calls in sequence, each of which can take seconds against a
    // sleeping device. Shutdown joins this worker, so every stage checks whether to give up.
    bool IsStopping() noexcept { return m_backgroundEndpointCreatorThread.get_stop_token().stop_requested(); }
    HRESULT DisconnectDeviceInternal(_In_ winrt::hstring const& deviceId);
    HRESULT ResolveDeviceNameInternal(_In_ winrt::hstring const& deviceId);

    HRESULT CreateEndpointForConnection(_In_ std::shared_ptr<MidiBleConnection> connection);

    HRESULT ProcessPeripheralClientChange();
    HRESULT RemovePeripheralEndpoint();

    HRESULT CreateEndpoint(
        _In_ std::shared_ptr<MidiBleConnection> connection,
        _In_ std::wstring const& endpointName,
        _In_ std::wstring const& endpointDescription,
        _In_ std::wstring const& instanceId,
        _In_ std::wstring const& uniqueIdentifier);

    bool TryGetDiscoveredDevice(_In_ winrt::hstring const& deviceId, _Out_ MidiBleProtocol::DiscoveredDevice& device);

    // Advertisements and the GATT watcher each know only part of what there is to know about a
    // device, so a new sighting is merged field by field rather than replacing what is held.
    void MergeDiscoveredDevice(_In_ MidiBleProtocol::DiscoveredDevice const& device);
    void RecordConnectResult(
        _In_ winrt::hstring const& deviceId,
        _In_ HRESULT const hr,
        _In_ winrt::hstring const& detail,
        _In_ uint32_t const errorCode);

    void QueueConnectIfWanted(_In_ winrt::hstring const& deviceId, _In_ ConnectTrigger const trigger);
    void QueueNameResolutionIfNeeded(_In_ winrt::hstring const& deviceId);

    // Retries every remembered device which is not connected, so a device that is not advertising
    // is still picked up. Called on a timer by the background worker.
    void QueueWantedConnections();

    // Removes the endpoints of devices which have been offline longer than their retention allows.
    void EnforceOfflineRetention();

    // Runs on the background worker. Does whatever resume work is waiting.
    void ProcessPendingResumeWork();

    // A watcher the radio stopped or aborted across a sleep is built again, since neither one
    // starts again by itself.
    void RestartStoppedWatchers();

    // Asks again for every remembered device whose link is down, without the wait a failed
    // attempt normally adds, and leaves alone every device which is still connected.
    void ReconnectAfterResume();

    // False while the name is still being resolved. An endpoint created in that window would be
    // named after the Bluetooth address, which is meaningless to the user.
    bool IsDeviceNameable(_In_ winrt::hstring const& deviceId);

    bool IsDiscoveredDevice(_In_ winrt::hstring const& deviceId);

    bool DeviceRequiresPairing(_In_ winrt::hstring const& deviceId);
    void ClearRequiresPairing(_In_ winrt::hstring const& deviceId);
    void UpdateDiscoveredDeviceConnectionState(
        _In_ winrt::hstring const& deviceId,
        _In_ bool const isConnected,
        _In_ MidiBleProtocol::Protocol const protocol,
        _In_ winrt::hstring const& endpointDeviceId);

    bt::Advertisement::BluetoothLEAdvertisementWatcher m_advertisementWatcher{ nullptr };
    winrt::event_token m_advertisementReceivedToken{ };
    winrt::event_token m_advertisementStoppedToken{ };

    enumeration::DeviceWatcher m_deviceWatcher{ nullptr };
    winrt::event_token m_deviceWatcherAddedToken;
    winrt::event_token m_deviceWatcherUpdatedToken;
    winrt::event_token m_deviceWatcherRemovedToken;

    // Capped at MIDI_BLE_MAX_DISCOVERED_DEVICES. See GetDiscoveredDeviceIdsToKeep.
    std::map<winrt::hstring, MidiBleProtocol::DiscoveredDevice> m_discoveredDevices;
    wil::srwlock m_discoveredDevicesLock;

    struct CreatedEndpointRecord
    {
        winrt::hstring DeviceId;
        winrt::hstring EndpointDeviceId;
        winrt::hstring DeviceInstanceId;
        winrt::hstring TransportSuppliedEndpointName;
    };

    std::vector<CreatedEndpointRecord> m_createdEndpoints;
    wil::srwlock m_createdEndpointsLock;

    // Releasing the request withdraws the connection interval preference, so one is held per
    // connected device for as long as that connection lasts.
    std::map<winrt::hstring, bt::BluetoothLEPreferredConnectionParametersRequest> m_connectionParameterRequests{ };
    wil::srwlock m_connectionParameterRequestsLock;

    // Written by the background worker through ProcessPeripheralClientChange and by whichever
    // thread a configuration update arrives on through StopPeripheral, so it is not worker-only.
    winrt::hstring m_peripheralClientDeviceId{ };

    // Which Characteristic that Central's endpoint was built for. The same Central moving to the
    // other one needs a new endpoint, but keeps its approval.
    MidiBleProtocol::Protocol m_peripheralClientProtocol{ MidiBleProtocol::Protocol::Unknown };

    // The Central the approval decision was last made about. Separate from the one above because
    // a Central waiting for approval has no endpoint, and re-running the check after a person
    // answers must not look like a different device arriving.
    winrt::hstring m_peripheralEvaluatedClientDeviceId{ };
    uint64_t m_peripheralEvaluatedUmpSubscription{ 0 };
    std::wstring m_peripheralEndpointInstanceId{ };

    // Never held across a callout, so it cannot take part in a lock cycle.
    wil::srwlock m_peripheralClientStateLock;

    bool m_peripheralClientChangePending{ false };
    // Connecting opens a GATT session and creates a device node, so it never runs on a caller's
    // thread or on a watcher callback. The worker drains these instead.
    std::deque<winrt::hstring> m_pendingConnectRequests;

    // Sweep retries wait behind everything else, so a device which is switched off cannot hold up
    // one which is awake.
    std::deque<winrt::hstring> m_pendingRetryRequests;
    std::deque<winrt::hstring> m_pendingDisconnectRequests;
    std::deque<std::wstring> m_pendingNegotiations;

    // Devices whose advertisement carried no name. Resolving one needs an async call, so it
    // cannot happen on the advertisement callback. Bounded by MaxPendingNameResolutions, and the
    // worker takes one per pass.
    std::deque<winrt::hstring> m_pendingNameResolutions;

    // Latest connection interval per endpoint, waiting for the worker to write it.
    std::map<std::wstring, uint16_t> m_pendingLatencyUpdates;

    struct NameResolutionAttempts
    {
        uint32_t Count{ 0 };
        uint64_t LastAttemptTimestamp{ 0 };
        bool GaveUp{ false };
    };

    // An entry exists only for a device in the discovered table, and goes when the device does.
    std::map<winrt::hstring, NameResolutionAttempts> m_nameResolutionAttempts;

    // A device is only offered to the user once it can be identified by name. Set of ids for
    // which that has been given up on, so they are shown by address as a last resort.
    std::set<winrt::hstring> GetDeviceIdsWithUnresolvableNames();

    // Devices the user has asked to be connected. BLE peripherals sleep aggressively, so a
    // single attempt is almost always made against a device that cannot answer. The intent is
    // kept and retried every time the device advertises.
    std::set<winrt::hstring> m_desiredConnections;
    std::map<winrt::hstring, uint64_t> m_lastConnectAttemptTimestamp;

    // Failed attempts in a row, which stretch the gap before the sweep retries a device.
    std::map<winrt::hstring, uint32_t> m_consecutiveConnectFailures;

    // Devices the worker is inside a connect attempt for right now, which is the only way to tell
    // one being worked on from one merely waiting for its next retry.
    std::set<winrt::hstring> m_connectAttemptsInProgress;

    // When each connected device's link went down, so retention can be measured from it. An entry
    // exists only while a connection is present but offline.
    std::map<winrt::hstring, uint64_t> m_connectionDropTimestamp;

    // Work queued by power events for the background worker. Guarded by m_pendingRequestsLock.
    MidiBlePowerEvents::PendingResumeWork m_pendingResumeWork{ };

    wil::srwlock m_pendingRequestsLock;

    // Read on configuration calls as well as the worker
    std::atomic<bool> m_initialized{ false };

    GUID m_transportId{ };
    std::wstring m_parentDeviceId{ };

    // Kept until the destructor after a normal Shutdown, because a Bluetooth callback already
    // running may still be using them. Only a failed Initialize releases them early.
    wil::srwlock m_servicePointersLock;
    wil::com_ptr_nothrow<IMidiDeviceManager> m_midiDeviceManager;
    wil::com_ptr_nothrow<IMidiEndpointProtocolManager> m_midiProtocolManager;

    MidiBleWorkerWakeup m_backgroundEndpointCreatorThreadWakeup;

    // jthread members are declared last so they are destroyed first
    std::jthread m_backgroundEndpointCreatorThread;
};
