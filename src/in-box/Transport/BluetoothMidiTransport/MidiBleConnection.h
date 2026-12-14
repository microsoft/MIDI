// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

// The peripheral role needs the same translation, queuing, timestamping, and callback plumbing
// as the central role, and differs only in how bytes leave and arrive. Those points are supplied
// by the peripheral rather than duplicating the pipeline.
struct MidiBlePeripheralLink
{
    std::function<HRESULT(std::vector<uint8_t> const&)> WritePacket{ nullptr };
    std::function<size_t()> MaxAttPayloadByteCount{ nullptr };
    std::function<bool()> IsConnected{ nullptr };
};

// Owns the GATT session for one BLE MIDI device, translates between the wire format of the
// selected Characteristic and UMP, and carries messages to and from the service.
class MidiBleConnection : public std::enable_shared_from_this<MidiBleConnection>
{
public:
    HRESULT Initialize(
        _In_ winrt::hstring const& deviceId,
        _In_ winrt::hstring const& deviceName,
        _In_ MidiBleProtocol::Protocol const protocol,
        _In_ bt::BluetoothLEDevice const& device,
        _In_ gatt::GattDeviceService const& service,
        _In_ gatt::GattCharacteristic const& characteristic,
        _In_ gatt::GattSession const& session);

    HRESULT InitializeAsPeripheral(
        _In_ winrt::hstring const& deviceId,
        _In_ winrt::hstring const& deviceName,
        _In_ MidiBleProtocol::Protocol const protocol,
        _In_ MidiBlePeripheralLink const& link);

    // the bytes a remote Central wrote to our Characteristic
    void ProcessIncomingPacket(_In_reads_bytes_(byteCount) uint8_t const* const bytes, _In_ size_t const byteCount);

    HRESULT Start();

    // Stops everything at once and returns without waiting: sends are refused, the queue is
    // dropped, the callback is released, and the writer's in-flight Bluetooth wait gives up within
    // a poll slice. Lets the endpoint go away before the slower teardown in Shutdown.
    void BeginShutdown() noexcept;

    HRESULT Shutdown();

    HRESULT ConnectMidiCallback(_In_ IMidiCallback* callback, _In_ LONGLONG context);
    HRESULT DisconnectMidiCallback();

    // The service can connect a new endpoint before the one it replaces shuts down
    HRESULT DisconnectMidiCallbackIfCurrent(_In_ IMidiCallback* callback);

    HRESULT QueueMidiMessagesToSendToDevice(
        _In_reads_bytes_(byteCount) void const* const data,
        _In_ uint32_t const byteCount);

    // the 12 hex digit Bluetooth address, which is how discovery, the config commands and this
    // table all refer to a device
    winrt::hstring DeviceId() const noexcept { return m_deviceId; }
    winrt::hstring DeviceName() const noexcept { return m_deviceName; }
    MidiBleProtocol::Protocol Protocol() const noexcept { return m_protocol; }

    MidiBleProtocol::NativeDataFormat NativeDataFormat() const noexcept
    {
        return m_protocol == MidiBleProtocol::Protocol::Midi2Ump ?
            MidiBleProtocol::NativeDataFormat::UniversalMidiPacket :
            MidiBleProtocol::NativeDataFormat::TimestampedMidi1ByteStream;
    }

    std::wstring EndpointDeviceInterfaceId() const;
    void SetEndpointDeviceInterfaceId(_In_ std::wstring const& endpointDeviceInterfaceId);

    std::wstring EndpointDeviceInstanceId() const;
    void SetEndpointDeviceInstanceId(_In_ std::wstring const& endpointDeviceInstanceId);

    // Nothing else can observe whether data is actually moving: an app sees only its own side,
    // and a BLE write without response is never acknowledged.
    uint64_t MessagesReceived() const noexcept { return m_messagesReceived.load(); }
    uint64_t MessagesSent() const noexcept { return m_messagesSent.load(); }
    uint64_t PacketsReceived() const noexcept { return m_packetsReceived.load(); }
    uint64_t PacketsSent() const noexcept { return m_packetsSent.load(); }

    // Set when the device refused an operation until the link is authenticated.
    bool RequiresPairing() const noexcept { return m_requiresPairing.load(); }
    int32_t LastSendErrorHresult() const noexcept { return m_lastSendErrorHresult.load(); }

