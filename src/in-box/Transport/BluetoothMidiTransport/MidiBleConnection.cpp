// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#include "pch.h"

using namespace winrt::Windows::Storage::Streams;

namespace
{
    // A device which stops draining its queue must never be allowed to exhaust service memory.
    constexpr size_t MaxOutgoingPacketQueueDepth = 512;

    // Incoming messages waiting for their release time. Smoothing holds them for well under 50 ms,
    // so this is only reached by a device sending far faster than any real one.
    constexpr size_t MaxQueuedIncomingMessages = 4096;

    // How late the high resolution timer typically wakes, measured for the scheduler transform.
    // The release timer is aimed this much early.
    constexpr uint64_t ReleaseTimerOvershootMicroseconds = 500;

    // Waits shorter than this are spun rather than left to the timer.
    constexpr uint64_t ReleaseSpinMicroseconds = 250;

    // ATT overhead. The usable payload is always the negotiated MTU minus these three bytes.
    constexpr size_t AttHeaderByteCount = 3;

    // BLE MIDI 2.0: both ends of a UMP Characteristic link support at least this ATT payload
    constexpr size_t MinimumUmpAttPayloadByteCount = 64;

    std::vector<uint8_t> ReadBufferBytes(_In_ IBuffer const& buffer)
    {
        std::vector<uint8_t> bytes;

        if (buffer == nullptr || buffer.Length() == 0)
        {
            return bytes;
        }

        bytes.resize(buffer.Length());

        auto reader = DataReader::FromBuffer(buffer);
        reader.ReadBytes(winrt::array_view<uint8_t>(bytes));

        return bytes;
    }

    uint64_t MidiTimestampTicksPerMillisecond()
    {
        static uint64_t const ticks = std::max<uint64_t>(internal::GetMidiTimestampFrequency() / MILLISECONDS_PER_SECOND, 1);

        return ticks;
    }
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::Initialize(
    winrt::hstring const& deviceId,
    winrt::hstring const& deviceName,
    MidiBleProtocol::Protocol const protocol,
    bt::BluetoothLEDevice const& device,
    gatt::GattDeviceService const& service,
    gatt::GattCharacteristic const& characteristic,
    gatt::GattSession const& session
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id"),
        TraceLoggingUInt8(static_cast<uint8_t>(protocol), "protocol")
    );

    RETURN_HR_IF(E_INVALIDARG, deviceId.empty());
    RETURN_HR_IF(E_INVALIDARG, protocol == MidiBleProtocol::Protocol::Unknown);
    RETURN_HR_IF_NULL(E_INVALIDARG, device);
    RETURN_HR_IF_NULL(E_INVALIDARG, service);
    RETURN_HR_IF_NULL(E_INVALIDARG, characteristic);
    RETURN_HR_IF_NULL(E_INVALIDARG, session);

    m_deviceId = deviceId;
    m_deviceName = deviceName;
    m_protocol = protocol;

    {
        auto lock = m_gattObjectsLock.lock_exclusive();

        m_device = device;
        m_service = service;
        m_characteristic = characteristic;
        m_session = session;
    }

    // BLE MIDI 1.0 endpoints are always a single group of MIDI 1.0 byte stream data
    m_bytestreamToUmp.defaultGroup = 0;
    m_bytestreamToUmp.enableRunningStatus = false;
    m_umpToBytestream.enableRunningStatus = false;

    m_outgoingPacketBuilder.SetMaxPacketByteCount(MaxAttPayloadByteCount());

    return S_OK;
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::InitializeAsPeripheral(
    winrt::hstring const& deviceId,
    winrt::hstring const& deviceName,
    MidiBleProtocol::Protocol const protocol,
    MidiBlePeripheralLink const& link
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id"),
        TraceLoggingUInt8(static_cast<uint8_t>(protocol), "protocol")
    );

    RETURN_HR_IF(E_INVALIDARG, deviceId.empty());
    RETURN_HR_IF(E_INVALIDARG, protocol == MidiBleProtocol::Protocol::Unknown);
    RETURN_HR_IF_NULL(E_INVALIDARG, link.WritePacket);
    RETURN_HR_IF_NULL(E_INVALIDARG, link.MaxAttPayloadByteCount);
    RETURN_HR_IF_NULL(E_INVALIDARG, link.IsConnected);

    m_deviceId = deviceId;
    m_deviceName = deviceName;
    m_protocol = protocol;
    m_isPeripheral = true;
    m_peripheralLink = link;

    m_bytestreamToUmp.defaultGroup = 0;
    m_bytestreamToUmp.enableRunningStatus = false;
    m_umpToBytestream.enableRunningStatus = false;

    m_outgoingPacketBuilder.SetMaxPacketByteCount(MaxAttPayloadByteCount());

    // What this PC tells a remote Central about itself when asked. The name is the one the
    // Central already sees in the advertisement.
    try
    {
        MidiBleStreamResponder::Identity identity{};

        identity.EndpointName = winrt::to_string(MidiBleUtilities::GetLocalBluetoothName());
        identity.ManufacturerSysExId[0] = MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1;
        identity.ManufacturerSysExId[1] = MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2;
        identity.ManufacturerSysExId[2] = MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3;
        identity.DeviceFamily = MIDI_DEVICE_FAMILY_WINDOWS_11;
        identity.DeviceFamilyModelNumber = MIDI_DEVICE_FAMILY_MODEL_NUMBER_BLUETOOTH_MIDI_PERIPHERAL;
        identity.SoftwareRevision[0] = 1;

        m_streamResponder.SetIdentity(identity);
    }
    CATCH_LOG();

    return S_OK;
}


HRESULT
MidiBleConnection::Start()
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_deviceId.c_str(), "device id")
    );

    RETURN_HR_IF(E_UNEXPECTED, m_started.load());

    auto const characteristic = Characteristic();
    auto const device = Device();
    auto const session = Session();

    RETURN_HR_IF(E_UNEXPECTED, !m_isPeripheral && (characteristic == nullptr || device == nullptr || session == nullptr));

    m_writerThread = std::jthread([weakThis = weak_from_this()](std::stop_token stopToken)
        {
            // LOG_IF_FAILED handles an HRESULT, not an exception, and an exception leaving a
            // jthread body terminates the whole service.
            try
            {
                if (auto self = weakThis.lock())
                {
                    LOG_IF_FAILED(self->WriterWorker(stopToken));
                }
            }
            CATCH_LOG();
        });

    // If the release thread can't start, incoming messages are delivered as they arrive, which is
    // how this transport always behaved.
    LOG_IF_FAILED(StartIncomingReleaseThread());

    // If this thread can't start no JR Clock can go out, so messages are then sent without JR
    // even when the other side agreed to it.
    if (m_protocol == MidiBleProtocol::Protocol::Midi2Ump)
    {
        LOG_IF_FAILED(StartJrClockThread());
    }

    // A peripheral has no Characteristic to subscribe to and no BluetoothLEDevice to watch. Its
    // link state is reported by the GATT service provider instead.
    if (!m_isPeripheral)
    {
        try
        {
            // revoking a token does not drain in-flight handlers, so the handler holds a weak reference
            m_valueChangedToken = characteristic.ValueChanged(
                [weakThis = weak_from_this()](gatt::GattCharacteristic const& sender, gatt::GattValueChangedEventArgs const& args)
                {
                    if (auto self = weakThis.lock())
                    {
                        self->OnCharacteristicValueChanged(sender, args);
                    }
                });

            m_connectionStatusChangedToken = device.ConnectionStatusChanged(
                [weakThis = weak_from_this()](bt::BluetoothLEDevice const& sender, foundation::IInspectable const& args)
                {
                    if (auto self = weakThis.lock())
                    {
                        self->OnDeviceConnectionStatusChanged(sender, args);
                    }
                });

            // The negotiated interval can be renegotiated at any time by either end, so it is
            // tracked rather than read once.
            m_connectionParametersChangedToken = device.ConnectionParametersChanged(
                [weakThis = weak_from_this()](bt::BluetoothLEDevice const&, foundation::IInspectable const&)
                {
                    if (auto self = weakThis.lock())
                    {
                        self->RefreshConnectionParameters();
                    }
                });

            m_sessionStatusChangedToken = session.SessionStatusChanged(
                [weakThis = weak_from_this()](gatt::GattSession const&, gatt::GattSessionStatusChangedEventArgs const& args)
                {
                    if (auto self = weakThis.lock())
                    {
                        self->OnSessionStatusChanged(args);
                    }
                });

            RETURN_IF_FAILED(SubscribeToNotifications(MidiBleUtilities::BleConnectOperationTimeoutMilliseconds));

            RefreshConnectionParameters();
        }
        CATCH_RETURN();
    }

    m_started = true;

    return S_OK;
}


