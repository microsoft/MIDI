// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

// What WinRT reports about the Central which is connected. Recorded in full because which of
// these survives a resolvable private address rotation is what should key the endpoint identity.
struct MidiBleRemoteClientInfo
{
    winrt::hstring Name{ };
    winrt::hstring Address{ };
    winrt::hstring AddressType{ };
    winrt::hstring BluetoothDeviceId{ };
    bool IsPaired{ false };
    bool HasGenericName{ false };
};
// Publishes this PC as a BLE MIDI Peripheral so a remote Central, such as a phone or tablet, can
// connect to it. Like the Network MIDI 2.0 host, the endpoint represents the remote device which
// connected, not this PC, so it is created when a Central subscribes and removed when it leaves.
class MidiBlePeripheral : public std::enable_shared_from_this<MidiBlePeripheral>
{
public:
    // Publishes both the MIDI 1.0 and the UMP Characteristic. The protocol argument is no longer
    // used, and is kept so older configuration and callers still work.
    HRESULT Start(_In_ MidiBleProtocol::Protocol const protocol);
    HRESULT Stop();

    // After the system resumes. The radio can stop advertising across a sleep, and a Central can
    // only find this PC while it advertises. Does nothing unless the peripheral is running.
    HRESULT RestartAdvertisingIfStopped();

    // Raised on a Bluetooth callback thread, so the handler must only queue work.
    void SetClientChangedCallback(_In_ std::function<void()> callback);

    bool IsRunning() const noexcept { return m_running.load(); }
    bool IsClientSubscribed() const;

    // The protocol of the Characteristic the active Central subscribed to. Unknown when no
    // Central is subscribed.
    MidiBleProtocol::Protocol Protocol() const noexcept { return m_protocol.load(); }

    // The name this PC advertises. Windows takes it from the computer name and the GATT service
    // provider gives an application no way to override it, so it is reported, not configured.
    winrt::hstring AdvertisedName() const;

    // The WinRT device id of the Central which is currently subscribed, or empty. This is what
    // tells the endpoint manager whether the remote device has changed.
    winrt::hstring ActiveClientDeviceId() const;
    uint64_t SubscriptionGeneration() const noexcept { return m_heldRequests.Generation(); }

    HRESULT AttachConnection(
        _In_ winrt::hstring const& remoteDeviceId,
        _In_ winrt::hstring const& remoteDeviceName,
        _Out_ std::shared_ptr<MidiBleConnection>& connection,
        _In_ uint64_t const subscriptionGeneration = 0);

    HRESULT DetachConnection();

    void SetRemoteClientInfo(_In_ MidiBleRemoteClientInfo const& info);
    MidiBleRemoteClientInfo RemoteClientInfo() const;

    // The remote Central chooses the interval in this direction, so this is the only place to see
    // what a phone or tablet actually asks for. Units of 1.25 ms, zero when unknown.
    void SetRemoteDevice(_In_ bt::BluetoothLEDevice const& device);
    uint16_t ConnectionIntervalUnits() const;

    std::shared_ptr<MidiBleConnection> Connection() const;

    uint32_t SubscribedClientCount() const;

private:
    HRESULT CreateServiceProvider();
    HRESULT CreateMidiCharacteristic(
        _In_ gatt::GattServiceProvider const& serviceProvider,
        _In_ MidiBleProtocol::Protocol const protocol);
    HRESULT StartAdvertising();

    void OnReadRequested(_In_ gatt::GattLocalCharacteristic const& sender, _In_ gatt::GattReadRequestedEventArgs const& args);
    void OnWriteRequested(_In_ MidiBleProtocol::Protocol const protocol, _In_ gatt::GattWriteRequestedEventArgs const& args);
    void OnSubscribedClientsChanged(_In_ MidiBleProtocol::Protocol const protocol);
    void OnAdvertisementStatusChanged(_In_ gatt::GattServiceProvider const& sender, _In_ gatt::GattServiceProviderAdvertisementStatusChangedEventArgs const& args);
    void OnRemoteConnectionParametersChanged();

    HRESULT NotifyPacket(_In_ std::vector<uint8_t> const& packet, _In_ uint64_t const subscriptionGeneration = 0);
    size_t MaxNotificationByteCount() const;

    // Only keep Stream requests from the active UMP subscription, never late MIDI data.
    bool HoldRequestsUntilAttached(
        _In_ MidiBleProtocol::Protocol const protocol,
        _In_ uint64_t const subscriptionGeneration,
        _In_ winrt::hstring const& writerDeviceId,
        _In_ winrt::Windows::Storage::Streams::IBuffer const& value);

    void AnswerHeldRequests(
        _In_ winrt::hstring const& clientDeviceId,
        _In_ uint64_t const subscriptionGeneration,
        _In_ std::shared_ptr<MidiBleConnection> const& connection) noexcept;

    gatt::GattSubscribedClient ActiveClient() const;
    gatt::GattLocalCharacteristic Characteristic(_In_ MidiBleProtocol::Protocol const protocol) const;
    gatt::GattServiceProvider ServiceProvider() const;

    // One per published Characteristic, so each knows which protocol it carries
    struct PublishedCharacteristic
    {
        gatt::GattLocalCharacteristic Characteristic{ nullptr };
        winrt::event_token ReadRequestedToken{ };
        winrt::event_token WriteRequestedToken{ };
        winrt::event_token SubscribedClientsChangedToken{ };
    };

    // Stop clears these while the data path, configuration calls and Bluetooth callbacks may be
    // reading them, so every reader copies under this lock.
    mutable wil::srwlock m_providerLock;
    winrt::hstring m_advertisedName{ };
    gatt::GattServiceProvider m_serviceProvider{ nullptr };
    PublishedCharacteristic m_midi1Characteristic{ };
    PublishedCharacteristic m_umpCharacteristic{ };

    std::atomic<MidiBleProtocol::Protocol> m_protocol{ MidiBleProtocol::Protocol::Unknown };

    // Only Start and Stop touch this, and never at the same time
    winrt::event_token m_advertisementStatusChangedToken{ };

    // BLE MIDI permits one active connection, on one Characteristic. WinRT cannot refuse a
    // subscription, so the first Central to subscribe, on whichever Characteristic, is the one
    // served, and anything else is ignored. A Central which follows the specification subscribes
    // to only one, preferring UMP.
    mutable wil::srwlock m_clientLock;
    gatt::GattSubscribedClient m_activeClient{ nullptr };
    winrt::hstring m_activeClientDeviceId{ };
    uint32_t m_subscribedClientCount{ 0 };
    MidiBleStreamResponder::HeldRequests m_heldRequests{ };

    // m_running is changed under this lock as well, so a connection is never attached to a
    // peripheral which is stopping.
    mutable wil::srwlock m_connectionLock;
    std::shared_ptr<MidiBleConnection> m_connection{ nullptr };

    // The Central the connection was attached for. Writes from any other Central are dropped.
    winrt::hstring m_connectionClientDeviceId{ };
    uint64_t m_connectionSubscriptionGeneration{ 0 };
    MidiBleRemoteClientInfo m_remoteClientInfo{ };
    bt::BluetoothLEDevice m_remoteDevice{ nullptr };
    winrt::event_token m_remoteConnectionParametersChangedToken{ };

    wil::srwlock m_clientChangedCallbackLock;
    std::function<void()> m_clientChangedCallback{ nullptr };

    std::atomic<bool> m_running{ false };
};