    // Published from the receive path because the correlator itself is only touched there.
    MidiBleProtocol::TimestampSource IncomingTimestampSource() const noexcept
    {
        return static_cast<MidiBleProtocol::TimestampSource>(m_incomingTimestampSource.load());
    }

    // The delay incoming smoothing is adding right now. Zero when the device isn't smoothed.
    double IncomingSmoothingDelayMilliseconds() const noexcept;

    bool IsDeviceConnected() const;
    bool IsPeripheral() const noexcept { return m_isPeripheral; }

    // Bonding discards a subscription made on an unencrypted link, and the connection stays up
    // and silent, so it has to be renewed from outside when the device becomes paired.
    HRESULT RefreshNotificationSubscription();

    // The interval the link actually negotiated, in units of 1.25 ms. Zero when unknown.
    uint16_t ConnectionIntervalUnits() const noexcept { return m_connectionIntervalUnits.load(); }
    void RefreshConnectionParameters();
    void WriteCalculatedLatencyProperty();

    // As a Peripheral, the remote Central chooses the interval and the peripheral reports it here
    void SetConnectionIntervalUnits(_In_ uint16_t const intervalUnits) noexcept;

    // After the system resumes. The mapping from the device's clock to this PC's is rebuilt from
    // the next packet, because nothing compared the two while the PC slept.
    void ResynchronizeIncomingClock() noexcept;

    // After the system resumes. A link which is still down is asked for again, so Windows goes
    // back to reconnecting it. Does nothing while the link is up.
    void RequestLinkAfterResume() noexcept;

private:
    void OnCharacteristicValueChanged(_In_ gatt::GattCharacteristic const& sender, _In_ gatt::GattValueChangedEventArgs const& args);
    void OnDeviceConnectionStatusChanged(_In_ bt::BluetoothLEDevice const& sender, _In_ foundation::IInspectable const& args);
    void OnSessionStatusChanged(_In_ gatt::GattSessionStatusChangedEventArgs const& args);

    HRESULT SubscribeToNotifications(_In_ uint32_t const timeoutMilliseconds);
    void ResetTranslationState();

    // A GATT call must not block a Bluetooth callback, so the writer thread does the renewal.
    void RequestSubscriptionRenewal(_In_ bool const followsReconnect);
    void RenewNotificationSubscription();

    void ProcessIncomingMidi1Packet(_In_reads_bytes_(byteCount) uint8_t const* const bytes, _In_ size_t const byteCount);
    void ProcessIncomingUmpPayload(_In_reads_bytes_(byteCount) uint8_t const* const bytes, _In_ size_t const byteCount);

    // TEMPORARY, see the definition.
    void UpdateJrStateFromEndpointStreamConfigurationNotifications(
        _In_reads_(wordCount) uint32_t const* const words,
        _In_ size_t const wordCount);

    // Peripheral role, UMP: answers the remote Central's Endpoint Discovery and Stream
    // Configuration Request, which nothing above the transport can. Called with m_incomingLock held.
    void AnswerPeripheralStreamRequests(_Inout_ std::vector<uint32_t>& words);
    void QueueRawUmpPackets(_In_ std::vector<uint32_t> const& words);

    void UpdateUmpIncomingTimestampSource(_In_ uint64_t const localArrivalTimestamp);

    HRESULT SendUmpWordsToCallback(
        _In_reads_(wordCount) uint32_t const* const words,
        _In_ size_t const wordCount,
        _In_ uint64_t const timestamp);

    // Incoming smoothing. Messages being smoothed wait in the release queue until their release
    // time, and the release thread hands them to the service. Called with m_incomingLock held.
    //
    // The sender clock smoothing is built on: the BLE MIDI 1.0 timestamp, or the BLE MIDI 2.0 JR
    // Clock. Its generation changes whenever that clock restarts.
    uint32_t IncomingClockGeneration() const noexcept
    {
        return m_protocol == MidiBleProtocol::Protocol::Midi2Ump ?
            m_incomingJrDecoder.ClockGeneration() :
            m_incomingTimestampCorrelator.ClockGeneration();
    }
    bool RefreshIncomingTimingSetting();
    void DeliverIncomingMessage(
        _In_ bool const smoothing,
        _In_ uint64_t const releaseTimestamp,
        _In_ uint64_t const timestamp,
        _Inout_ std::vector<uint32_t>& words);

    HRESULT StartIncomingReleaseThread();
    HRESULT IncomingReleaseWorker(_In_ std::stop_token stopToken);
    void ReleaseQueuedIncomingMessagesNow() noexcept;