HRESULT
MidiBleConnection::RefreshNotificationSubscription()
{
    RETURN_HR_IF(S_FALSE, m_shutdown.load());
    RETURN_HR_IF(S_FALSE, m_isPeripheral);

    RequestSubscriptionRenewal(false);

    return S_OK;
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::SubscribeToNotifications(uint32_t const timeoutMilliseconds)
{
    // Copied because Shutdown clears the member, and this also runs on the writer thread rather
    // than only from Start.
    auto characteristic = Characteristic();

    RETURN_HR_IF_NULL(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED), characteristic);

    try
    {
        // The WithResult form is used only because the plain one returns a status with no ATT
        // error, and the ATT error is what distinguishes "pair me first" from "I am asleep".
        // Also runs on the writer thread to renew the subscription, and Shutdown joins that thread
        auto descriptorResult = MidiBleUtilities::AwaitWithTimeoutOrAbandon(
            characteristic.WriteClientCharacteristicConfigurationDescriptorWithResultAsync(
                gatt::GattClientCharacteristicConfigurationDescriptorValue::Notify),
            timeoutMilliseconds,
            gatt::GattWriteResult{ nullptr },
            [this]() noexcept { return IsShuttingDownConnection(); });

        auto const descriptorStatus = descriptorResult != nullptr ?
            descriptorResult.Status() : gatt::GattCommunicationStatus::Unreachable;

        if (descriptorStatus != gatt::GattCommunicationStatus::Success)
        {
            auto const requiresPairing = descriptorResult != nullptr &&
                MidiBleUtilities::IsPairingRequiredProtocolError(descriptorResult.ProtocolError());

            m_requiresPairing.store(requiresPairing);

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Unable to subscribe to BLE MIDI characteristic notifications", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt32(static_cast<uint32_t>(descriptorStatus), "gatt communication status"),
                TraceLoggingBool(requiresPairing, "requires pairing")
            );

            RETURN_IF_FAILED(E_FAIL);
        }

        // the specified handshake: the Central reads the Characteristic after connecting and the
        // Peripheral answers with an empty payload. Some devices will not start notifying without it.
        auto readResult = MidiBleUtilities::AwaitWithTimeoutOrAbandon(
            characteristic.ReadValueAsync(bt::BluetoothCacheMode::Uncached),
            timeoutMilliseconds,
            gatt::GattReadResult{ nullptr },
            [this]() noexcept { return IsShuttingDownConnection(); });

        // A device can allow the subscription and still demand authentication for the read
        if (readResult != nullptr &&
            readResult.Status() != gatt::GattCommunicationStatus::Success &&
            MidiBleUtilities::IsPairingRequiredProtocolError(readResult.ProtocolError()))
        {
            m_requiresPairing.store(true);

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"The device requires pairing before its MIDI characteristic can be read", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id")
            );

            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
        }
    }
    CATCH_RETURN();

    return S_OK;
}


void
MidiBleConnection::ResetTranslationState()
{
    // A link drop can cut a SysEx transfer in half in either direction, and BLE MIDI 2.0
    // section 5.12 says UMP stream state is not preserved across disconnections either.
    {
        auto lock = m_outgoingTranslationLock.lock_exclusive();

        m_outgoingPacketBuilder.Reset();
        m_umpToBytestream.resetBuffer();
        m_outgoingUmpPacketBuilder.Reset();

        // nothing goes out with JR until the device agrees again on the new link
        m_sendJrToDevice.store(false);
    }

    if (m_protocol == MidiBleProtocol::Protocol::Midi2Ump)
    {
        // judged again from what arrives on the new link
        m_incomingTimestampSource.store(static_cast<uint8_t>(MidiBleProtocol::TimestampSource::Unknown));
    }

    // A notification can be decoding on another thread right now
    m_incomingStateResetPending.store(true);

    // Release times were worked out from the old link's clock, so anything still waiting goes now
    ReleaseQueuedIncomingMessagesNow();

    auto lock = m_outgoingQueueLock.lock_exclusive();
    m_outgoingPackets.clear();
}


_Use_decl_annotations_
void
MidiBleConnection::OnDeviceConnectionStatusChanged(
    bt::BluetoothLEDevice const& sender,
    foundation::IInspectable const&
)
{
    if (m_shutdown.load())
    {
        return;
    }

    try
    {
        bool const connected = sender != nullptr && sender.ConnectionStatus() == bt::BluetoothConnectionStatus::Connected;
        bool const wasConnected = m_deviceConnected.exchange(connected);

        if (!connected && !wasConnected)
        {
            return;
        }

        // The event carries no status, so this reads the status now, not when it was raised. A
        // device which is back before Windows notices it left (a reset, for instance) is dropped
        // and reconnected within a fraction of a second, and then every event reads connected.
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI device connection status changed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingBool(connected, "connected"),
            TraceLoggingBool(wasConnected, "previously connected")
        );

        if (connected)
        {
            // Even with no drop seen, the link may be new, and a new link to a device which is not
            // bonded starts with notifications off. A device which came back without them looks
            // alive to apps while delivering nothing, which is the main complaint about the older
            // Windows BLE MIDI support.
            RequestSubscriptionRenewal(true);

            return;
        }

        ResetTranslationState();

        if (!m_isPeripheral)
        {
            // The endpoint is deliberately left in place: the session is set to maintain the
            // connection, so Windows re-establishes the link on its own and apps keep their
            // routing across a device sleeping or briefly going out of range. This only records
            // the drop and lets the worker re-examine the device.
            if (auto endpointManager = TransportState::Current().GetEndpointManager())
            {
                endpointManager->OnConnectionDropped(m_deviceId);
            }
        }
    }
    CATCH_LOG();
}


_Use_decl_annotations_
void
MidiBleConnection::OnSessionStatusChanged(gatt::GattSessionStatusChangedEventArgs const& args)
{
    if (m_shutdown.load())
    {
        return;
    }

    try
    {
        auto const status = args.Status();

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI GATT session status changed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt32(static_cast<uint32_t>(status), "session status"),
            TraceLoggingUInt32(static_cast<uint32_t>(args.Error()), "bluetooth error")
        );

        // This event carries its own status, so it still shows a reconnect the device's connection
        // status missed.
        if (status == gatt::GattSessionStatus::Active)
        {
            RequestSubscriptionRenewal(true);
        }
    }
    CATCH_LOG();
}


_Use_decl_annotations_
void
MidiBleConnection::RequestSubscriptionRenewal(bool const followsReconnect)
{
    if (m_shutdown.load() || m_isPeripheral)
    {
        return;
    }

    {
        auto lock = m_outgoingQueueLock.lock_exclusive();

        m_subscriptionRenewalPending = true;
        m_subscriptionRenewalFollowsReconnect = m_subscriptionRenewalFollowsReconnect || followsReconnect;
        m_subscriptionRenewalAttempts = 0;
        m_subscriptionRenewalGeneration++;
        m_nextSubscriptionRenewalTickCount = 0;
    }

    m_outgoingWakeup.Signal();
}


void
MidiBleConnection::ResynchronizeIncomingClock() noexcept
{
    // The receive path owns the clocks, so it does the reset when the next packet arrives
    m_incomingClockResyncPending.store(true);
}


void
MidiBleConnection::RequestLinkAfterResume() noexcept
{
    if (m_shutdown.load() || m_isPeripheral)
    {
        return;
    }

    try
    {
        auto const session = Session();

        if (session == nullptr)
        {
            return;
        }

        // Either one being up means the link is fine, as when renewing the subscription. A device
        // which stayed connected across the sleep is left alone, along with the apps using it.
        if (IsDeviceConnected() || session.SessionStatus() == gatt::GattSessionStatus::Active)
        {
            return;
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Asking Windows to reconnect a BLE MIDI link which is down after a resume", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt32(static_cast<uint32_t>(session.SessionStatus()), "session status")
        );

        // Setting the same value again may not reach the radio, so the request is withdrawn and
        // made again. The link is already down, so there is nothing for the first call to drop.
        // When it comes back, the existing connection status handler renews the subscription.
        session.MaintainConnection(false);
        session.MaintainConnection(true);
    }
    CATCH_LOG();
}


void
MidiBleConnection::RenewNotificationSubscription()
{
    uint64_t generation{ 0 };
    uint32_t attempt{ 0 };
    bool followsReconnect{ false };

    {
        auto lock = m_outgoingQueueLock.lock_exclusive();

        generation = m_subscriptionRenewalGeneration;
        attempt = ++m_subscriptionRenewalAttempts;
        followsReconnect = m_subscriptionRenewalFollowsReconnect;
    }

    // A request made while this attempt ran is for a newer link, so this outcome leaves it pending
    auto const settle = [&](bool const retry, uint64_t const retryAtTickCount)
        {
            auto lock = m_outgoingQueueLock.lock_exclusive();

            if (m_subscriptionRenewalGeneration != generation)
            {
                return;
            }

            m_subscriptionRenewalPending = retry;
            m_nextSubscriptionRenewalTickCount = retryAtTickCount;

            if (!retry)
            {
                m_subscriptionRenewalFollowsReconnect = false;
                m_subscriptionRenewalAttempts = 0;
            }
        };

    // Runs on the writer thread, and a renewal left pending by an exception would retry in a tight loop
    try
    {
        if (m_shutdown.load() || MidiBleUtilities::IsShuttingDown())
        {
            settle(false, 0);

            return;
        }

        // The device's status can lag the session's, and either one being up is enough to try
        bool linkUp = IsDeviceConnected();

        if (!linkUp)
        {
            if (auto const session = Session())
            {
                linkUp = session.SessionStatus() == gatt::GattSessionStatus::Active;
            }
        }

        // A write to a device which is away waits out a whole Bluetooth timeout, and its return asks again
        if (!linkUp)
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Not renewing the BLE MIDI notification subscription, because the link is down", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id")
            );

            settle(false, 0);

            return;
        }

        // Nothing from the old link can be finished on the new one. Once only, so a retry does not
        // throw away what has been queued since.
        if (followsReconnect && attempt == 1)
        {
            ResetTranslationState();
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Renewing the BLE MIDI notification subscription", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt32(attempt, "attempt"),
            TraceLoggingBool(followsReconnect, "follows reconnect")
        );

        if (SUCCEEDED(SubscribeToNotifications(MidiBleUtilities::BleOperationTimeoutMilliseconds)))
        {
            settle(false, 0);

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Renewed the BLE MIDI notification subscription", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt32(attempt, "attempt")
            );

            auto const endpointDeviceInterfaceId = EndpointDeviceInterfaceId();

            if (followsReconnect && m_protocol == MidiBleProtocol::Protocol::Midi2Ump && !endpointDeviceInterfaceId.empty())
            {
                // Section 5.12: the Central performs full discovery and protocol negotiation again
                // on reconnection. Only now, because the device answers in notifications. It is
                // queued because negotiation calls back into the service.
                if (auto endpointManager = TransportState::Current().GetEndpointManager())
                {
                    LOG_IF_FAILED(endpointManager->QueueDiscoveryAndNegotiation(endpointDeviceInterfaceId));
                }
            }

            return;
        }

        // Abandoned because this connection is shutting down. Asking the endpoint manager to
        // rebuild it would bring back a device that is being disconnected.
        if (m_shutdown.load())
        {
            settle(false, 0);

            return;
        }

        if (attempt < MIDI_BLE_SUBSCRIPTION_RENEWAL_MAX_ATTEMPTS)
        {
            auto const delay = MidiBleUtilities::ConnectRetryIntervalMilliseconds(
                attempt,
                MIDI_BLE_SUBSCRIPTION_RENEWAL_RETRY_BASE_MS,
                MIDI_BLE_SUBSCRIPTION_RENEWAL_RETRY_MAX_MS);

            settle(true, GetTickCount64() + delay);

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Could not renew the BLE MIDI notification subscription. Trying again.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt32(attempt, "attempt"),
                TraceLoggingUInt64(delay, "retry in milliseconds")
            );

            return;
        }

        settle(false, 0);

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_ERROR,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Could not renew the BLE MIDI notification subscription. Rebuilding the connection.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt32(attempt, "attempt")
        );

        // The link is up but delivers nothing, so the endpoint is no use as it is
        if (auto endpointManager = TransportState::Current().GetEndpointManager())
        {
            endpointManager->OnNotificationSubscriptionLost(m_deviceId);
        }
    }
    catch (...)
    {
        LOG_CAUGHT_EXCEPTION();

        settle(false, 0);
    }
}


void
MidiBleConnection::BeginShutdown() noexcept
{
    // Every path which sends, receives or renews checks this, and so do the writer's waits
    m_shutdown = true;

    DisconnectMidiCallback();

    // The writer's stop callback signals under the queue lock too. This covers a writer which has
    // not registered that callback yet, and m_shutdown, which also stops it.
    m_writerThread.request_stop();
    m_outgoingWakeup.SignalStop(m_outgoingQueueLock);

    // Nothing queued is going to be sent now, so it is dropped rather than left for the join
    {
        auto lock = m_outgoingQueueLock.lock_exclusive();
        m_outgoingPackets.clear();
    }

    // The callback is gone, so nothing waiting to be released has anywhere to go
    {
        auto lock = m_releaseQueueLock.lock_exclusive();
        m_releaseStop = true;
        m_releaseQueue.clear();
    }

    m_releaseThread.request_stop();

    if (m_releaseWakeup)
    {
        m_releaseWakeup.SetEvent();
    }

    m_jrClockThread.request_stop();

    if (m_jrClockWakeup)
    {
        m_jrClockWakeup.SetEvent();
    }
}


HRESULT
MidiBleConnection::Shutdown()
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_deviceId.c_str(), "device id")
    );

    // A separate flag from m_shutdown, which BeginShutdown sets ahead of this
    if (m_tornDown.exchange(true))
    {
        return S_OK;
    }

    BeginShutdown();

    if (m_writerThread.joinable() && m_writerThread.get_id() != std::this_thread::get_id())
    {
        m_writerThread.join();
    }

    // Delivery calls into the service, which can come back here on the release thread itself.
    // That thread holds its own reference until it returns, so it is left to finish on its own;
    // a join there would never return, and destroying a joinable thread from itself terminates.
    if (m_releaseThread.joinable())
    {
        if (m_releaseThread.get_id() != std::this_thread::get_id())
        {
            m_releaseThread.join();
        }
        else
        {
            m_releaseThread.detach();
        }
    }

    // Never calls into the service, so it can't be on this thread, but checked the same way
    if (m_jrClockThread.joinable() && m_jrClockThread.get_id() != std::this_thread::get_id())
    {
        m_jrClockThread.join();
    }

    // Taken out under the lock, so a reader on another thread either already holds its own
    // reference or finds nothing. The teardown below works on these copies.
    bt::BluetoothLEDevice device{ nullptr };
    gatt::GattDeviceService service{ nullptr };
    gatt::GattCharacteristic characteristic{ nullptr };
    gatt::GattSession session{ nullptr };

    {
        auto lock = m_gattObjectsLock.lock_exclusive();

        device = std::exchange(m_device, nullptr);
        service = std::exchange(m_service, nullptr);
        characteristic = std::exchange(m_characteristic, nullptr);
        session = std::exchange(m_session, nullptr);
    }

    try
    {
        if (device != nullptr && m_connectionStatusChangedToken)
        {
            device.ConnectionStatusChanged(m_connectionStatusChangedToken);
            m_connectionStatusChangedToken = {};
        }

        if (device != nullptr && m_connectionParametersChangedToken)
        {
            device.ConnectionParametersChanged(m_connectionParametersChangedToken);
            m_connectionParametersChangedToken = {};
        }

        if (session != nullptr && m_sessionStatusChangedToken)
        {
            session.SessionStatusChanged(m_sessionStatusChangedToken);
            m_sessionStatusChangedToken = {};
        }

        if (characteristic != nullptr)
        {
            if (m_valueChangedToken)
            {
                characteristic.ValueChanged(m_valueChangedToken);
                m_valueChangedToken = {};
            }

            // Courtesy only, and the link is going away regardless, so it gets the shortest wait
            // of anything here.
            LOG_IF_FAILED(MidiBleUtilities::AwaitWithTimeout(
                characteristic.WriteClientCharacteristicConfigurationDescriptorAsync(
                    gatt::GattClientCharacteristicConfigurationDescriptorValue::None),
                MidiBleUtilities::BleTeardownOperationTimeoutMilliseconds,
                gatt::GattCommunicationStatus::Unreachable) == gatt::GattCommunicationStatus::Success ? S_OK : S_FALSE);
        }
    }
    CATCH_LOG();

    try
    {
        if (session != nullptr)
        {
            session.MaintainConnection(false);
        }
    }
    CATCH_LOG();

    MidiBleUtilities::CloseIfOpen(session);
    MidiBleUtilities::CloseIfOpen(service);

    // The device object outlives the service and session it produced, and Windows caches one per
    // address, so releasing it without closing leaves it to be handed to the next connection.
    MidiBleUtilities::CloseIfOpen(device);

    {
        auto lock = m_outgoingQueueLock.lock_exclusive();
        m_outgoingPackets.clear();
    }

    m_started = false;

    return S_OK;
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::ConnectMidiCallback(
    IMidiCallback* callback,
    LONGLONG context
)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, callback);

    {
        auto lock = m_callbackLock.lock_exclusive();

        // Logged with both pointers because a client reconnecting is supposed to replace the
        // previous one, and a missing replacement is invisible from outside.
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Connecting a MIDI callback to this BLE connection", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingPointer(m_callback.get(), "previous callback"),
            TraceLoggingPointer(callback, "new callback")
        );

        m_callback = callback;
        m_callbackContext = context;
    }

    m_reportedMissingCallback.store(false);

    return S_OK;
}


HRESULT
MidiBleConnection::DisconnectMidiCallback()
{
    auto lock = m_callbackLock.lock_exclusive();

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Disconnecting the MIDI callback from this BLE connection", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_deviceId.c_str(), "device id"),
        TraceLoggingPointer(m_callback.get(), "callback being cleared")
    );

    m_callback = nullptr;
    m_callbackContext = 0;

    return S_OK;
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::DisconnectMidiCallbackIfCurrent(IMidiCallback* callback)
{
    auto lock = m_callbackLock.lock_exclusive();

    if (m_callback.get() != callback)
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Leaving the MIDI callback connected, because a newer one replaced the one closing", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingPointer(m_callback.get(), "connected callback"),
            TraceLoggingPointer(callback, "closing callback")
        );

        return S_FALSE;
    }

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Disconnecting the MIDI callback from this BLE connection", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_deviceId.c_str(), "device id"),
        TraceLoggingPointer(m_callback.get(), "callback being cleared")
    );

    m_callback = nullptr;
    m_callbackContext = 0;

    return S_OK;
}


_Use_decl_annotations_
std::wstring
MidiBleConnection::EndpointDeviceInterfaceId() const
{
    auto lock = m_identityLock.lock_exclusive();

    return m_endpointDeviceInterfaceId;
}

_Use_decl_annotations_
void
MidiBleConnection::SetEndpointDeviceInterfaceId(std::wstring const& endpointDeviceInterfaceId)
{
    {
        auto lock = m_identityLock.lock_exclusive();

        m_endpointDeviceInterfaceId = endpointDeviceInterfaceId;
    }

    // The interval is normally negotiated before the endpoint exists, so the parameter refresh had
    // nowhere to write it. Called outside the lock because it reaches the endpoint manager.
    WriteCalculatedLatencyProperty();
}

_Use_decl_annotations_
std::wstring
MidiBleConnection::EndpointDeviceInstanceId() const
{
    auto lock = m_identityLock.lock_exclusive();

    return m_endpointDeviceInstanceId;
}

_Use_decl_annotations_
void
MidiBleConnection::SetEndpointDeviceInstanceId(std::wstring const& endpointDeviceInstanceId)
{
    auto lock = m_identityLock.lock_exclusive();

    m_endpointDeviceInstanceId = endpointDeviceInstanceId;
}


void
MidiBleConnection::WriteCalculatedLatencyProperty()
{
    if (m_shutdown.load())
    {
        return;
    }

    auto const intervalUnits = m_connectionIntervalUnits.load();

    if (intervalUnits == 0)
    {
        return;
    }

    std::wstring endpointDeviceInterfaceId{ };

    {
        auto lock = m_identityLock.lock_exclusive();

        endpointDeviceInterfaceId = m_endpointDeviceInterfaceId;
    }

    if (endpointDeviceInterfaceId.empty())
    {
        return;
    }

    if (auto endpointManager = TransportState::Current().GetEndpointManager())
    {
        endpointManager->UpdateCalculatedLatency(endpointDeviceInterfaceId, intervalUnits);
    }
}