    void BuildOutgoingMidi1Packets(_In_reads_(wordCount) uint32_t const* const words, _In_ size_t const wordCount);
    void BuildOutgoingUmpPackets(_In_reads_(wordCount) uint32_t const* const words, _In_ size_t const wordCount);

    void QueueOutgoingPackets(_In_ std::vector<std::vector<uint8_t>>&& packets);

    // Once the device agrees to receive JR, JR Clocks go out on their own schedule (see
    // MidiBleJr::ClockSchedule) from a thread with a high resolution timer. A clock is queued as a
    // packet of its own and the writer fills in its time just before the write.
    HRESULT StartJrClockThread();
    HRESULT JrClockWorker(_In_ std::stop_token stopToken);
    void QueueJrClock();
    void RestartJrClockSchedule() noexcept;

    HRESULT WriterWorker(_In_ std::stop_token stopToken);
    HRESULT WritePacketToDevice(_In_ std::vector<uint8_t> const& packet);

    size_t MaxAttPayloadByteCount() const;

    // Shutdown closes and releases the GATT objects while the config thread, the send path and
    // Bluetooth callbacks may still be reading them, so every reader takes a copy under this lock.
    bt::BluetoothLEDevice Device() const;
    gatt::GattSession Session() const;
    gatt::GattCharacteristic Characteristic() const;

    winrt::hstring m_deviceId{ };
    winrt::hstring m_deviceName{ };
    MidiBleProtocol::Protocol m_protocol{ MidiBleProtocol::Protocol::Unknown };

    bool m_isPeripheral{ false };
    MidiBlePeripheralLink m_peripheralLink{ };

    mutable wil::srwlock m_gattObjectsLock;
    gatt::GattDeviceService m_service{ nullptr };
    gatt::GattCharacteristic m_characteristic{ nullptr };
    gatt::GattSession m_session{ nullptr };
    bt::BluetoothLEDevice m_device{ nullptr };

    // Only Start and Shutdown touch these, and never at the same time
    winrt::event_token m_valueChangedToken{ };
    winrt::event_token m_sessionStatusChangedToken{ };
    winrt::event_token m_connectionStatusChangedToken{ };
    winrt::event_token m_connectionParametersChangedToken{ };

    std::atomic<bool> m_deviceConnected{ true };
    std::atomic<uint16_t> m_connectionIntervalUnits{ 0 };

    mutable wil::srwlock m_identityLock;
    std::wstring m_endpointDeviceInterfaceId{ };
    std::wstring m_endpointDeviceInstanceId{ };

    mutable wil::srwlock m_callbackLock;
    wil::com_ptr_nothrow<IMidiCallback> m_callback{ nullptr };
    LONGLONG m_callbackContext{ 0 };

    // so the "nothing is listening" warning is written once per gap rather than per message
    std::atomic<bool> m_reportedMissingCallback{ false };

    // Inbound and outbound translation state is per-direction and never shared. WinRT does not
    // promise that it never raises two value-changed or write-requested events at once, and the
    // decoders keep state from one packet to the next, so the receive path runs under this lock.
    // It is held across the callback into the service so packets are delivered in the order they
    // were decoded. Nothing else takes it, so it cannot be part of a lock cycle.
    wil::srwlock m_incomingLock;
    MidiBleMidi1::PacketDecoder m_incomingPacketDecoder{ };
    MidiBleMidi1::TimestampCorrelator m_incomingTimestampCorrelator{ };
    bytestreamToUMP m_bytestreamToUmp{ };

    // BLE MIDI 2.0: JR Clock and JR Timestamp messages are consumed here and never reach the service
    MidiBleJr::IncomingDecoder m_incomingJrDecoder{ };

    // Guarded by m_incomingLock. Peripheral role only: what this PC tells the remote Central.
    MidiBleStreamResponder::Responder m_streamResponder{ };

    // Guarded by m_incomingLock. The local time the device's Stream Configuration Notification
    // arrived, so a device which agreed to send JR and then never does can be called out.
    bool m_haveEndpointStreamConfiguration{ false };
    MidiBleJr::StreamConfiguration m_endpointStreamConfiguration{ };
    uint64_t m_endpointStreamConfigurationTimestamp{ 0 };

    // Only the receive path touches its state, so a reset asked for elsewhere is done there.
    std::atomic<bool> m_incomingStateResetPending{ false };