void
MidiBleConnection::RefreshConnectionParameters()
{
    if (m_shutdown.load())
    {
        return;
    }

    auto const device = Device();

    if (device == nullptr)
    {
        return;
    }

    try
    {
        auto const parameters = device.GetConnectionParameters();

        if (parameters == nullptr)
        {
            return;
        }

        auto const intervalUnits = parameters.ConnectionInterval();

        if (m_connectionIntervalUnits.exchange(intervalUnits) == intervalUnits)
        {
            return;
        }

        // The only place the real interval is visible. Both specifications require 15 ms or less
        // and prefer lower, and what was requested is not necessarily what the link settled on.
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Negotiated BLE connection parameters", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt16(intervalUnits, "connection interval units"),
            TraceLoggingFloat32(intervalUnits * 1.25f, "connection interval ms"),
            TraceLoggingUInt16(parameters.ConnectionLatency(), "connection latency"),
            TraceLoggingUInt16(parameters.LinkTimeout(), "link timeout")
        );

        WriteCalculatedLatencyProperty();

        // A new interval means the clocks now land at different points in it, so the receiver
        // gets a fresh startup burst
        if (m_sendJrToDevice.load())
        {
            RestartJrClockSchedule();
        }
    }
    CATCH_LOG();
}


bool
MidiBleConnection::IsDeviceConnected() const
{
    try
    {
        if (m_isPeripheral)
        {
            return m_peripheralLink.IsConnected != nullptr && m_peripheralLink.IsConnected();
        }

        if (auto const device = Device())
        {
            return device.ConnectionStatus() == bt::BluetoothConnectionStatus::Connected;
        }
    }
    CATCH_LOG();

    return false;
}


size_t
MidiBleConnection::MaxAttPayloadByteCount() const
{
    try
    {
        if (m_isPeripheral)
        {
            if (m_peripheralLink.MaxAttPayloadByteCount != nullptr)
            {
                auto const payloadByteCount = m_peripheralLink.MaxAttPayloadByteCount();

                if (payloadByteCount >= MidiBleMidi1::DefaultMaxPacketByteCount)
                {
                    return payloadByteCount;
                }
            }

            return MidiBleMidi1::DefaultMaxPacketByteCount;
        }

        if (auto const session = Session())
        {
            auto const maxPduSize = session.MaxPduSize();

            if (maxPduSize > AttHeaderByteCount)
            {
                return static_cast<size_t>(maxPduSize) - AttHeaderByteCount;
            }
        }
    }
    CATCH_LOG();

    return MidiBleMidi1::DefaultMaxPacketByteCount;
}


bt::BluetoothLEDevice
MidiBleConnection::Device() const
{
    auto lock = m_gattObjectsLock.lock_shared();

    return m_device;
}


gatt::GattSession
MidiBleConnection::Session() const
{
    auto lock = m_gattObjectsLock.lock_shared();

    return m_session;
}


gatt::GattCharacteristic
MidiBleConnection::Characteristic() const
{
    auto lock = m_gattObjectsLock.lock_shared();

    return m_characteristic;
}


_Use_decl_annotations_
void
MidiBleConnection::OnCharacteristicValueChanged(
    gatt::GattCharacteristic const&,
    gatt::GattValueChangedEventArgs const& args
)
{
    if (m_shutdown.load())
    {
        return;
    }

    try
    {
        auto bytes = ReadBufferBytes(args.CharacteristicValue());

        if (bytes.empty())
        {
            return;
        }

        ProcessIncomingPacket(bytes.data(), bytes.size());
    }
    CATCH_LOG();
}


_Use_decl_annotations_
void
MidiBleConnection::ProcessIncomingPacket(
    uint8_t const* const bytes,
    size_t const byteCount
)
{
    if (m_shutdown.load() || bytes == nullptr || byteCount == 0)
    {
        return;
    }

    auto lock = m_incomingLock.lock_exclusive();

    if (m_incomingStateResetPending.exchange(false))
    {
        // The remote clock has no continuity across a link drop, so the mapping is rebuilt from
        // this packet.
        m_incomingPacketDecoder.Reset();
        m_bytestreamToUmp.resetBuffer();
        m_incomingTimestampCorrelator.Reset();

        // BLE MIDI 2.0 does not keep UMP stream state, which includes the JR configuration, across
        // a disconnection
        m_incomingJrDecoder.Reset();
        m_haveEndpointStreamConfiguration = false;
        m_endpointStreamConfiguration = { };
        m_endpointStreamConfigurationTimestamp = 0;

        m_incomingSmoother.Reset();
        m_incomingSmootherClockGeneration = IncomingClockGeneration();
        m_incomingSmoothingDelayTicks.store(0);

        // Stream state, including what was agreed about JR, starts over on a new link
        m_streamResponder.Reset();
    }

    if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        // Only the clocks. The link and its stream state may have stayed up across the sleep.
        // The smoother follows the clock generation, so it starts over by itself.
        if (m_incomingClockResyncPending.exchange(false))
        {
            m_incomingTimestampCorrelator.Reset();
            m_incomingJrDecoder.Reset();
        }
    }
    else
    {
        // No clock resynchronization.
    }

    m_packetsReceived++;

    if (m_protocol == MidiBleProtocol::Protocol::Midi2Ump)
    {
        ProcessIncomingUmpPayload(bytes, byteCount);
    }
    else
    {
        ProcessIncomingMidi1Packet(bytes, byteCount);
    }
}


_Use_decl_annotations_
void
MidiBleConnection::ProcessIncomingMidi1Packet(
    uint8_t const* const bytes,
    size_t const byteCount
)
{
    std::vector<MidiBleMidi1::DecodedSegment> segments;

    if (!m_incomingPacketDecoder.DecodePacket(bytes, byteCount, segments))
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Malformed BLE MIDI 1.0 packet discarded", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt64(static_cast<uint64_t>(byteCount), "byte count")
        );

        return;
    }

    if (segments.empty())
    {
        return;
    }

    // The sender's clock is mapped onto ours through a single running offset, so spacing is kept
    // both within a packet and across packet boundaries.
    auto const receiveTimestamp = internal::GetCurrentMidiTimestamp();
    auto const ticksPerMillisecond = MidiTimestampTicksPerMillisecond();

    std::vector<uint64_t> segmentTimestamps;
    std::vector<uint64_t> senderMilliseconds;
    m_incomingTimestampCorrelator.MapPacket(segments, receiveTimestamp, ticksPerMillisecond, segmentTimestamps, &senderMilliseconds);

    m_incomingTimestampSource.store(static_cast<uint8_t>(
        m_incomingTimestampCorrelator.SenderClockIsUnusable() || m_incomingSmoother.GaveUp() ? MidiBleProtocol::TimestampSource::ArrivalTime :
        m_incomingTimestampCorrelator.HaveSeenSenderClockAdvance() ? MidiBleProtocol::TimestampSource::Device :
        MidiBleProtocol::TimestampSource::Unknown));

    // Smoothing needs a sender clock which has been seen to run. Until then, and for a device
    // whose clock never moves or keeps jumping, messages are released as they arrive.
    auto const smooth = RefreshIncomingTimingSetting();
    bool smoothing{ false };
    std::vector<uint64_t> releaseTimestamps;

    if (smooth)
    {
        if (m_incomingTimestampCorrelator.ClockGeneration() != m_incomingSmootherClockGeneration)
        {
            m_incomingSmoother.ResetClock();
            m_incomingSmootherClockGeneration = m_incomingTimestampCorrelator.ClockGeneration();
        }

        m_incomingSmoother.SetConnectionIntervalMicroseconds(
            static_cast<uint32_t>(m_connectionIntervalUnits.load()) * MIDI_BLE_CONNECTION_INTERVAL_UNIT_MICROSECONDS);

        std::vector<int64_t> senderTicks;
        senderTicks.reserve(senderMilliseconds.size());

        for (auto const milliseconds : senderMilliseconds)
        {
            senderTicks.push_back(static_cast<int64_t>(milliseconds * ticksPerMillisecond));
        }

        smoothing = m_incomingSmoother.ProcessPacket(
            senderTicks,
            receiveTimestamp,
            m_incomingTimestampCorrelator.HaveSeenSenderClockAdvance() && !m_incomingTimestampCorrelator.SenderClockIsUnusable(),
            ticksPerMillisecond,
            releaseTimestamps);
    }

    m_incomingSmoothingDelayTicks.store(smoothing ? m_incomingSmoother.DelayTicks() : 0);

    for (size_t segmentIndex = 0; segmentIndex < segments.size(); segmentIndex++)
    {
        auto const& segment = segments[segmentIndex];

        // When smoothing, the timestamp is the release time, so a client which acts on timestamps
        // and one which acts on arrival see the same steady timing.
        auto const timestamp = smoothing ? releaseTimestamps[segmentIndex] : segmentTimestamps[segmentIndex];
        auto const releaseTimestamp = smooth && segmentIndex < releaseTimestamps.size() ?
            releaseTimestamps[segmentIndex] : receiveTimestamp;

        std::vector<uint32_t> words;
        words.reserve(segment.Bytes.size());

        for (size_t i = 0; i < segment.Bytes.size(); i++)
        {
            m_bytestreamToUmp.bytestreamParse(segment.Bytes[i]);

            if (i == segment.Bytes.size() - 1)
            {
                // flush any partial SysEx into a UMP but stay in the SysEx state, because the
                // rest of the transfer arrives in a later segment or a later BLE packet
                m_bytestreamToUmp.dumpSysex7State(false);
            }

            while (m_bytestreamToUmp.availableUMP())
            {
                words.push_back(m_bytestreamToUmp.readUMP());
            }
        }

        if (!words.empty())
        {
            DeliverIncomingMessage(smooth, releaseTimestamp, timestamp, words);
        }
    }
}


_Use_decl_annotations_
void
MidiBleConnection::ProcessIncomingUmpPayload(
    uint8_t const* const bytes,
    size_t const byteCount
)
{
    // the ATT notification payload is UMP data with no header or other framing
    if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
    {
        if (byteCount % sizeof(uint32_t) != 0)
        {
            // One to three bytes at the end are an incomplete UMP. Only that UMP is discarded, so
            // the complete UMPs before it are still delivered.
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"BLE UMP payload is not a whole number of words. Discarding the incomplete UMP at the end of the payload.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt64(static_cast<uint64_t>(byteCount), "byte count")
            );
        }
    }
    else
    {
        if (byteCount % sizeof(uint32_t) != 0)
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"BLE UMP payload is not a whole number of words", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt64(static_cast<uint64_t>(byteCount), "byte count")
            );

            return;
        }
    }

    size_t const wordCount = byteCount / sizeof(uint32_t);

    std::vector<uint32_t> words;
    words.reserve(wordCount);

    for (size_t i = 0; i < wordCount; i++)
    {
        size_t const offset = i * sizeof(uint32_t);

        // each 32-bit UMP word is transmitted big-endian
        words.push_back(
            (static_cast<uint32_t>(bytes[offset]) << 24) |
            (static_cast<uint32_t>(bytes[offset + 1]) << 16) |
            (static_cast<uint32_t>(bytes[offset + 2]) << 8) |
            static_cast<uint32_t>(bytes[offset + 3]));
    }

    // A malformed UMP invalidates everything behind it in the same payload, because without a
    // valid length there is no way to find the next message boundary.
    size_t validWordCount{ 0 };

    while (validWordCount < words.size())
    {
        auto const messageWordCount = internal::GetUmpLengthInMidiWordsFromFirstWord(words[validWordCount]);

        if (messageWordCount == 0 || validWordCount + messageWordCount > words.size())
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Incomplete UMP in BLE payload. Discarding it and the remainder of the payload.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id")
            );

            break;
        }

        validWordCount += messageWordCount;
    }

    if (validWordCount == 0)
    {
        return;
    }

    auto const arrivalTimestamp = internal::GetCurrentMidiTimestamp();

    if (m_isPeripheral)
    {
        // The Central's questions to this PC as a UMP Endpoint are answered here and go no further
        words.resize(validWordCount);
        AnswerPeripheralStreamRequests(words);
        validWordCount = words.size();

        if (validWordCount == 0)
        {
            return;
        }
    }

    if (!m_isPeripheral)
    {
        // TEMPORARY. Remove with the function. See its definition.
        UpdateJrStateFromEndpointStreamConfigurationNotifications(words.data(), validWordCount);
    }

    // JR Clock and JR Timestamp messages stop here. They describe this BLE link, not the music,
    // so applications get the timing they carry rather than the messages themselves. A device
    // which sends them before negotiation, or without agreeing to, is handled the same way.
    std::vector<MidiBleJr::TimestampedRun> runs;
    std::vector<int64_t> clockSenderTicks;

    m_incomingJrDecoder.DecodePayload(
        words.data(),
        validWordCount,
        arrivalTimestamp,
        internal::GetMidiTimestampFrequency(),
        runs,
        &clockSenderTicks);

    UpdateUmpIncomingTimestampSource(arrivalTimestamp);

    // Smoothing lines the device's JR Clock up with ours from the JR Clocks themselves. Each one
    // waits a different time for its connection event, and the startup burst a device sends when
    // JR starts gives enough of them to begin within about a tenth of a second.
    auto const smooth = RefreshIncomingTimingSetting();
    auto const ticksPerMillisecond = MidiTimestampTicksPerMillisecond();
    bool smoothing{ false };
    std::vector<uint64_t> releaseTimestamps;

    if (smooth)
    {
        if (m_incomingJrDecoder.ClockGeneration() != m_incomingSmootherClockGeneration)
        {
            m_incomingSmoother.ResetClock();
            m_incomingSmootherClockGeneration = m_incomingJrDecoder.ClockGeneration();
        }

        m_incomingSmoother.SetConnectionIntervalMicroseconds(
            static_cast<uint32_t>(m_connectionIntervalUnits.load()) * MIDI_BLE_CONNECTION_INTERVAL_UNIT_MICROSECONDS);

        for (auto const sender : clockSenderTicks)
        {
            m_incomingSmoother.AddClockSample(sender, arrivalTimestamp, ticksPerMillisecond);
        }

        bool everyRunHasSenderTime = !runs.empty();
        std::vector<int64_t> senderTicks;
        senderTicks.reserve(runs.size());

        for (auto const& run : runs)
        {
            everyRunHasSenderTime = everyRunHasSenderTime && run.HasSenderTime;
            senderTicks.push_back(run.SenderLocalTicks);
        }

        if (runs.empty())
        {
            // only JR messages, which are consumed here
        }
        else if (everyRunHasSenderTime && m_incomingJrDecoder.ClockIsUsable())
        {
            smoothing = m_incomingSmoother.ProcessPacket(
                senderTicks,
                arrivalTimestamp,
                true,
                ticksPerMillisecond,
                releaseTimestamps,
                false);
        }
        else if (!m_incomingJrDecoder.ClockIsUsable())
        {
            // no usable clock, so there's nothing to line up with
            m_incomingSmoother.ProcessPacket(senderTicks, arrivalTimestamp, false, ticksPerMillisecond, releaseTimestamps);
        }
        else
        {
            // A message with no JR Timestamp of its own. It goes as it arrives, without losing
            // what has been learned about the clock.
            m_incomingSmoother.ReleaseAtArrival(runs.size(), arrivalTimestamp, releaseTimestamps);
        }

        m_incomingSmoothingDelayTicks.store(m_incomingSmoother.DelayTicks());
    }
    else
    {
        m_incomingSmoothingDelayTicks.store(0);
    }

    for (size_t runIndex = 0; runIndex < runs.size(); runIndex++)
    {
        auto& run = runs[runIndex];

        if (run.Words.empty())
        {
            continue;
        }

        // When smoothing, the timestamp is the release time, as for BLE MIDI 1.0
        auto const timestamp = smoothing ? releaseTimestamps[runIndex] : run.Timestamp;
        auto const releaseTimestamp = smooth && runIndex < releaseTimestamps.size() ?
            releaseTimestamps[runIndex] : arrivalTimestamp;

        DeliverIncomingMessage(smoothing, releaseTimestamp, timestamp, run.Words);
    }
}


// TEMPORARY: this function and its call site in ProcessIncomingUmpPayload exist because this
// transport ships separately from Windows and can run against any midisrv. Before the midisrv fix
// gated by Feature_Servicing_MIDI2StreamConfigurationFromEndpoint, midisrv records the JR settings
// it asked for even when the device turned them down, so its endpoint properties cannot be trusted
// for JR. The device's own Stream Configuration Notification is the final word on what it agreed
// to (UMP section 7.1.6), so the transport reads that directly as it passes through.
//
// Once every Windows release this transport supports has the fixed midisrv, take the negotiated
// state from midisrv instead and remove this function and its call site under a new servicing
// gate. Nothing else depends on how the state is learned: the rest of the transport reads only
// m_sendJrToDevice and the m_endpointStreamConfiguration members this sets.
//
// Only the Central role negotiates through the service. As a Peripheral, Windows answers the remote
// Central's negotiation itself, in AnswerPeripheralStreamRequests.
_Use_decl_annotations_
void
MidiBleConnection::UpdateJrStateFromEndpointStreamConfigurationNotifications(
    uint32_t const* const words,
    size_t const wordCount
)
{
    if (words == nullptr)
    {
        return;
    }

    for (size_t i = 0; i < wordCount; )
    {
        auto const messageWordCount = internal::GetUmpLengthInMidiWordsFromFirstWord(words[i]);

        if (messageWordCount == 0 || i + messageWordCount > wordCount)
        {
            break;
        }

        if (MidiBleJr::IsStreamConfigurationNotification(words[i]))
        {
            auto const configuration = MidiBleJr::ParseStreamConfigurationNotification(words[i]);

            m_endpointStreamConfiguration = configuration;
            m_endpointStreamConfigurationTimestamp = internal::GetCurrentMidiTimestamp();
            m_haveEndpointStreamConfiguration = true;

            bool const sendJr = configuration.EndpointReceivesJr && m_jrClockThreadRunning.load();
            bool const wasSending = m_sendJrToDevice.exchange(sendJr);

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Device declared its stream configuration", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt8(configuration.Protocol, "protocol"),
                TraceLoggingBool(configuration.EndpointReceivesJr, "device receives JR"),
                TraceLoggingBool(configuration.EndpointSendsJr, "device sends JR")
            );

            if (sendJr && !wasSending)
            {
                // JR was just agreed, so the startup burst goes out now
                RestartJrClockSchedule();
            }
        }

        i += messageWordCount;
    }
}