    // The same, for the incoming clock mapping alone, which a resume invalidates.
    std::atomic<bool> m_incomingClockResyncPending{ false };

    // Incoming smoothing state owned by the receive path, guarded by m_incomingLock.
    MidiBleSmoothing::IncomingSmoother m_incomingSmoother{ };
    uint32_t m_incomingSmootherClockGeneration{ 0 };
    bool m_haveIncomingTimingGeneration{ false };
    uint32_t m_incomingTimingGeneration{ 0 };
    bool m_smoothIncoming{ false };

    // Timestamps handed to clients never go backwards, including when smoothing is switched on or off
    uint64_t m_lastIncomingTimestamp{ 0 };

    std::atomic<int64_t> m_incomingSmoothingDelayTicks{ 0 };

    // Messages waiting for their release time. Only the receive path adds to this, so while it
    // holds m_incomingLock nothing new can be released behind its back. A message delivered
    // directly is only allowed when this is empty and nothing is mid-delivery, which keeps
    // delivery in order when smoothing is switched off with messages still waiting.
    struct PendingIncomingMessage
    {
        uint64_t ReleaseTimestamp{ 0 };
        uint64_t Timestamp{ 0 };
        std::vector<uint32_t> Words{ };
    };

    wil::srwlock m_releaseQueueLock;
    std::deque<PendingIncomingMessage> m_releaseQueue{ };
    bool m_releaseInProgress{ false };
    bool m_releaseAllNow{ false };
    bool m_releaseStop{ false };
    std::atomic<bool> m_releaseThreadRunning{ false };
    wil::unique_event_nothrow m_releaseWakeup;
    wil::unique_handle m_releaseTimer;

    MidiBleMidi1::PacketBuilder m_outgoingPacketBuilder{ };
    umpToBytestream m_umpToBytestream{ };
    MidiBleJr::OutgoingPacketBuilder m_outgoingUmpPacketBuilder{ };
    wil::srwlock m_outgoingTranslationLock;

    // Set only once the device has said it will receive JR Timestamps. Read by the send path and
    // the writer thread, so it is atomic rather than guarded by the receive path's lock.
    std::atomic<bool> m_sendJrToDevice{ false };

    // Set to start the JR Clock schedule over: JR was just agreed, or the interval changed.
    std::atomic<bool> m_jrClockRestartPending{ false };
    std::atomic<bool> m_jrClockThreadRunning{ false };

    // so a too-small UMP payload is reported once per connection, not per send
    std::atomic<bool> m_reportedSmallUmpPayload{ false };
    wil::unique_event_nothrow m_jrClockWakeup;
    wil::unique_handle m_jrClockTimer;

    wil::srwlock m_outgoingQueueLock;
    std::deque<std::vector<uint8_t>> m_outgoingPackets{ };
    MidiBleWorkerWakeup m_outgoingWakeup;

    // Guarded by m_outgoingQueueLock, which the writer thread holds while deciding whether to sleep.
    bool m_subscriptionRenewalPending{ false };
    bool m_subscriptionRenewalFollowsReconnect{ false };
    uint32_t m_subscriptionRenewalAttempts{ 0 };
    uint64_t m_subscriptionRenewalGeneration{ 0 };
    uint64_t m_nextSubscriptionRenewalTickCount{ 0 };

    std::atomic<bool> m_shutdown{ false };
    std::atomic<bool> m_tornDown{ false };
    std::atomic<bool> m_started{ false };

    // For the writer thread's Bluetooth waits, so a connection which is shutting down does not
    // hold up its own thread join for a whole timeout.
    bool IsShuttingDownConnection() const noexcept { return m_shutdown.load(); }

    std::atomic<uint64_t> m_messagesReceived{ 0 };
    std::atomic<uint64_t> m_messagesSent{ 0 };
    std::atomic<uint64_t> m_packetsReceived{ 0 };
    std::atomic<uint64_t> m_packetsSent{ 0 };
    std::atomic<bool> m_requiresPairing{ false };
    std::atomic<int32_t> m_lastSendErrorHresult{ 0 };

    std::atomic<uint8_t> m_incomingTimestampSource{ static_cast<uint8_t>(MidiBleProtocol::TimestampSource::Unknown) };

    // jthread members are declared last so they are destroyed first
    std::jthread m_writerThread;
    std::jthread m_releaseThread;
    std::jthread m_jrClockThread;
};