_Use_decl_annotations_
void
MidiBleConnection::AnswerPeripheralStreamRequests(std::vector<uint32_t>& words)
{
    // Receiving JR needs nothing more than the decoder, which is always there. Sending it needs the
    // JR Clock schedule running.
    m_streamResponder.SetJrCapabilities(true, m_jrClockThreadRunning.load());

    std::vector<uint32_t> forward;
    std::vector<uint32_t> replies;

    bool const changed = m_streamResponder.ProcessPayload(words.data(), words.size(), forward, replies);

    // Queued before anything this changes, so the Central has the Stream Configuration
    // Notification before the first JR message goes out
    if (!replies.empty())
    {
        QueueRawUmpPackets(replies);
    }

    if (changed)
    {
        bool const sendJr = m_streamResponder.SendsJr() && m_jrClockThreadRunning.load();
        bool const wasSending = m_sendJrToDevice.exchange(sendJr);

        // Seen from the Central's side, which is how the Central role records it too
        m_endpointStreamConfiguration.Protocol = m_streamResponder.Protocol();
        m_endpointStreamConfiguration.EndpointSendsJr = m_streamResponder.ReceivesJr();
        m_endpointStreamConfiguration.EndpointReceivesJr = sendJr;
        m_endpointStreamConfigurationTimestamp = internal::GetCurrentMidiTimestamp();
        m_haveEndpointStreamConfiguration = true;

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Agreed a stream configuration with the remote Central", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt8(m_streamResponder.Protocol(), "protocol"),
            TraceLoggingBool(m_streamResponder.ReceivesJr(), "this PC receives JR"),
            TraceLoggingBool(sendJr, "this PC sends JR")
        );

        if (sendJr && !wasSending)
        {
            RestartJrClockSchedule();
        }
    }

    words.swap(forward);
}


_Use_decl_annotations_
void
MidiBleConnection::QueueRawUmpPackets(std::vector<uint32_t> const& words)
{
    // Stream messages, which carry no JR Timestamp. Whole UMPs only, never split across packets.
    auto const maxPayloadByteCount = (std::max)(MaxAttPayloadByteCount(), MidiBleJr::WordByteCount * 4);

    std::vector<std::vector<uint8_t>> packets;
    std::vector<uint8_t> current;

    for (size_t i = 0; i < words.size(); )
    {
        auto const messageWordCount = (std::min<size_t>)(MidiBleJr::GetUmpWordCount(words[i]), words.size() - i);
        auto const messageByteCount = messageWordCount * MidiBleJr::WordByteCount;

        if (!current.empty() && current.size() + messageByteCount > maxPayloadByteCount)
        {
            packets.push_back(std::move(current));
            current.clear();
        }

        for (size_t w = 0; w < messageWordCount; w++)
        {
            MidiBleJr::OutgoingPacketBuilder::AppendWordBigEndian(current, words[i + w]);
        }

        i += messageWordCount;
    }

    if (!current.empty())
    {
        packets.push_back(std::move(current));
    }

    QueueOutgoingPackets(std::move(packets));
}


_Use_decl_annotations_
void
MidiBleConnection::SetConnectionIntervalUnits(uint16_t const intervalUnits) noexcept
{
    if (m_connectionIntervalUnits.exchange(intervalUnits) == intervalUnits)
    {
        return;
    }

    // A new interval means the clocks now land at different points in it, so the other side gets
    // a fresh startup burst
    if (m_sendJrToDevice.load())
    {
        RestartJrClockSchedule();
    }
}


_Use_decl_annotations_
void
MidiBleConnection::UpdateUmpIncomingTimestampSource(uint64_t const localArrivalTimestamp)
{
    auto source = MidiBleProtocol::TimestampSource::Unknown;

    if (m_incomingSmoother.GaveUp() || m_incomingJrDecoder.TimestampsAreFutureDated())
    {
        // the JR Clock is running, but too unevenly to place messages in time with, or the
        // device's timestamps were later than its own clock
        source = MidiBleProtocol::TimestampSource::ArrivalTime;
    }
    else if (m_incomingJrDecoder.ClockIsUsable())
    {
        source = MidiBleProtocol::TimestampSource::Device;
    }
    else if (m_incomingJrDecoder.ClockIsStalled() || m_incomingJrDecoder.ClockIsStale())
    {
        source = MidiBleProtocol::TimestampSource::ArrivalTime;
    }
    else if (m_haveEndpointStreamConfiguration)
    {
        if (!m_endpointStreamConfiguration.EndpointSendsJr)
        {
            // Never agreed to send JR, so there is nothing to place messages in time with. This
            // is the same report as a BLE MIDI 1.0 device whose clock does not run.
            source = MidiBleProtocol::TimestampSource::ArrivalTime;
        }
        else if (!m_incomingJrDecoder.HaveSeenClock() &&
                 localArrivalTimestamp > m_endpointStreamConfigurationTimestamp &&
                 localArrivalTimestamp - m_endpointStreamConfigurationTimestamp >
                    static_cast<uint64_t>(MidiBleJr::ClockStaleMilliseconds) * MidiTimestampTicksPerMillisecond())
        {
            // agreed to send JR, then never sent a clock
            source = MidiBleProtocol::TimestampSource::ArrivalTime;
        }
    }

    m_incomingTimestampSource.store(static_cast<uint8_t>(source));
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::SendUmpWordsToCallback(
    uint32_t const* const words,
    size_t const wordCount,
    uint64_t const timestamp
)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, words);
    RETURN_HR_IF(E_INVALIDARG, wordCount == 0);

    // counted here because it is the one place both the MIDI 1.0 and the UMP path pass through
    for (size_t i = 0; i < wordCount; )
    {
        auto const messageWordCount = internal::GetUmpLengthInMidiWordsFromFirstWord(words[i]);

        if (messageWordCount == 0 || i + messageWordCount > wordCount)
        {
            break;
        }

        m_messagesReceived++;
        i += messageWordCount;
    }

    wil::com_ptr_nothrow<IMidiCallback> callback{ nullptr };
    LONGLONG callbackContext{ 0 };

    {
        auto lock = m_callbackLock.lock_exclusive();

        if (m_callback == nullptr)
        {
            // The message counters increment above this point, so without this a device which is
            // clearly sending looks identical to one whose messages are being lost further down.
            if (!m_reportedMissingCallback.exchange(true))
            {
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Discarding incoming messages because no MIDI callback is connected to this BLE connection", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                    TraceLoggingUInt64(m_messagesReceived.load(), "messages received")
                );
            }

            return S_FALSE;
        }

        // Kept alive by this reference so the lock can be dropped before calling out. Removing an
        // endpoint re-enters synchronously through the bidi's Shutdown, which disconnects the
        // callback and would deadlock on this same non-recursive lock.
        callback = m_callback;
        callbackContext = m_callbackContext;
    }

    RETURN_IF_FAILED(callback->Callback(
        MessageOptionFlags_None,
        const_cast<uint32_t*>(words),
        static_cast<UINT>(wordCount * sizeof(uint32_t)),
        static_cast<LONGLONG>(timestamp),
        callbackContext));

    return S_OK;
}


double
MidiBleConnection::IncomingSmoothingDelayMilliseconds() const noexcept
{
    return static_cast<double>(m_incomingSmoothingDelayTicks.load()) / static_cast<double>(MidiTimestampTicksPerMillisecond());
}


bool
MidiBleConnection::RefreshIncomingTimingSetting()
{
    // Checked per packet, so the setting itself is only read when something changed
    auto const generation = TransportState::Current().GetIncomingTimingGeneration();

    if (m_haveIncomingTimingGeneration && generation == m_incomingTimingGeneration)
    {
        return m_smoothIncoming;
    }

    m_haveIncomingTimingGeneration = true;
    m_incomingTimingGeneration = generation;

    auto const smooth =
        m_releaseThreadRunning.load() &&
        TransportState::Current().GetEffectiveIncomingTiming(m_deviceId) == MidiBleProtocol::IncomingTiming::Smooth;

    if (smooth != m_smoothIncoming)
    {
        // Starts over either way. Anything learned before smoothing was switched off is stale.
        m_incomingSmoother.Reset();
        m_incomingSmootherClockGeneration = IncomingClockGeneration();
        m_smoothIncoming = smooth;

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Incoming timing changed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingBool(smooth, "smooth")
        );
    }

    return m_smoothIncoming;
}


_Use_decl_annotations_
void
MidiBleConnection::DeliverIncomingMessage(
    bool const smoothing,
    uint64_t const releaseTimestamp,
    uint64_t const timestamp,
    std::vector<uint32_t>& words
)
{
    auto deliveredTimestamp = timestamp < m_lastIncomingTimestamp ? m_lastIncomingTimestamp : timestamp;
    m_lastIncomingTimestamp = deliveredTimestamp;

    bool queued{ false };

    if (m_releaseThreadRunning.load())
    {
        auto lock = m_releaseQueueLock.lock_exclusive();

        if (m_releaseStop)
        {
            // shutting down, and the callback is already gone
            return;
        }

        // A message delivered directly while others still wait would overtake them, which is
        // what happens otherwise just after smoothing is switched off.
        if (smoothing || !m_releaseQueue.empty() || m_releaseInProgress)
        {
            if (m_releaseQueue.size() >= MaxQueuedIncomingMessages)
            {
                // Far more than any real device could have waiting, so let everything go rather
                // than grow without limit.
                m_releaseAllNow = true;
            }

            m_releaseQueue.push_back({ smoothing ? releaseTimestamp : 0, deliveredTimestamp, std::move(words) });
            queued = true;
        }
    }

    if (queued)
    {
        m_releaseWakeup.SetEvent();

        return;
    }

    // Delivered now, so it can't carry a time which hasn't happened yet. That only matters if the
    // release thread has stopped while smoothing is on; otherwise the time is already in the past.
    auto const now = internal::GetCurrentMidiTimestamp();

    if (deliveredTimestamp > now)
    {
        deliveredTimestamp = now;
        m_lastIncomingTimestamp = now;
    }

    LOG_IF_FAILED(SendUmpWordsToCallback(words.data(), words.size(), deliveredTimestamp));
}


HRESULT
MidiBleConnection::StartIncomingReleaseThread()
{
    RETURN_IF_FAILED(m_releaseWakeup.create(wil::EventOptions::None));

    // An ordinary timer is less accurate but still works, so it is the fallback
    m_releaseTimer.reset(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));

    if (!m_releaseTimer)
    {
        m_releaseTimer.reset(CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS));
    }

    RETURN_LAST_ERROR_IF(!m_releaseTimer);

    try
    {
        m_releaseThread = std::jthread([weakThis = weak_from_this()](std::stop_token stopToken)
            {
                // An exception leaving a jthread body terminates the whole service
                try
                {
                    if (auto self = weakThis.lock())
                    {
                        LOG_IF_FAILED(self->IncomingReleaseWorker(stopToken));

                        // Anything arriving from now on is delivered directly instead
                        self->m_releaseThreadRunning = false;
                    }
                }
                CATCH_LOG();
            });
    }
    CATCH_RETURN();

    m_releaseThreadRunning = true;

    return S_OK;
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::IncomingReleaseWorker(std::stop_token stopToken)
{
    // The scheduler transform's worker does the same, for the same reason: a late wake is a late message
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    auto const frequency = internal::GetMidiTimestampFrequency();
    auto const ticksPerMillisecond = MidiTimestampTicksPerMillisecond();
    uint64_t const timerOvershootTicks = (ReleaseTimerOvershootMicroseconds * ticksPerMillisecond) / 1000;
    uint64_t const spinTicks = (ReleaseSpinMicroseconds * ticksPerMillisecond) / 1000;

    HANDLE const waitHandles[] = { m_releaseWakeup.get(), m_releaseTimer.get() };

    while (!stopToken.stop_requested() && !m_shutdown.load())
    {
        PendingIncomingMessage message{};
        bool haveMessage{ false };
        bool queueEmpty{ false };
        uint64_t waitTicks{ 0 };

        {
            auto lock = m_releaseQueueLock.lock_exclusive();

            m_releaseInProgress = false;

            if (m_releaseStop)
            {
                break;
            }

            if (m_releaseQueue.empty())
            {
                m_releaseAllNow = false;
                queueEmpty = true;
            }
            else
            {
                auto const now = internal::GetCurrentMidiTimestamp();
                auto& front = m_releaseQueue.front();

                if (m_releaseAllNow || front.ReleaseTimestamp <= now)
                {
                    message = std::move(front);
                    m_releaseQueue.pop_front();
                    m_releaseInProgress = true;
                    haveMessage = true;

                    // Only possible when everything is released early. A client must never be
                    // handed a time which hasn't happened yet.
                    if (message.Timestamp > now)
                    {
                        message.Timestamp = now;
                    }
                }
                else
                {
                    waitTicks = front.ReleaseTimestamp - now;
                }
            }
        }

        if (haveMessage)
        {
            LOG_IF_FAILED(SendUmpWordsToCallback(message.Words.data(), message.Words.size(), message.Timestamp));

            continue;
        }

        if (queueEmpty)
        {
            // Auto-reset, so a message queued after the lock was dropped has already signaled it
            WaitForSingleObject(m_releaseWakeup.get(), INFINITE);

            continue;
        }

        if (waitTicks <= spinTicks)
        {
            // Too short for the timer, which typically wakes about half a millisecond late
            auto const due = internal::GetCurrentMidiTimestamp() + waitTicks;

            while (internal::GetCurrentMidiTimestamp() < due && !m_shutdown.load())
            {
                YieldProcessor();
            }

            continue;
        }

        // Aimed early by how late the timer usually wakes, and whatever is left is spun above
        uint64_t const aimTicks = waitTicks > timerOvershootTicks + spinTicks ?
            waitTicks - timerOvershootTicks :
            waitTicks - spinTicks;

        LARGE_INTEGER dueTime{};
        dueTime.QuadPart = -static_cast<LONGLONG>((std::max<uint64_t>)((aimTicks * 10'000'000ULL) / frequency, 1));

        if (SetWaitableTimer(m_releaseTimer.get(), &dueTime, 0, nullptr, nullptr, FALSE))
        {
            WaitForMultipleObjects(ARRAYSIZE(waitHandles), waitHandles, FALSE, INFINITE);
        }
        else
        {
            WaitForSingleObject(m_releaseWakeup.get(), static_cast<DWORD>((std::max<uint64_t>)(aimTicks / ticksPerMillisecond, 1)));
        }
    }

    return S_OK;
}


void
MidiBleConnection::ReleaseQueuedIncomingMessagesNow() noexcept
{
    {
        auto lock = m_releaseQueueLock.lock_exclusive();

        if (m_releaseQueue.empty())
        {
            return;
        }

        m_releaseAllNow = true;
    }

    if (m_releaseWakeup)
    {
        m_releaseWakeup.SetEvent();
    }
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::QueueMidiMessagesToSendToDevice(
    void const* const data,
    uint32_t const byteCount
)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, data);
    RETURN_HR_IF(E_INVALIDARG, byteCount < sizeof(uint32_t));
    RETURN_HR_IF(E_INVALIDARG, byteCount % sizeof(uint32_t) != 0);
    RETURN_HR_IF(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED), m_shutdown.load());

    auto const words = static_cast<uint32_t const*>(data);
    auto const wordCount = byteCount / sizeof(uint32_t);

    auto lock = m_outgoingTranslationLock.lock_exclusive();

    if (m_protocol == MidiBleProtocol::Protocol::Midi2Ump)
    {
        BuildOutgoingUmpPackets(words, wordCount);
    }
    else
    {
        BuildOutgoingMidi1Packets(words, wordCount);
    }

    return S_OK;
}


_Use_decl_annotations_
void
MidiBleConnection::BuildOutgoingMidi1Packets(
    uint32_t const* const words,
    size_t const wordCount
)
{
    auto const nowMilliseconds = internal::ConvertTimestampToWholeMilliseconds(
        internal::GetCurrentMidiTimestamp(),
        internal::GetMidiTimestampFrequency());

    auto const timestamp = static_cast<uint16_t>(nowMilliseconds & MidiBleMidi1::TimestampMask);

    m_outgoingPacketBuilder.SetMaxPacketByteCount(MaxAttPayloadByteCount());

    std::vector<uint8_t> messageBytes;

    size_t index{ 0 };

    while (index < wordCount)
    {
        auto const messageWordCount = internal::GetUmpLengthInMidiWordsFromFirstWord(words[index]);

        if (messageWordCount == 0 || index + messageWordCount > wordCount)
        {
            // an incomplete message leaves the translator with no way to find the next boundary
            m_umpToBytestream.resetBuffer();
            break;
        }

        for (uint8_t i = 0; i < messageWordCount; i++)
        {
            m_umpToBytestream.UMPStreamParse(words[index + i]);
        }

        messageBytes.clear();

        while (m_umpToBytestream.availableBS())
        {
            messageBytes.push_back(m_umpToBytestream.readBS());
        }

        if (!messageBytes.empty())
        {
            m_outgoingPacketBuilder.AppendMessage(messageBytes.data(), messageBytes.size(), timestamp);
            m_messagesSent++;
        }

        index += messageWordCount;
    }

    QueueOutgoingPackets(m_outgoingPacketBuilder.TakePackets());
}


_Use_decl_annotations_
void
MidiBleConnection::BuildOutgoingUmpPackets(
    uint32_t const* const words,
    size_t const wordCount
)
{
    bool const sendJr = m_sendJrToDevice.load();
    auto const payloadByteCount = MaxAttPayloadByteCount();

    // BLE MIDI 2.0 requires both ends to support at least this payload for UMP. Below it the link
    // still works, with smaller packets. Judged only once the device has sent something, by which
    // time the MTU exchange is done.
    if (payloadByteCount < MinimumUmpAttPayloadByteCount &&
        m_packetsReceived.load() > 0 &&
        !m_reportedSmallUmpPayload.exchange(true))
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"The UMP link negotiated an ATT payload smaller than BLE MIDI 2.0 requires", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt64(static_cast<uint64_t>(payloadByteCount), "payload bytes"),
            TraceLoggingUInt64(static_cast<uint64_t>(MinimumUmpAttPayloadByteCount), "required payload bytes")
        );
    }

    m_outgoingUmpPacketBuilder.SetMaxPayloadByteCount(payloadByteCount);
    m_outgoingUmpPacketBuilder.SetJrEnabled(sendJr);

    // The service hands messages over when they are due, so they are stamped with the time they
    // arrive here. Messages handed over together share one JR tick and one JR Timestamp.
    auto const jrTime = MidiBleJr::LocalTimestampToJrTime(
        internal::GetCurrentMidiTimestamp(),
        internal::GetMidiTimestampFrequency());

    size_t index{ 0 };

    while (index < wordCount)
    {
        auto const messageWordCount = internal::GetUmpLengthInMidiWordsFromFirstWord(words[index]);

        if (messageWordCount == 0 || index + messageWordCount > wordCount)
        {
            break;
        }

        // An application's own JR messages are dropped here. Only the transport can time them
        // against this link.
        if (m_outgoingUmpPacketBuilder.AppendMessage(words + index, messageWordCount, jrTime))
        {
            m_messagesSent++;
        }

        index += messageWordCount;
    }

    auto packets = m_outgoingUmpPacketBuilder.TakePackets();

    QueueOutgoingPackets(std::move(packets));
}


_Use_decl_annotations_
void
MidiBleConnection::QueueOutgoingPackets(std::vector<std::vector<uint8_t>>&& packets)
{
    if (packets.empty())
    {
        return;
    }

    size_t droppedPacketCount{ 0 };

    {
        auto lock = m_outgoingQueueLock.lock_exclusive();

        for (auto& packet : packets)
        {
            if (m_outgoingPackets.size() >= MaxOutgoingPacketQueueDepth)
            {
                m_outgoingPackets.pop_front();
                droppedPacketCount++;
            }

            m_outgoingPackets.push_back(std::move(packet));
        }
    }

    if (droppedPacketCount > 0)
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Outgoing BLE MIDI queue is full. Oldest packets dropped.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_deviceId.c_str(), "device id"),
            TraceLoggingUInt64(static_cast<uint64_t>(droppedPacketCount), "dropped packet count")
        );
    }

    m_outgoingWakeup.Signal();
}


HRESULT
MidiBleConnection::StartJrClockThread()
{
    RETURN_IF_FAILED(m_jrClockWakeup.create(wil::EventOptions::None));

    // An ordinary timer is less accurate but still works, so it is the fallback
    m_jrClockTimer.reset(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));

    if (!m_jrClockTimer)
    {
        m_jrClockTimer.reset(CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS));
    }

    RETURN_LAST_ERROR_IF(!m_jrClockTimer);

    try
    {
        m_jrClockThread = std::jthread([weakThis = weak_from_this()](std::stop_token stopToken)
            {
                // An exception leaving a jthread body terminates the whole service
                try
                {
                    if (auto self = weakThis.lock())
                    {
                        LOG_IF_FAILED(self->JrClockWorker(stopToken));

                        // Without clocks, JR must not be sent at all
                        self->m_jrClockThreadRunning = false;
                        self->m_sendJrToDevice = false;
                    }
                }
                CATCH_LOG();
            });
    }
    CATCH_RETURN();

    m_jrClockThreadRunning = true;

    return S_OK;
}


void
MidiBleConnection::RestartJrClockSchedule() noexcept
{
    m_jrClockRestartPending = true;

    if (m_jrClockWakeup)
    {
        m_jrClockWakeup.SetEvent();
    }
}


void
MidiBleConnection::QueueJrClock()
{
    // The time is a placeholder. The writer reads the clock just before the write, so the JR
    // Clock says when it was really handed to Bluetooth and is never later than that.
    std::vector<std::vector<uint8_t>> packets;
    packets.push_back(MidiBleJr::OutgoingPacketBuilder::BuildClockOnlyPacket(0));

    QueueOutgoingPackets(std::move(packets));
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::JrClockWorker(std::stop_token stopToken)
{
    auto const frequency = internal::GetMidiTimestampFrequency();

    MidiBleJr::ClockSchedule schedule{};
    HANDLE const waitHandles[] = { m_jrClockWakeup.get(), m_jrClockTimer.get() };

    while (!stopToken.stop_requested() && !m_shutdown.load())
    {
        if (!m_sendJrToDevice.load())
        {
            schedule.Stop();

            // Auto-reset, and set whenever JR is agreed, so this can't sleep through it
            WaitForSingleObject(m_jrClockWakeup.get(), INFINITE);

            continue;
        }

        auto now = internal::GetCurrentMidiTimestamp();

        if (!schedule.IsRunning() || m_jrClockRestartPending.exchange(false))
        {
            auto const intervalMicroseconds =
                static_cast<uint32_t>(m_connectionIntervalUnits.load()) * MIDI_BLE_CONNECTION_INTERVAL_UNIT_MICROSECONDS;

            schedule.Start(now, intervalMicroseconds, frequency);

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Starting the JR Clock schedule with a startup burst", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                TraceLoggingUInt32(intervalMicroseconds, "connection interval microseconds"),
                TraceLoggingUInt32(schedule.PeriodMicroseconds(), "clock period microseconds")
            );
        }

        auto const due = schedule.NextDueTicks();

        if (now >= due)
        {
            QueueJrClock();
            schedule.Advance(internal::GetCurrentMidiTimestamp());

            continue;
        }

        LARGE_INTEGER dueTime{};
        dueTime.QuadPart = -static_cast<LONGLONG>((std::max<uint64_t>)(((due - now) * 10'000'000ULL) / frequency, 1));

        if (SetWaitableTimer(m_jrClockTimer.get(), &dueTime, 0, nullptr, nullptr, FALSE))
        {
            WaitForMultipleObjects(ARRAYSIZE(waitHandles), waitHandles, FALSE, INFINITE);
        }
        else
        {
            WaitForSingleObject(m_jrClockWakeup.get(), static_cast<DWORD>((std::max<uint64_t>)(((due - now) * 1000) / frequency, 1)));
        }
    }

    return S_OK;
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::WriterWorker(std::stop_token stopToken)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        // COM calls made from this thread fail CO_E_NOTINITIALIZED without this
        winrt::init_apartment();

        // Without this the thread parks in wait() and never sees the stop request, so the jthread
        // destructor's join would hang forever. It signals under the queue lock: see
        // MidiBleWorkerWakeup for why a stop raised outside it can be lost.
        std::stop_callback wakeOnStop{ stopToken, [this]() { m_outgoingWakeup.SignalStop(m_outgoingQueueLock); } };

        while (!stopToken.stop_requested() && !m_shutdown.load())
        {
            try
            {
                std::vector<uint8_t> packet;
                bool havePacket{ false };
                bool renewSubscription{ false };
                bool stopping{ false };
                DWORD waitMilliseconds{ INFINITE };

                {
                    auto lock = m_outgoingQueueLock.lock_exclusive();

                    if (m_subscriptionRenewalPending)
                    {
                        auto const now = GetTickCount64();

                        if (now >= m_nextSubscriptionRenewalTickCount)
                        {
                            renewSubscription = true;
                        }
                        else
                        {
                            waitMilliseconds = static_cast<DWORD>(m_nextSubscriptionRenewalTickCount - now);
                        }
                    }

                    // A due renewal goes ahead of any packet, because nothing the device sends
                    // arrives until it is done
                    if (!renewSubscription)
                    {
                        if (!m_outgoingPackets.empty())
                        {
                            packet = std::move(m_outgoingPackets.front());
                            m_outgoingPackets.pop_front();
                            havePacket = true;
                        }
                        else
                        {
                            stopping = !m_outgoingWakeup.PrepareToSleep(stopToken.stop_requested() || m_shutdown.load());
                        }
                    }
                }

                if (stopping)
                {
                    break;
                }

                if (renewSubscription)
                {
                    RenewNotificationSubscription();
                }
                else if (havePacket)
                {
                    // A JR Clock queued on its own says when it really leaves, so its time is read
                    // here rather than when it was queued
                    if (m_protocol == MidiBleProtocol::Protocol::Midi2Ump && packet.size() == MidiBleJr::WordByteCount)
                    {
                        uint32_t const word =
                            (static_cast<uint32_t>(packet[0]) << 24) | (static_cast<uint32_t>(packet[1]) << 16) |
                            (static_cast<uint32_t>(packet[2]) << 8) | static_cast<uint32_t>(packet[3]);

                        if (MidiBleJr::IsJrClock(word))
                        {
                            packet = MidiBleJr::OutgoingPacketBuilder::BuildClockOnlyPacket(
                                MidiBleJr::LocalTimestampToJrTime(
                                    internal::GetCurrentMidiTimestamp(),
                                    internal::GetMidiTimestampFrequency()));
                        }
                    }

                    LOG_IF_FAILED(WritePacketToDevice(packet));
                }
                else
                {
                    m_outgoingWakeup.Sleep(waitMilliseconds);
                }
            }
            // One bad iteration must not end the worker. An exception leaving this thread
            // would terminate the service, and returning would stop all further work.
            catch (...)
            {
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingWideString(L"Exception in worker iteration. Continuing.", MIDI_TRACE_EVENT_MESSAGE_FIELD)
                );
            }
        }

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
MidiBleConnection::WritePacketToDevice(std::vector<uint8_t> const& packet)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        RETURN_HR_IF(S_FALSE, packet.empty());
        RETURN_HR_IF(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED), m_shutdown.load());

        if (m_isPeripheral)
        {
            RETURN_HR_IF_NULL(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED), m_peripheralLink.WritePacket);

            auto const hr = m_peripheralLink.WritePacket(packet);

            if (SUCCEEDED(hr))
            {
                if (hr == S_OK)
                {
                    m_packetsSent++;
                }

                m_lastSendErrorHresult = 0;
            }
            else
            {
                m_lastSendErrorHresult = static_cast<int32_t>(hr);
            }

            return hr;
        }

        auto characteristic = Characteristic();
        RETURN_HR_IF_NULL(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED), characteristic);

        try
        {
            DataWriter writer;
            writer.WriteBytes(winrt::array_view<uint8_t const>(packet));

            // the Central always writes without response. Shutdown joins this thread, so the wait
            // ends as soon as the connection starts shutting down.
            MidiBleUtilities::AwaitOutcome outcome{ };

            auto status = MidiBleUtilities::AwaitWithTimeoutOrAbandon(
                characteristic.WriteValueAsync(writer.DetachBuffer(), gatt::GattWriteOption::WriteWithoutResponse),
                MidiBleUtilities::BleDataOperationTimeoutMilliseconds,
                gatt::GattCommunicationStatus::Unreachable,
                [this]() noexcept { return IsShuttingDownConnection(); },
                outcome);

            // not a send error: the connection is going away, and the writer stops next
            if (outcome.Abandoned)
            {
                return S_FALSE;
            }

            if (status != gatt::GattCommunicationStatus::Success)
            {
                m_lastSendErrorHresult = static_cast<int32_t>(E_FAIL);

                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"BLE MIDI characteristic write failed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(m_deviceId.c_str(), "device id"),
                    TraceLoggingUInt32(static_cast<uint32_t>(status), "gatt communication status")
                );

                return S_FALSE;
            }

            m_packetsSent++;
            m_lastSendErrorHresult = 0;
        }
        catch (...)
        {
            m_lastSendErrorHresult = static_cast<int32_t>(winrt::to_hresult());
            RETURN_CAUGHT_EXCEPTION();
        }

        return S_OK;
    }
    CATCH_RETURN()
}
