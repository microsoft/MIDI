// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================


#include "pch.h"
#include "midi2.BluetoothMidiTransport.h"

using namespace wil;
using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;

namespace
{
    struct BleMidiCharacteristicSelection
    {
        MidiBleProtocol::Protocol Protocol{ MidiBleProtocol::Protocol::Unknown };
        gatt::GattCharacteristic Characteristic{ nullptr };

        MidiBleUtilities::BleGattQueryOutcome Ump{ };
        MidiBleUtilities::BleGattQueryOutcome Midi1{ };

        // Every characteristic in the service, asked for only when neither query by UUID found one
        MidiBleUtilities::BleGattQueryOutcome CharacteristicList{ };
        bool FoundInCharacteristicList{ false };
    };

    MidiBleUtilities::BleGattQueryOutcome QueryCharacteristicByUuid(
        _In_ gatt::GattDeviceService const& service,
        _In_ winrt::guid const& uuid,
        _Out_ gatt::GattCharacteristic& characteristic)
    {
        characteristic = nullptr;

        MidiBleUtilities::AwaitOutcome awaitOutcome{ };

        auto const result = MidiBleUtilities::AwaitWithTimeout(
            service.GetCharacteristicsForUuidAsync(uuid, bt::BluetoothCacheMode::Uncached),
            MidiBleUtilities::BleConnectOperationTimeoutMilliseconds,
            gatt::GattCharacteristicsResult{ nullptr },
            awaitOutcome);

        auto outcome = MidiBleUtilities::MakeGattQueryOutcome(awaitOutcome, result);

        if (outcome.Succeeded())
        {
            auto const characteristics = result.Characteristics();

            outcome.ResultCount = characteristics.Size();

            if (outcome.ResultCount > 0)
            {
                characteristic = characteristics.GetAt(0);
            }
        }

        return outcome;
    }

    // BLE MIDI 2.0 section 3.3: a Central which discovers both Characteristics subscribes to the
    // UMP Characteristic. A Peripheral rejects a subscription to the second one anyway, so this
    // is also the only order that can succeed.
    BleMidiCharacteristicSelection SelectPreferredMidiCharacteristic(
        _In_ bt::BluetoothLEDevice const& bleDevice,
        _In_ gatt::GattDeviceService const& service)
    {
        BleMidiCharacteristicSelection selection{};

        if (service == nullptr)
        {
            return selection;
        }

        winrt::guid const umpCharacteristicUuid{ MidiBleProtocol::Midi2UmpCharacteristicUuid };
        winrt::guid const midi1CharacteristicUuid{ MidiBleProtocol::Midi1DataIoCharacteristicUuid };

        gatt::GattCharacteristic characteristic{ nullptr };

        selection.Ump = QueryCharacteristicByUuid(service, umpCharacteristicUuid, characteristic);

        if (characteristic != nullptr)
        {
            selection.Protocol = MidiBleProtocol::Protocol::Midi2Ump;
            selection.Characteristic = characteristic;

            return selection;
        }

        // An unreachable device, a timeout or an ATT error would only repeat on the next query
        if (!selection.Ump.FailedOrFoundNothing())
        {
            return selection;
        }

        selection.Midi1 = QueryCharacteristicByUuid(service, midi1CharacteristicUuid, characteristic);

        if (characteristic != nullptr)
        {
            selection.Protocol = MidiBleProtocol::Protocol::Midi1;
            selection.Characteristic = characteristic;

            return selection;
        }

        // The same fallback as the service lookup, under the same rule
        if (!selection.Midi1.FailedOrFoundNothing() ||
            MidiBleUtilities::IsShuttingDown() ||
            !MidiBleUtilities::IsLinkConnected(bleDevice))
        {
            return selection;
        }

        try
        {
            MidiBleUtilities::AwaitOutcome awaitOutcome{ };

            auto const result = MidiBleUtilities::AwaitWithTimeout(
                service.GetCharacteristicsAsync(bt::BluetoothCacheMode::Uncached),
                MidiBleUtilities::BleConnectOperationTimeoutMilliseconds,
                gatt::GattCharacteristicsResult{ nullptr },
                awaitOutcome);

            selection.CharacteristicList = MidiBleUtilities::MakeGattQueryOutcome(awaitOutcome, result);

            if (selection.CharacteristicList.Succeeded())
            {
                gatt::GattCharacteristic midi1Characteristic{ nullptr };

                auto const characteristics = result.Characteristics();

                selection.CharacteristicList.ResultCount = characteristics.Size();

                for (auto const& candidate : characteristics)
                {
                    auto const candidateUuid = candidate.Uuid();

                    if (candidateUuid == umpCharacteristicUuid && selection.Characteristic == nullptr)
                    {
                        selection.Protocol = MidiBleProtocol::Protocol::Midi2Ump;
                        selection.Characteristic = candidate;
                    }
                    else if (candidateUuid == midi1CharacteristicUuid && midi1Characteristic == nullptr)
                    {
                        midi1Characteristic = candidate;
                    }
                }

                if (selection.Characteristic == nullptr && midi1Characteristic != nullptr)
                {
                    selection.Protocol = MidiBleProtocol::Protocol::Midi1;
                    selection.Characteristic = midi1Characteristic;
                }

                selection.FoundInCharacteristicList = selection.Characteristic != nullptr;
            }
        }
        catch (...)
        {
            selection.Protocol = MidiBleProtocol::Protocol::Unknown;
            selection.Characteristic = nullptr;
            selection.FoundInCharacteristicList = false;

            selection.CharacteristicList = MidiBleUtilities::BleGattQueryOutcome{ };
            selection.CharacteristicList.Attempted = true;
            selection.CharacteristicList.Failed = true;
            selection.CharacteristicList.ErrorCode = wil::ResultFromCaughtException();
        }

        return selection;
    }

    // Null when the queries got an answer, which is the only time "not found" is true
    MidiBleUtilities::BleGattQueryOutcome const* FirstUnsuccessfulQuery(
        _In_ BleMidiCharacteristicSelection const& selection) noexcept
    {
        // A complete list is the authority, whatever the queries by UUID said. A failed one proves
        // nothing, so it never replaces their answer.
        if (selection.CharacteristicList.Succeeded())
        {
            return nullptr;
        }

        for (auto const* outcome : { &selection.Ump, &selection.Midi1 })
        {
            if (outcome->Attempted && !outcome->Succeeded())
            {
                return outcome;
            }
        }

        return nullptr;
    }

    // A translated format string can arrive malformed, and a message is never worth failing a connect over
    template <typename TValue>
    winrt::hstring FormatResourceString(
        _In_ UINT const resourceId,
        _In_ TValue const& value)
    {
        auto const format = internal::ResourceGetWString(resourceId);

        try
        {
            return winrt::hstring{ std::vformat(format, std::make_wformat_args(value)) };
        }
        catch (std::format_error const&)
        {
            return winrt::hstring{ format };
        }
    }

    // The ATT error number is the one specific thing a protocol error tells anyone
    winrt::hstring DescribeProtocolError(
        _In_ bool const hasProtocolError,
        _In_ uint8_t const protocolError)
    {
        if (!hasProtocolError)
        {
            return internal::ResourceGetHString(IDS_CONNECT_PROTOCOL_ERROR);
        }

        return FormatResourceString(IDS_CONNECT_PROTOCOL_ERROR_WITH_CODE, static_cast<uint32_t>(protocolError));
    }

    HRESULT DescribeCharacteristicSelectionFailure(
        _In_ BleMidiCharacteristicSelection const& selection,
        _Inout_ winrt::hstring& failureDetail,
        _Inout_ uint32_t& errorCode)
    {
        auto const failure = FirstUnsuccessfulQuery(selection);

        if (failure == nullptr)
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_CHARACTERISTIC_NOT_FOUND);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_MIDI_CHARACTERISTIC_NOT_FOUND;
            return E_NOTFOUND;
        }

        if (failure->RequiresPairing())
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_PAIRING_REQUIRED);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_PAIRING_REQUIRED;
            return HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
        }

        if (failure->Failed)
        {
            failureDetail = FormatResourceString(IDS_CONNECT_CHARACTERISTIC_READ_FAILED, static_cast<uint32_t>(failure->ErrorCode));
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_CALL_FAILED;
            return FAILED(failure->ErrorCode) ? failure->ErrorCode : E_FAIL;
        }

        if (failure->TimedOut || !failure->StatusKnown)
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_CHARACTERISTIC_STOPPED_ANSWERING);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_TIMEOUT;
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }

        switch (failure->Status)
        {
        case gatt::GattCommunicationStatus::Unreachable:
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_CHARACTERISTIC_UNREACHABLE);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_DEVICE_UNREACHABLE;
            break;

        case gatt::GattCommunicationStatus::AccessDenied:
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_CHARACTERISTIC_ACCESS_DENIED);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_ACCESS_DENIED;
            break;

        default:
            failureDetail = DescribeProtocolError(failure->HasProtocolError, failure->ProtocolError);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_PROTOCOL_ERROR;
            break;
        }

        return E_NOTFOUND;
    }

    // Stable across builds, processes and reboots, unlike std::hash. Not used for identity here,
    // only to keep names readable in the instance id.
    std::wstring BuildEndpointDeviceInstanceId(_In_ MidiBleProtocol::DiscoveredDevice const& device)
    {
        // The Bluetooth address is the device's identity, so an endpoint keeps the same device
        // node across disconnects and reconnects and any user configuration survives with it.
        auto readableName = internal::RemoveInvalidSWDUniqueIdCharacters(std::wstring{ device.Name });

        if (readableName.length() > MIDI_BLE_ENDPOINT_INSTANCE_ID_NAME_MAX_CHARS)
        {
            readableName = readableName.substr(0, MIDI_BLE_ENDPOINT_INSTANCE_ID_NAME_MAX_CHARS);
        }

        if (!readableName.empty())
        {
            readableName += L"_";
        }

        return internal::NormalizeDeviceInstanceIdWStringCopy(
            std::wstring{ MIDI_BLE_ENDPOINT_INSTANCE_ID_PREFIX } +
            readableName +
            std::wstring{ device.Id });
    }

    // Kept distinct from the id built for a device this PC connected out to, so the same phone
    // acting in both directions cannot collide on one device node.
    std::wstring BuildPeripheralEndpointDeviceInstanceId(
        _In_ std::wstring const& remoteName,
        _In_ winrt::hstring const& remoteAddress)
    {
        auto readableName = internal::RemoveInvalidSWDUniqueIdCharacters(remoteName);

        if (readableName.length() > MIDI_BLE_ENDPOINT_INSTANCE_ID_NAME_MAX_CHARS)
        {
            readableName = readableName.substr(0, MIDI_BLE_ENDPOINT_INSTANCE_ID_NAME_MAX_CHARS);
        }

        if (!readableName.empty() && !remoteAddress.empty())
        {
            readableName += L"_";
        }

        return internal::NormalizeDeviceInstanceIdWStringCopy(
            std::wstring{ MIDI_BLE_PERIPHERAL_ENDPOINT_INSTANCE_ID_PREFIX } +
            readableName +
            std::wstring{ remoteAddress });
    }

    uint64_t NowInMilliseconds()
    {
        return internal::ConvertTimestampToWholeMilliseconds(
            internal::GetCurrentMidiTimestamp(),
            internal::GetMidiTimestampFrequency());
    }

    // Whether Windows can still hear the device separates "switched off" from "on, but not taking
    // connections", and the two need different advice.
    winrt::hstring DescribeUnreachableDevice(_In_ uint64_t const lastSeenTimestamp)
    {
        auto const now = NowInMilliseconds();

        if (lastSeenTimestamp != 0 && now >= lastSeenTimestamp && now - lastSeenTimestamp <= MIDI_BLE_DEVICE_PRESENT_WITHIN_MS)
        {
            return internal::ResourceGetHString(IDS_CONNECT_UNREACHABLE_BUT_HEARD);
        }

        if (lastSeenTimestamp == 0)
        {
            return internal::ResourceGetHString(IDS_CONNECT_UNREACHABLE_NEVER_HEARD);
        }

        return internal::ResourceGetHString(IDS_CONNECT_UNREACHABLE_NOT_HEARD_RECENTLY);
    }
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::Initialize(
    IMidiDeviceManager* midiDeviceManager,
    IMidiEndpointProtocolManager* midiEndpointProtocolManager
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    try
    {
        // Undone on any failure, so a transport which could not start leaves no thread, watcher or
        // peripheral running and nothing in the TransportState static.
        auto undoOnFailure = wil::scope_exit([&]() noexcept { UndoFailedInitialize(); });

        RETURN_HR_IF(E_INVALIDARG, nullptr == midiDeviceManager);
        RETURN_HR_IF(E_INVALIDARG, nullptr == midiEndpointProtocolManager);

        wil::com_ptr_nothrow<IMidiDeviceManager> deviceManager;
        wil::com_ptr_nothrow<IMidiEndpointProtocolManager> protocolManager;

        RETURN_IF_FAILED(midiDeviceManager->QueryInterface(__uuidof(IMidiDeviceManager), (void**)&deviceManager));
        RETURN_IF_FAILED(midiEndpointProtocolManager->QueryInterface(__uuidof(IMidiEndpointProtocolManager), (void**)&protocolManager));

        {
            auto lock = m_servicePointersLock.lock_exclusive();

            m_midiDeviceManager = std::move(deviceManager);
            m_midiProtocolManager = std::move(protocolManager);
        }

        m_transportId = TRANSPORT_LAYER_GUID;   // this is needed so MidiSrv can instantiate the correct transport

        // The flag outlives a single load, so a transport started again in the same process would
        // otherwise abandon every wait immediately.
        MidiBleUtilities::SetShuttingDown(false);

        RETURN_IF_FAILED(CreateParentDevice());

        // Probed before anything is started, so every later failure can say whether the radio was ever
        // capable of it. A machine with no Bluetooth loads the transport and simply finds nothing.
        auto const radioCapabilities = MidiBleUtilities::ProbeRadioCapabilities();

        TransportState::Current().SetRadioCapabilities(radioCapabilities);

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Bluetooth radio capabilities", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingBool(radioCapabilities.RadioPresent, "radio present"),
            TraceLoggingBool(radioCapabilities.LowEnergySupported, "low energy supported"),
            TraceLoggingBool(radioCapabilities.CentralRoleSupported, "central role supported"),
            TraceLoggingBool(radioCapabilities.PeripheralRoleSupported, "peripheral role supported"),
            TraceLoggingUInt32(radioCapabilities.MaxAdvertisementDataLength, "max advertisement data length")
        );

        RETURN_IF_FAILED(StartBackgroundEndpointCreator());

        // Discovery is pointless without a radio which can act as a central, and starting the watchers
        // anyway would log a failure on every machine which simply has no Bluetooth.
        if (radioCapabilities.CanConnectToDevices())
        {
            // Advertisements are the primary source: they surface unpaired devices too, which is the
            // main gap in the older Windows BLE MIDI 1.0 support. The GATT watcher then fills in the
            // devices Windows already knows about but which are not advertising right now.
            LOG_IF_FAILED(StartAdvertisementWatcher());
            LOG_IF_FAILED(StartGattServiceWatcher());
        }
        else
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"No Bluetooth Low Energy central support, so device discovery was not started", MIDI_TRACE_EVENT_MESSAGE_FIELD)
            );
        }

        // Nothing after this point can fail Initialize. Set before draining the parked
        // configuration, because connecting refuses to run on a manager which is not initialized.
        m_initialized = true;
        undoOnFailure.release();

        if (radioCapabilities.CanConnectToDevices())
        {
            // The configuration file may have been pushed before this point, in which case the device
            // ids are already parked and waiting.
            try
            {
                LOG_IF_FAILED(ConnectConfiguredDevices());
            }
            CATCH_LOG();
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

        return S_OK;
    }
    CATCH_RETURN();
}


void
CMidi2BluetoothMidiEndpointManager::UndoFailedInitialize() noexcept
{
    m_initialized = false;

    // Stops the worker, the watchers, the peripheral and any connection, and drops the
    // TransportState references to both managers. Safe to run again if the service calls Shutdown.
    LOG_IF_FAILED(Shutdown());

    wil::com_ptr_nothrow<IMidiDeviceManager> midiDeviceManager;
    wil::com_ptr_nothrow<IMidiEndpointProtocolManager> midiProtocolManager;

    {
        auto lock = m_servicePointersLock.lock_exclusive();

        midiDeviceManager.swap(m_midiDeviceManager);
        midiProtocolManager.swap(m_midiProtocolManager);
    }

    // Released outside the lock, in case a release calls back in
    midiDeviceManager.reset();
    midiProtocolManager.reset();
}


wil::com_ptr_nothrow<IMidiDeviceManager>
CMidi2BluetoothMidiEndpointManager::DeviceManager()
{
    auto lock = m_servicePointersLock.lock_shared();

    return m_midiDeviceManager;
}


wil::com_ptr_nothrow<IMidiEndpointProtocolManager>
CMidi2BluetoothMidiEndpointManager::ProtocolManager()
{
    auto lock = m_servicePointersLock.lock_shared();

    return m_midiProtocolManager;
}


HRESULT
CMidi2BluetoothMidiEndpointManager::StartAdvertisementWatcher()
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

        try
        {
            m_advertisementWatcher = bt::Advertisement::BluetoothLEAdvertisementWatcher();

            // Active scanning also collects scan response data, which is where some peripherals put
            // the service UUID and the complete local name.
            m_advertisementWatcher.ScanningMode(bt::Advertisement::BluetoothLEScanningMode::Active);

            // Deliberately unfiltered. A 128-bit service UUID leaves about eight characters for a
            // name in the 31 byte advertisement, so devices with longer names put the name in the
            // scan response, which carries no UUID and which a service UUID filter therefore drops.
            // The check moves into the handler instead.

            // The handlers hold a reference, because revoking one does not wait for a call already
            // running, and this object can be destroyed as soon as Shutdown returns. Shutdown
            // revokes them, which breaks the cycle.
            m_advertisementReceivedToken = m_advertisementWatcher.Received(
                [self = wil::com_ptr<CMidi2BluetoothMidiEndpointManager>{ this }](auto const& sender, auto const& args)
                {
                    self->OnAdvertisementReceived(sender, args);
                });

            m_advertisementStoppedToken = m_advertisementWatcher.Stopped(
                [self = wil::com_ptr<CMidi2BluetoothMidiEndpointManager>{ this }](auto const& sender, auto const& args)
                {
                    self->OnAdvertisementWatcherStopped(sender, args);
                });

            m_advertisementWatcher.Start();

            // Status is the discriminator between "scanning, nothing in range yet" and "never
            // started". Aborted here usually means the Bluetooth radio is off or unavailable to the
            // service account, which otherwise looks identical to a silent room.
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"BLE advertisement watcher started", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingUInt32(static_cast<uint32_t>(m_advertisementWatcher.Status()), "watcher status")
            );
        }
        CATCH_RETURN();

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::OnAdvertisementWatcherStopped(
    bt::Advertisement::BluetoothLEAdvertisementWatcher const&,
    bt::Advertisement::BluetoothLEAdvertisementWatcherStoppedEventArgs const& args
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_WARNING,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"BLE advertisement watcher stopped. Discovery of unpaired devices has ended.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(static_cast<uint32_t>(args.Error()), "bluetooth error")
    );
}


HRESULT
CMidi2BluetoothMidiEndpointManager::StartGattServiceWatcher()
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

        try
        {
            winrt::guid midiBleServiceUuid{ MidiBleProtocol::MidiServiceUuid };
            winrt::hstring query = gatt::GattDeviceService::GetDeviceSelectorFromUuid(midiBleServiceUuid);

            auto props = winrt::single_threaded_vector<winrt::hstring>();

            props.Append(winrt::hstring{ MidiBleUtilities::BluetoothDeviceAddressPropertyKey });
            props.Append(winrt::hstring{ MidiBleUtilities::BluetoothIsPairedPropertyKey });
            props.Append(winrt::hstring{ MidiBleUtilities::BluetoothIsConnectedPropertyKey });

            m_deviceWatcher = enumeration::DeviceInformation::CreateWatcher(query, props);

            // Each handler holds a reference, for the reason given in StartAdvertisementWatcher
            m_deviceWatcherAddedToken = m_deviceWatcher.Added(
                [self = wil::com_ptr<CMidi2BluetoothMidiEndpointManager>{ this }](auto const& sender, auto const& args)
                {
                    self->OnDeviceWatcherAdded(sender, args);
                });

            m_deviceWatcherUpdatedToken = m_deviceWatcher.Updated(
                [self = wil::com_ptr<CMidi2BluetoothMidiEndpointManager>{ this }](auto const& sender, auto const& args)
                {
                    self->OnDeviceWatcherUpdated(sender, args);
                });

            m_deviceWatcherRemovedToken = m_deviceWatcher.Removed(
                [self = wil::com_ptr<CMidi2BluetoothMidiEndpointManager>{ this }](auto const& sender, auto const& args)
                {
                    self->OnDeviceWatcherRemoved(sender, args);
                });

            // No Stopped handler: nothing here reacts to the watcher stopping, and it stops
            // without one.
            m_deviceWatcher.Start();

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"BLE MIDI GATT service watcher started", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingUInt32(static_cast<uint32_t>(m_deviceWatcher.Status()), "watcher status")
            );
        }
        CATCH_RETURN();

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::OnAdvertisementReceived(
    bt::Advertisement::BluetoothLEAdvertisementWatcher const&,
    bt::Advertisement::BluetoothLEAdvertisementReceivedEventArgs const& args
)
{
    try
    {
        auto const address = args.BluetoothAddress();

        if (address == 0)
        {
            return;
        }

        auto const deviceId = MidiBleUtilities::FormatBluetoothAddress(address);

        // The watcher is unfiltered, so most of what arrives is not a MIDI device. A packet with
        // no MIDI service UUID is only interesting when it comes from an address which has already
        // shown one, which is how the name in a scan response reaches its device.
        if (!MidiBleUtilities::AdvertisementCarriesMidiService(args.Advertisement()) &&
            !IsDiscoveredDevice(deviceId))
        {
            return;
        }

        MidiBleProtocol::DiscoveredDevice device{};

        device.BluetoothAddress = address;
        device.AddressType = args.BluetoothAddressType();
        device.Id = deviceId;
        device.Name = args.Advertisement().LocalName();
        device.LastSignalStrengthDbm = args.RawSignalStrengthInDBm();
        device.LastSeenTimestamp = NowInMilliseconds();

        MergeDiscoveredDevice(device);

        // A device only advertises when it is awake and unconnected, which makes this the exact
        // moment a remembered device becomes connectable.
        QueueConnectIfWanted(device.Id, ConnectTrigger::DeviceHeard);
    }
    CATCH_LOG();
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::OnDeviceWatcherAdded(
    enumeration::DeviceWatcher const&,
    enumeration::DeviceInformation const& args
)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        try
        {
            uint64_t address{ 0 };

            auto const addressPropertyKey = winrt::hstring{ MidiBleUtilities::BluetoothDeviceAddressPropertyKey };

            if (args.Properties().HasKey(addressPropertyKey))
            {
                auto property = args.Properties().Lookup(addressPropertyKey);

                if (property != nullptr)
                {
                    // the property system has historically supplied this both as a formatted string
                    // and as a raw integer, so both are accepted
                    if (auto stringValue = property.try_as<foundation::IReference<winrt::hstring>>())
                    {
                        MidiBleUtilities::TryParseBluetoothAddress(std::wstring{ stringValue.Value() }, address);
                    }
                    else if (auto uint64Value = property.try_as<foundation::IReference<uint64_t>>())
                    {
                        address = uint64Value.Value();
                    }
                }
            }

            if (address == 0)
            {
                // without an address there is nothing to correlate this with, and nothing to connect to
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"BLE MIDI GATT service has no readable Bluetooth address", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(args.Id().c_str(), "id")
                );

                return S_OK;
            }

            MidiBleProtocol::DiscoveredDevice device{};

            device.BluetoothAddress = address;
            device.Id = MidiBleUtilities::FormatBluetoothAddress(address);
            device.Name = args.Name();
            device.GattServiceDeviceId = args.Id();

            // The service is never given the pairing property on this interface, and Windows only
            // publishes the interface for a bonded device, so its arrival is the pairing signal.
            bool isPaired{ false };

            if (!MidiBleUtilities::TryReadBooleanProperty(
                args.Properties(),
                winrt::hstring{ MidiBleUtilities::BluetoothIsPairedPropertyKey },
                isPaired))
            {
                isPaired = true;
            }

            device.IsPaired = isPaired;
            device.PairingStateKnown = true;

            // Deliberately no LastSeenTimestamp. This watcher reports what the system already knows
            // about a paired device, which is not evidence the radio has heard it. Stamping it here
            // made every remembered device look like it had been heard the moment the service started.

            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"BLE MIDI GATT service found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(args.Id().c_str(), "id"),
                TraceLoggingWideString(device.Name.c_str(), "name"),
                TraceLoggingWideString(device.Id.c_str(), "device id")
            );

            MergeDiscoveredDevice(device);

            // Windows enumerating the GATT service is the other moment a remembered device becomes
            // reachable, and a bonded device which is not advertising only appears this way.
            QueueConnectIfWanted(device.Id, ConnectTrigger::Requested);
        }
        CATCH_LOG();

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::OnDeviceWatcherUpdated(
    enumeration::DeviceWatcher const&,
    enumeration::DeviceInformationUpdate const& args
)
{
    try
    {
        // Mostly deliberately quiet: connection state is tracked through the GATT session, not
        // here, and these updates are extremely noisy. Pairing is the exception, because this is
        // the only place the system reports a device being unpaired while the service is running.
        bool isPaired{ false };

        if (!MidiBleUtilities::TryReadBooleanProperty(
            args.Properties(),
            winrt::hstring{ MidiBleUtilities::BluetoothIsPairedPropertyKey },
            isPaired))
        {
            return S_OK;
        }

        winrt::hstring deviceId{ };

        {
            auto lock = m_discoveredDevicesLock.lock_exclusive();

            for (auto const& entry : m_discoveredDevices)
            {
                if (entry.second.GattServiceDeviceId == args.Id())
                {
                    deviceId = entry.second.Id;
                    break;
                }
            }
        }

        if (deviceId.empty())
        {
            return S_OK;
        }

        // Fed through the merge path rather than written here, so a device which bonds mid-session
        // still picks up the notification re-subscription that a bond discards.
        MidiBleProtocol::DiscoveredDevice update{};

        update.Id = deviceId;
        update.IsPaired = isPaired;
        update.PairingStateKnown = true;

        MergeDiscoveredDevice(update);

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::OnDeviceWatcherRemoved(
    enumeration::DeviceWatcher const&,
    enumeration::DeviceInformationUpdate const& args
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"BLE MIDI GATT service removed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(args.Id().c_str(), "id")
    );

    // The service interface disappearing does not mean the device is gone for good, and BLE
    // devices come and go constantly. The GATT service id is cleared so a later connect goes
    // through the address, but the entry and any live connection are left alone.
    auto lock = m_discoveredDevicesLock.lock_exclusive();

    for (auto& entry : m_discoveredDevices)
    {
        if (entry.second.GattServiceDeviceId == args.Id())
        {
            entry.second.GattServiceDeviceId = L"";

            // The node is how we knew it was bonded, so with it gone we no longer know.
            entry.second.IsPaired = false;
            entry.second.PairingStateKnown = false;
            break;
        }
    }

    return S_OK;
}


std::set<winrt::hstring>
CMidi2BluetoothMidiEndpointManager::GetDiscoveredDeviceIdsToKeep()
{
    std::set<winrt::hstring> deviceIds{ };

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        deviceIds = m_desiredConnections;
        deviceIds.insert(m_connectAttemptsInProgress.begin(), m_connectAttemptsInProgress.end());
        deviceIds.insert(m_pendingConnectRequests.begin(), m_pendingConnectRequests.end());
        deviceIds.insert(m_pendingRetryRequests.begin(), m_pendingRetryRequests.end());
        deviceIds.insert(m_pendingDisconnectRequests.begin(), m_pendingDisconnectRequests.end());
    }

    for (auto const& connection : TransportState::Current().GetConnections())
    {
        if (connection != nullptr)
        {
            deviceIds.insert(connection->DeviceId());
        }
    }

    return deviceIds;
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::ForgetEvictedDevices(std::vector<winrt::hstring> const& deviceIds)
{
    if (deviceIds.empty())
    {
        return;
    }

    bool reconcileNameResolutionAttempts{ false };

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        for (auto const& deviceId : deviceIds)
        {
            m_nameResolutionAttempts.erase(deviceId);
            std::erase(m_pendingNameResolutions, deviceId);
            m_lastConnectAttemptTimestamp.erase(deviceId);
            m_consecutiveConnectFailures.erase(deviceId);
        }

        // A lookup queued just as its device was dropped leaves an entry behind. Rare, but under a
        // flood of addresses it would add up, so the map is trimmed back to the table when it
        // outgrows it.
        reconcileNameResolutionAttempts = m_nameResolutionAttempts.size() > MIDI_BLE_MAX_DISCOVERED_DEVICES;
    }

    if (!reconcileNameResolutionAttempts)
    {
        return;
    }

    std::set<winrt::hstring> discoveredDeviceIds{ };

    {
        auto lock = m_discoveredDevicesLock.lock_exclusive();

        for (auto const& entry : m_discoveredDevices)
        {
            discoveredDeviceIds.insert(entry.first);
        }
    }

    auto lock = m_pendingRequestsLock.lock_exclusive();

    std::erase_if(
        m_nameResolutionAttempts,
        [&discoveredDeviceIds](auto const& entry) { return !discoveredDeviceIds.contains(entry.first); });
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::MergeDiscoveredDevice(MidiBleProtocol::DiscoveredDevice const& device)
{
    if (device.Id.empty())
    {
        return;
    }

    bool isNewDevice{ false };
    bool needsName{ false };
    bool becamePaired{ false };
    bool isPaired{ false };
    bool presenceKnown{ false };
    bool isPresent{ false };

    // Gathered before the discovery lock, which is never held together with another. Only a
    // device not seen before can need room made for it, and that is the uncommon case.
    bool const mayBeNewDevice = !IsDiscoveredDevice(device.Id);
    std::set<winrt::hstring> deviceIdsToKeep{ };

    if (mayBeNewDevice)
    {
        deviceIdsToKeep = GetDiscoveredDeviceIdsToKeep();
    }

    std::vector<winrt::hstring> evictedDeviceIds{ };
    bool turnedAway{ false };

    {
        auto lock = m_discoveredDevicesLock.lock_exclusive();

        if (auto existing = m_discoveredDevices.find(device.Id); existing != m_discoveredDevices.end())
        {
            // Advertisements and the GATT watcher each know only part of the picture, so an update
            // from one never erases what came from the other.
            if (!device.Name.empty())
            {
                existing->second.Name = device.Name;
            }

            if (!device.GattServiceDeviceId.empty())
            {
                existing->second.GattServiceDeviceId = device.GattServiceDeviceId;
            }

            if (device.AddressType != bt::BluetoothAddressType::Unspecified)
            {
                existing->second.AddressType = device.AddressType;
            }

            // Only an update which actually knows may move this, and it may move it either way:
            // a device unpaired while the service is running has to stop looking paired.
            if (device.PairingStateKnown)
            {
                becamePaired = device.IsPaired && !existing->second.IsPaired;

                existing->second.IsPaired = device.IsPaired;
                existing->second.PairingStateKnown = true;

                if (device.IsPaired)
                {
                    // Whatever made it demand pairing has been satisfied, so it is worth trying again.
                    existing->second.RequiresPairing = false;
                    existing->second.UnpairedEarlyDropCount = 0;
                }
            }

            isPaired = existing->second.IsPaired;
            presenceKnown = device.LastSeenTimestamp != 0 || existing->second.LastSeenTimestamp != 0;
            auto const now = NowInMilliseconds();
            auto const lastSeenTimestamp = device.LastSeenTimestamp != 0 ?
                device.LastSeenTimestamp : existing->second.LastSeenTimestamp;
            isPresent = presenceKnown &&
                now >= lastSeenTimestamp &&
                now - lastSeenTimestamp <= MIDI_BLE_DEVICE_PRESENT_WITHIN_MS;

            if (device.LastSignalStrengthDbm != 0)
            {
                existing->second.LastSignalStrengthDbm = device.LastSignalStrengthDbm;
            }

            // Only an advertisement carries a sighting, so a GATT watcher update must not erase
            // one, and must not invent one either.
            if (device.LastSeenTimestamp != 0)
            {
                existing->second.LastSeenTimestamp = device.LastSeenTimestamp;
            }

            needsName = existing->second.Name.empty();
        }
        else
        {
            bool canAdd = m_discoveredDevices.size() < MIDI_BLE_MAX_DISCOVERED_DEVICES;

            // A device which was in the table a moment ago has no keep list gathered. That only
            // matters when the table is full, and then it waits for its next advertisement.
            if (mayBeNewDevice)
            {
                std::vector<MidiBleUtilities::DiscoveredDeviceRetention> retention{ };
                retention.reserve(m_discoveredDevices.size());

                for (auto const& entry : m_discoveredDevices)
                {
                    // Paired, connected or holding an endpoint means Windows or an app still refers
                    // to it, however long ago it was heard.
                    retention.push_back(MidiBleUtilities::DiscoveredDeviceRetention{
                        entry.first,
                        entry.second.LastSeenTimestamp,
                        deviceIdsToKeep.contains(entry.first) ||
                            entry.second.IsConnected ||
                            entry.second.IsPaired ||
                            entry.second.RequiresPairing ||
                            entry.second.ConnectedSinceTimestamp != 0 ||
                            !entry.second.GattServiceDeviceId.empty() ||
                            !entry.second.EndpointDeviceId.empty() });
                }

                evictedDeviceIds = MidiBleUtilities::SelectDiscoveredDevicesToEvict(
                    retention,
                    MIDI_BLE_MAX_DISCOVERED_DEVICES,
                    NowInMilliseconds(),
                    MidiBleProtocol::DeviceStaleAfterMilliseconds,
                    canAdd);

                for (auto const& evictedDeviceId : evictedDeviceIds)
                {
                    m_discoveredDevices.erase(evictedDeviceId);
                }
            }

            if (canAdd)
            {
                m_discoveredDevices.insert_or_assign(device.Id, device);

                isNewDevice = true;
                needsName = device.Name.empty();
                isPaired = device.IsPaired;
                presenceKnown = device.LastSeenTimestamp != 0;
                auto const now = NowInMilliseconds();
                isPresent = presenceKnown &&
                    now >= device.LastSeenTimestamp &&
                    now - device.LastSeenTimestamp <= MIDI_BLE_DEVICE_PRESENT_WITHIN_MS;
            }
            else
            {
                turnedAway = true;
            }
        }
    }

    // Outside the discovery lock, because this takes the pending requests lock
    ForgetEvictedDevices(evictedDeviceIds);

    if (!evictedDeviceIds.empty())
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Dropped devices which are no longer heard, or the longest unheard, to make room in the discovered device table", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt64(static_cast<uint64_t>(evictedDeviceIds.size()), "dropped device count")
        );
    }

    if (turnedAway)
    {
        return;
    }

    if (isNewDevice)
    {
        // Only the first sighting is traced. Advertisements repeat several times a second, and
        // this is the event which answers "is discovery working at all".
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI device discovered", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(device.Id.c_str(), "device id"),
            TraceLoggingWideString(device.Name.c_str(), "name"),
            TraceLoggingBool(device.IsPaired, "paired"),
            TraceLoggingInt16(device.LastSignalStrengthDbm, "signal strength dbm")
        );
    }

    if (needsName)
    {
        QueueNameResolutionIfNeeded(device.Id);
    }

    // Bonding discards a subscription made on an unencrypted link, so a connection which is still
    // up and looks healthy silently stops receiving. Nothing reports that, because the link and
    // the endpoint are both fine.
    if (becamePaired)
    {
        if (auto connection = TransportState::Current().GetConnectionByDeviceId(device.Id))
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Device became paired while connected, so its notification subscription is being renewed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(device.Id.c_str(), "device id")
            );

            LOG_IF_FAILED(connection->RefreshNotificationSubscription());
        }
    }

    if (MidiBleUtilities::ShouldAutoConnectPairedDevice(
        isPaired,
        presenceKnown,
        isPresent,
        TransportState::Current().IsConfiguredDeviceAutoConnectDisabled(device.Id)))
    {
        {
            auto lock = m_pendingRequestsLock.lock_exclusive();
            m_desiredConnections.insert(device.Id);
        }

        QueueConnectIfWanted(device.Id, ConnectTrigger::Requested);
    }
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::QueueNameResolutionIfNeeded(winrt::hstring const& deviceId)
{
    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        // Already waiting, or too many waiting. Nothing is counted, so a device turned away here
        // is asked about again when it next advertises.
        if (std::find(m_pendingNameResolutions.begin(), m_pendingNameResolutions.end(), deviceId) != m_pendingNameResolutions.end() ||
            m_pendingNameResolutions.size() >= MIDI_BLE_MAX_PENDING_NAME_RESOLUTIONS)
        {
            return;
        }

        auto& attempts = m_nameResolutionAttempts[deviceId];

        // The stack may not have learned the name from the scan response yet when the first
        // advertisement arrives, so a few spaced retries are allowed. It is only cosmetic, so it
        // gives up rather than asking forever.
        if (attempts.Count >= MIDI_BLE_NAME_RESOLUTION_MAX_ATTEMPTS)
        {
            return;
        }

        auto const now = NowInMilliseconds();

        if (attempts.Count > 0 && attempts.LastAttemptTimestamp + MIDI_BLE_NAME_RESOLUTION_RETRY_INTERVAL_MS > now)
        {
            return;
        }

        attempts.Count++;
        attempts.LastAttemptTimestamp = now;

        m_pendingNameResolutions.push_back(deviceId);
    }

    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}


_Use_decl_annotations_
bool
CMidi2BluetoothMidiEndpointManager::TryGetDiscoveredDevice(
    winrt::hstring const& deviceId,
    MidiBleProtocol::DiscoveredDevice& device
)
{
    auto lock = m_discoveredDevicesLock.lock_exclusive();

    if (auto entry = m_discoveredDevices.find(deviceId); entry != m_discoveredDevices.end())
    {
        device = entry->second;
        return true;
    }

    return false;
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::UpdateDiscoveredDeviceConnectionState(
    winrt::hstring const& deviceId,
    bool const isConnected,
    MidiBleProtocol::Protocol const protocol,
    winrt::hstring const& endpointDeviceId
)
{
    auto lock = m_discoveredDevicesLock.lock_exclusive();

    if (auto entry = m_discoveredDevices.find(deviceId); entry != m_discoveredDevices.end())
    {
        entry->second.IsConnected = isConnected;
        entry->second.SelectedProtocol = protocol;
        entry->second.NativeDataFormat = protocol == MidiBleProtocol::Protocol::Midi2Ump ?
            MidiBleProtocol::NativeDataFormat::UniversalMidiPacket :
            protocol == MidiBleProtocol::Protocol::Midi1 ?
            MidiBleProtocol::NativeDataFormat::TimestampedMidi1ByteStream :
            MidiBleProtocol::NativeDataFormat::Unknown;
        entry->second.EndpointDeviceId = endpointDeviceId;
    }
}


std::set<winrt::hstring>
CMidi2BluetoothMidiEndpointManager::GetDeviceIdsWithUnresolvableNames()
{
    auto lock = m_pendingRequestsLock.lock_exclusive();

    std::set<winrt::hstring> ids;

    for (auto const& entry : m_nameResolutionAttempts)
    {
        if (entry.second.GaveUp)
        {
            ids.insert(entry.first);
        }
    }

    return ids;
}


std::vector<MidiBleProtocol::DiscoveredDevice>
CMidi2BluetoothMidiEndpointManager::GetDiscoveredDevices()
{
    auto const now = NowInMilliseconds();

    // Taken first and released, because the two locks must never be held at the same time.
    auto const unresolvableNames = GetDeviceIdsWithUnresolvableNames();

    std::set<winrt::hstring> wanted{ };

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        wanted = m_desiredConnections;
    }

    std::vector<MidiBleProtocol::DiscoveredDevice> devices;

    {
        auto lock = m_discoveredDevicesLock.lock_exclusive();

        devices.reserve(m_discoveredDevices.size());

        for (auto const& entry : m_discoveredDevices)
        {
            // A connected, paired or wanted device stays listed even when it is not advertising. A
            // wanted one is still being retried, and hiding it hides what the connect worker is doing.
            bool const isStale =
                !entry.second.IsConnected &&
                !entry.second.IsPaired &&
                wanted.find(entry.second.Id) == wanted.end() &&
                entry.second.LastSeenTimestamp + MidiBleProtocol::DeviceStaleAfterMilliseconds < now;

            if (isStale)
            {
                continue;
            }

            // A device is withheld until it can be named. An address is meaningless to the user,
            // so showing one is a last resort for a device whose name cannot be resolved at all.
            if (entry.second.Name.empty() && unresolvableNames.find(entry.second.Id) == unresolvableNames.end())
            {
                continue;
            }

            devices.push_back(entry.second);
        }
    }

    // Merged outside the discovery lock, because reading a connection must never be done while
    // holding it.
    for (auto& device : devices)
    {
        auto connection = TransportState::Current().GetConnectionByDeviceId(device.Id);

        // The connection is registered before its endpoint is created, so it alone does not mean there is one
        device.HasEndpoint = connection != nullptr && !device.EndpointDeviceId.empty();

        if (connection != nullptr)
        {
            device.MessagesReceived = connection->MessagesReceived();
            device.MessagesSent = connection->MessagesSent();
            device.PacketsReceived = connection->PacketsReceived();
            device.PacketsSent = connection->PacketsSent();
            device.LastSendErrorHresult = connection->LastSendErrorHresult();
            device.IncomingTimestampSource = connection->IncomingTimestampSource();
            device.IncomingSmoothingDelayMilliseconds = connection->IncomingSmoothingDelayMilliseconds();

            // The stored flag only records that a connection object exists. Asking the device
            // is what distinguishes a live link from one that went away without telling us,
            // which is the failure the older Windows Bluetooth MIDI support hid from apps.
            device.IsConnected = connection->IsDeviceConnected();
            device.ConnectionIntervalUnits = connection->ConnectionIntervalUnits();
        }
        else
        {
            device.IsConnected = false;
            device.ConnectionIntervalUnits = 0;
        }

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            // Next in line counts as connecting, because only a device which was just heard, asked
            // for or newly found is put there, and it starts when the attempt ahead of it ends.
            auto const attemptUnderWay =
                m_connectAttemptsInProgress.count(device.Id) != 0 ||
                std::find(m_pendingConnectRequests.begin(), m_pendingConnectRequests.end(), device.Id) != m_pendingConnectRequests.end();

            // The link comes up partway through an attempt, well before the endpoint is usable
            if (attemptUnderWay)
            {
                device.IsConnected = false;
            }

            // A device which needs pairing is not being waited for: the sweep has deliberately
            // stopped retrying it, so reporting it as waiting would contradict the advice to pair
            // it and connect again, and would hide the button for doing so.
            device.ConnectionState =
                attemptUnderWay ? MidiBleProtocol::ConnectionState::Connecting :
                device.IsConnected ? MidiBleProtocol::ConnectionState::Connected :
                (!device.RequiresPairing && m_desiredConnections.count(device.Id) != 0) ? MidiBleProtocol::ConnectionState::WaitingForDevice :
                MidiBleProtocol::ConnectionState::NotConnected;
        }

        // Zero means the radio has never heard this device, which is different from having heard
        // it a long time ago, so it is reported as unknown rather than as a huge age.
        device.HasBeenSeen = device.LastSeenTimestamp != 0;

        device.LastSeenAgoMilliseconds = device.HasBeenSeen && now > device.LastSeenTimestamp ?
            now - device.LastSeenTimestamp : 0;

        // Deterministic, so a client can write a customization for a device it has never
        // connected, and the creation path will find it.
        device.EndpointDeviceInstanceId = winrt::hstring{ BuildEndpointDeviceInstanceId(device) };

        // A connected device stops advertising, so its presence comes from the link instead.
        device.IsPresent =
            device.IsConnected ||
            (device.HasBeenSeen && device.LastSeenAgoMilliseconds <= MIDI_BLE_DEVICE_PRESENT_WITHIN_MS);

        if (!device.IsPresent)
        {
            // a signal strength from minutes ago reads as current and is worse than none
            device.LastSignalStrengthDbm = 0;
        }
    }

    return devices;
}


_Use_decl_annotations_
bool
CMidi2BluetoothMidiEndpointManager::IsDeviceNameable(winrt::hstring const& deviceId)
{
    {
        auto lock = m_discoveredDevicesLock.lock_exclusive();

        auto entry = m_discoveredDevices.find(deviceId);

        if (entry != m_discoveredDevices.end() && !entry->second.Name.empty())
        {
            return true;
        }
    }

    auto lock = m_pendingRequestsLock.lock_exclusive();

    auto attempts = m_nameResolutionAttempts.find(deviceId);

    return attempts != m_nameResolutionAttempts.end() && attempts->second.GaveUp;
}


_Use_decl_annotations_
bool
CMidi2BluetoothMidiEndpointManager::IsDiscoveredDevice(winrt::hstring const& deviceId)
{
    auto lock = m_discoveredDevicesLock.lock_exclusive();

    return m_discoveredDevices.find(deviceId) != m_discoveredDevices.end();
}


_Use_decl_annotations_
bool
CMidi2BluetoothMidiEndpointManager::DeviceRequiresPairing(winrt::hstring const& deviceId)
{
    auto lock = m_discoveredDevicesLock.lock_exclusive();

    auto entry = m_discoveredDevices.find(deviceId);

    return entry != m_discoveredDevices.end() && entry->second.RequiresPairing;
}


// An explicit connect is the customer answering the pairing prompt one way or the other, so the
// device gets another attempt whether or not they actually paired.
_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::ClearRequiresPairing(winrt::hstring const& deviceId)
{
    auto lock = m_discoveredDevicesLock.lock_exclusive();

    if (auto entry = m_discoveredDevices.find(deviceId); entry != m_discoveredDevices.end())
    {
        entry->second.RequiresPairing = false;
    }
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::ConnectDevice(winrt::hstring const& deviceId)
{
    // Reached from a configuration call, where an exception would take the service down
    try
    {
        RETURN_HR_IF(E_INVALIDARG, deviceId.empty());
        RETURN_HR_IF(E_UNEXPECTED, !m_initialized);

        TransportState::Current().SetConfiguredDeviceAutoConnectDisabled(deviceId, false);

        if (TransportState::Current().GetConnectionByDeviceId(deviceId) != nullptr)
        {
            return S_OK;
        }

        ClearRequiresPairing(deviceId);

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            // remembered, so a device which is asleep now is picked up when it next advertises
            auto const inserted = m_desiredConnections.insert(deviceId).second;

            // The customer asked for this one, so a first request does not wait out the retry
            // interval. Asking again while it is already wanted must not, or repeated clicks would
            // queue attempt after attempt while one is still in flight.
            if (inserted)
            {
                m_lastConnectAttemptTimestamp.erase(deviceId);
            }

            // Asking again does start the backoff over, so the next retry comes at the normal pace
            m_consecutiveConnectFailures.erase(deviceId);
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Device added to the wanted connections", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id"),
            TraceLoggingBool(IsDeviceNameable(deviceId), "nameable now")
        );

        // Deferred until the device can be named. Name resolution queues the connection itself when
        // it finishes, so nothing is lost by waiting.
        QueueConnectIfWanted(deviceId, ConnectTrigger::Requested);

        return S_OK;
    }
    CATCH_RETURN();
}


HRESULT
CMidi2BluetoothMidiEndpointManager::ConnectConfiguredDevices()
{
    RETURN_HR_IF(E_UNEXPECTED, !m_initialized);

    auto const configuredDeviceIds = TransportState::Current().TakeConfiguredDeviceIds();

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Draining the parked configuration", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(static_cast<uint64_t>(configuredDeviceIds.size()), "parked device count")
    );

    for (auto const& deviceId : configuredDeviceIds)
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Connecting a device from the configuration file", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id")
        );

        LOG_IF_FAILED(ConnectDevice(deviceId));
    }

    if (auto const protocol = TransportState::Current().TakeConfiguredPeripheralProtocol();
        protocol != MidiBleProtocol::Protocol::Unknown)
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Publishing the peripheral from the configuration file", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt8(static_cast<uint8_t>(protocol), "protocol")
        );

        LOG_IF_FAILED(StartPeripheral(protocol));
    }

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::StartPeripheral(MidiBleProtocol::Protocol const protocol)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt8(static_cast<uint8_t>(protocol), "protocol")
    );

    RETURN_HR_IF(E_UNEXPECTED, !m_initialized);

    // Both Characteristics are published whatever protocol was asked for, so Unknown is fine

    // Plenty of radios cannot advertise at all. Refusing here means the caller is told why,
    // instead of the GATT service provider failing later with nothing to explain it.
    auto const radioCapabilities = TransportState::Current().GetRadioCapabilities();

    if (!radioCapabilities.CanPublishPeripheral())
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"This radio cannot act as a Bluetooth LE peripheral", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingBool(radioCapabilities.RadioPresent, "radio present"),
            TraceLoggingBool(radioCapabilities.LowEnergySupported, "low energy supported"),
            TraceLoggingBool(radioCapabilities.PeripheralRoleSupported, "peripheral role supported")
        );

        RETURN_HR(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    }

    // Reached from a configuration call, where an exception would take the service down
    try
    {
        RETURN_IF_FAILED(TransportState::Current().StartPeripheral(protocol));

        auto cleanupOnFailure = wil::scope_exit([&]() { LOG_IF_FAILED(StopPeripheral()); });

        auto peripheral = TransportState::Current().GetPeripheral();
        RETURN_HR_IF_NULL(E_UNEXPECTED, peripheral);

        // No endpoint yet. Like a Network MIDI 2.0 host, the endpoint is the remote device which
        // connected, so it is created when a Central subscribes.
        // Holds a reference, because the peripheral calls a copy of this outside its lock, so clearing
        // it does not wait for a call already running. Cleared when the peripheral stops.
        peripheral->SetClientChangedCallback(
            [self = wil::com_ptr<CMidi2BluetoothMidiEndpointManager>{ this }]()
            {
                self->OnPeripheralClientChanged();
            });

        cleanupOnFailure.release();
    }
    CATCH_RETURN();

    // The peripheral is advertising before the callback above is set, so a Central which
    // subscribed in between raised its change with nobody listening. Checking once now finds it,
    // and finds nothing at no cost when no Central is there.
    OnPeripheralClientChanged();

    return S_OK;
}


void
CMidi2BluetoothMidiEndpointManager::OnPeripheralClientChanged()
{
    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        m_peripheralClientChangePending = true;
    }

    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}


HRESULT
CMidi2BluetoothMidiEndpointManager::StopPeripheral()
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    // The peripheral stops first. The worker may be creating the endpoint for a Central right now,
    // and it checks whether the peripheral is still running after publishing that endpoint. So
    // either the removal below sees what the worker published, or the worker sees the peripheral
    // stopped and removes the endpoint itself. Removing first left a window where neither did.
    LOG_IF_FAILED(TransportState::Current().StopPeripheral());

    LOG_IF_FAILED(RemovePeripheralEndpoint());

    return S_OK;
}


HRESULT
CMidi2BluetoothMidiEndpointManager::RemovePeripheralEndpoint()
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        winrt::hstring const peripheralDeviceId{ MIDI_BLE_PERIPHERAL_DEVICE_ID };

        if (auto connection = TransportState::Current().GetConnectionByDeviceId(peripheralDeviceId))
        {
            // the callback is released before the endpoint goes away, because removal re-enters
            // synchronously through the bidi's Shutdown
            LOG_IF_FAILED(connection->DisconnectMidiCallback());
        }

        {
            auto lock = m_createdEndpointsLock.lock_exclusive();

            std::erase_if(
                m_createdEndpoints,
                [&peripheralDeviceId](CreatedEndpointRecord const& record) { return record.DeviceId == peripheralDeviceId; });
        }

        // Removing it from the table shuts it down; detaching only drops the peripheral's reference.
        LOG_IF_FAILED(TransportState::Current().RemoveConnection(peripheralDeviceId));

        if (auto peripheral = TransportState::Current().GetPeripheral())
        {
            LOG_IF_FAILED(peripheral->DetachConnection());
        }

        std::wstring endpointInstanceIdToDelete{ };

        {
            auto lock = m_peripheralClientStateLock.lock_exclusive();

            endpointInstanceIdToDelete = std::move(m_peripheralEndpointInstanceId);
            m_peripheralEndpointInstanceId.clear();
            m_peripheralClientDeviceId = L"";
            m_peripheralEvaluatedClientDeviceId = L"";
        }

        if (!endpointInstanceIdToDelete.empty())
        {
            LOG_IF_FAILED(DeleteEndpoint(endpointInstanceIdToDelete));
        }

        return S_OK;
    }
    CATCH_RETURN()
}


HRESULT
CMidi2BluetoothMidiEndpointManager::ProcessPeripheralClientChange()
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        auto peripheral = TransportState::Current().GetPeripheral();

        uint64_t subscriptionGeneration{ 0 };
        if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
        {
            if (peripheral != nullptr)
            {
                subscriptionGeneration = peripheral->SubscriptionGeneration();
            }
        }
        else
        {
            // Only the device id and protocol identify the client.
        }

        auto const clientDeviceId = peripheral != nullptr ? peripheral->ActiveClientDeviceId() : winrt::hstring{};

        winrt::hstring knownClientDeviceId{ };
        winrt::hstring evaluatedClientDeviceId{ };
        auto knownProtocol{ MidiBleProtocol::Protocol::Unknown };

        {
            auto lock = m_peripheralClientStateLock.lock_exclusive();

            knownClientDeviceId = m_peripheralClientDeviceId;
            evaluatedClientDeviceId = m_peripheralEvaluatedClientDeviceId;
            knownProtocol = m_peripheralClientProtocol;
        }

        auto const protocol = peripheral != nullptr ? peripheral->Protocol() : MidiBleProtocol::Protocol::Unknown;

        if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
        {
            if (peripheral != nullptr && subscriptionGeneration != peripheral->SubscriptionGeneration())
            {
                // The next queued change will see the new client and protocol together.
                return S_OK;
            }

            if (protocol != MidiBleProtocol::Protocol::Midi2Ump)
            {
                subscriptionGeneration = 0;
            }

            // An unsubscribe and a new subscription can reach the worker as one wakeup. Even
            // with the same id, a new UMP subscription needs its own approval and stream state.
            auto lock = m_peripheralClientStateLock.lock_exclusive();
            if (subscriptionGeneration != 0 && m_peripheralEvaluatedUmpSubscription != 0 &&
                subscriptionGeneration != m_peripheralEvaluatedUmpSubscription)
            {
                knownClientDeviceId = L"";
                evaluatedClientDeviceId = L"";
            }
            m_peripheralEvaluatedUmpSubscription = subscriptionGeneration;
        }
        else
        {
            // Keep the client's existing endpoint if the device id and protocol match.
        }

        // The same Central which already has an endpoint means nothing has changed, unless it moved
        // to the other Characteristic. Then its endpoint is rebuilt for the new protocol, and the
        // approval it was given still stands.
        if (!clientDeviceId.empty() && clientDeviceId == knownClientDeviceId)
        {
            if (protocol == knownProtocol)
            {
                return S_OK;
            }

            LOG_IF_FAILED(RemovePeripheralEndpoint());

            {
                auto lock = m_peripheralClientStateLock.lock_exclusive();

                m_peripheralEvaluatedClientDeviceId = clientDeviceId;
            }

            evaluatedClientDeviceId = clientDeviceId;
        }

        if (clientDeviceId != evaluatedClientDeviceId)
        {
            // A different Central, or none, means the endpoint no longer represents what is connected.
            LOG_IF_FAILED(RemovePeripheralEndpoint());

            // Whoever was waiting or was let through is no longer the device on the link, so neither
            // their request nor an "allow once" granted to them may carry over.
            TransportState::Current().ClearPendingPeripheralClient();
            TransportState::Current().ClearPeripheralClientLinkDecision();

            auto lock = m_peripheralClientStateLock.lock_exclusive();

            m_peripheralEvaluatedClientDeviceId = clientDeviceId;
        }

        if (peripheral == nullptr || clientDeviceId.empty())
        {
            return S_OK;
        }

        // The remote device's own name is what the endpoint is called, so the user sees the phone or
        // tablet which connected rather than this PC.
        winrt::hstring remoteName{};
        winrt::hstring remoteAddress{};

        // Every identity WinRT offers is recorded, because which of them survives a resolvable private
        // address rotation is what decides the endpoint's identity, and that cannot be reasoned out
        // from the API surface alone.
        winrt::hstring remoteBluetoothDeviceId{};
        winrt::hstring remoteAddressType{ L"unspecified" };
        bool remoteIsPaired{ false };
        bt::BluetoothLEDevice remoteDevice{ nullptr };

        try
        {
            if (auto device = MidiBleUtilities::AwaitWithTimeout(
                bt::BluetoothLEDevice::FromIdAsync(clientDeviceId),
                MidiBleUtilities::BleOperationTimeoutMilliseconds,
                bt::BluetoothLEDevice{ nullptr }))
            {
                remoteDevice = device;
                remoteName = device.Name();
                remoteAddress = MidiBleUtilities::FormatBluetoothAddress(device.BluetoothAddress());
                remoteAddressType = MidiBleUtilities::BluetoothAddressTypeToString(device.BluetoothAddressType());

                if (auto bluetoothDeviceId = device.BluetoothDeviceId())
                {
                    remoteBluetoothDeviceId = bluetoothDeviceId.Id();
                }

                if (auto deviceInformation = device.DeviceInformation())
                {
                    if (auto pairing = deviceInformation.Pairing())
                    {
                        remoteIsPaired = pairing.IsPaired();
                    }
                }
            }
        }
        CATCH_LOG();

        auto const hasGenericName = MidiBleUtilities::IsGenericDeviceName(remoteName);

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"A Central connected to the BLE MIDI peripheral", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(clientDeviceId.c_str(), "client device id"),
            TraceLoggingWideString(remoteName.c_str(), "remote name"),
            TraceLoggingWideString(remoteAddress.c_str(), "remote address"),
            TraceLoggingWideString(remoteAddressType.c_str(), "remote address type"),
            TraceLoggingWideString(remoteBluetoothDeviceId.c_str(), "remote bluetooth device id"),
            TraceLoggingBool(remoteIsPaired, "remote is paired"),
            TraceLoggingBool(hasGenericName, "remote name is generic")
        );

        MidiBleProtocol::PendingPeripheralClient candidate{};
        candidate.BluetoothDeviceId = clientDeviceId;
        candidate.Name = remoteName;
        candidate.Address = remoteAddress;
        candidate.AddressType = remoteAddressType;
        candidate.IsPaired = remoteIsPaired;
        candidate.HasGenericName = hasGenericName;

        // Taken from the device rather than the formatted string, because the classification is in
        // the top two bits of the address.
        candidate.IsRememberable = MidiBleUtilities::IsRememberableAddress(
            remoteAddressType,
            remoteDevice != nullptr ? remoteDevice.BluetoothAddress() : 0,
            remoteIsPaired);

        FILETIME requestedTime{};
        GetSystemTimeAsFileTime(&requestedTime);
        candidate.RequestedFileTime =
            (static_cast<uint64_t>(requestedTime.dwHighDateTime) << 32) | requestedTime.dwLowDateTime;

        auto const decision = TransportState::Current().EvaluatePeripheralClient(candidate);

        // The Central stays subscribed either way, because WinRT cannot refuse a subscription. What
        // approval controls is whether an endpoint exists and whether anything is read off the link.
        if (decision != MidiBleProtocol::PeripheralClientDecision::Allowed)
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(
                    decision == MidiBleProtocol::PeripheralClientDecision::Denied ?
                        L"A Central was denied, so no endpoint was created for it" :
                        L"A Central is waiting for approval, so no endpoint was created for it",
                    MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(clientDeviceId.c_str(), "client device id"),
                TraceLoggingWideString(remoteName.c_str(), "remote name"),
                TraceLoggingWideString(remoteAddress.c_str(), "remote address")
            );

            // Recorded so the status command can describe who is waiting even though there is no
            // connection to read it from.
            peripheral->SetRemoteClientInfo(MidiBleRemoteClientInfo{
                remoteName,
                remoteAddress,
                remoteAddressType,
                remoteBluetoothDeviceId,
                remoteIsPaired,
                hasGenericName });

            peripheral->SetRemoteDevice(remoteDevice);

            return S_OK;
        }

        std::wstring endpointName{ remoteName };

        // Part of the instance id, so it must not change with the display language
        std::wstring instanceIdName{ remoteName };

        if (endpointName.empty())
        {
            endpointName = remoteAddress.empty() ?
                internal::ResourceGetWString(IDS_PERIPHERAL_UNKNOWN_CLIENT_NAME) :
                std::wstring{ FormatResourceString(IDS_PERIPHERAL_UNKNOWN_CLIENT_NAME_WITH_ADDRESS, std::wstring{ remoteAddress }) };

            instanceIdName = remoteAddress.empty() ?
                std::wstring{ MIDI_BLE_PERIPHERAL_UNKNOWN_CLIENT_INSTANCE_NAME } :
                std::wstring{ MIDI_BLE_PERIPHERAL_UNKNOWN_CLIENT_INSTANCE_NAME } + L" " + std::wstring{ remoteAddress };
        }

        std::shared_ptr<MidiBleConnection> connection{ nullptr };
        if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
        {
            RETURN_IF_FAILED(peripheral->AttachConnection(clientDeviceId, winrt::hstring{ endpointName }, connection, subscriptionGeneration));
        }
        else
        {
            RETURN_IF_FAILED(peripheral->AttachConnection(clientDeviceId, winrt::hstring{ endpointName }, connection));
        }
        RETURN_HR_IF_NULL(E_UNEXPECTED, connection);

        // A failure from here on takes down whatever was built, so no connection is left running
        // without an endpoint, and no endpoint is left without a connection.
        auto removeOnFailure = wil::scope_exit([&]() noexcept { LOG_IF_FAILED(RemovePeripheralEndpoint()); });

        peripheral->SetRemoteClientInfo(MidiBleRemoteClientInfo{
            remoteName,
            remoteAddress,
            remoteAddressType,
            remoteBluetoothDeviceId,
            remoteIsPaired,
            hasGenericName });

        peripheral->SetRemoteDevice(remoteDevice);

        RETURN_IF_FAILED(TransportState::Current().AddConnection(connection));

        // A bonded device reports the identity address recorded at bonding, which survives both the
        // address rotation and a reconnect, so it is what the endpoint is keyed on. Without a bond
        // there is no stable identity to key on at all.
        auto const instanceId = remoteIsPaired ?
            BuildPeripheralEndpointDeviceInstanceId(instanceIdName, remoteAddress) :
            internal::NormalizeDeviceInstanceIdWStringCopy(MIDI_BLE_PERIPHERAL_UNPAIRED_ENDPOINT_INSTANCE_ID);

        RETURN_IF_FAILED(CreateEndpoint(
            connection,
            endpointName,
            internal::ResourceGetWString(peripheral->Protocol() == MidiBleProtocol::Protocol::Midi2Ump ?
                IDS_PERIPHERAL_MIDI2_ENDPOINT_DESCRIPTION :
                IDS_PERIPHERAL_MIDI1_ENDPOINT_DESCRIPTION),
            instanceId,
            remoteAddress.empty() ? std::wstring{ MIDI_BLE_PERIPHERAL_DEVICE_ID } : std::wstring{ remoteAddress }));

        auto const endpointInstanceId = connection->EndpointDeviceInstanceId();

        {
            auto lock = m_peripheralClientStateLock.lock_exclusive();

            m_peripheralEndpointInstanceId = endpointInstanceId;
            m_peripheralClientDeviceId = clientDeviceId;
            m_peripheralClientProtocol = connection->Protocol();
        }

        // StopPeripheral can run on a configuration call while this is under way. It stops the
        // peripheral before it removes the endpoint, and this checks after publishing it, so one of
        // the two always finds the endpoint and removes it.
        if (!peripheral->IsRunning() ||
            TransportState::Current().GetPeripheral() != peripheral ||
            peripheral->Connection() != connection)
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"The peripheral stopped while its endpoint was being created, so the endpoint is being removed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(clientDeviceId.c_str(), "client device id")
            );

            return S_OK;
        }

        removeOnFailure.release();

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::QueueConnectIfWanted(winrt::hstring const& deviceId, ConnectTrigger const trigger)
{
    if (TransportState::Current().GetConnectionByDeviceId(deviceId) != nullptr)
    {
        return;
    }

    // An endpoint is named after its device, so connecting before the name is known would
    // publish one named after the Bluetooth address.
    if (!IsDeviceNameable(deviceId))
    {
        return;
    }

    // Read before the pending requests lock is taken, because the discovery lock must never be
    // held while another one is. Retrying cannot succeed until the customer pairs, and each
    // attempt raises another Windows pairing prompt, so the sweep leaves this device alone until
    // an explicit connect asks for it again.
    if (DeviceRequiresPairing(deviceId))
    {
        return;
    }

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        if (m_desiredConnections.find(deviceId) == m_desiredConnections.end())
        {
            return;
        }

        if (trigger == ConnectTrigger::DeviceHeard)
        {
            m_consecutiveConnectFailures.erase(deviceId);
        }

        // Already in line. A device which is heard or asked for moves up rather than waiting behind
        // retries of devices which may be switched off.
        if (auto queued = std::find(m_pendingConnectRequests.begin(), m_pendingConnectRequests.end(), deviceId);
            queued != m_pendingConnectRequests.end())
        {
            if (trigger == ConnectTrigger::DeviceHeard && queued != m_pendingConnectRequests.begin())
            {
                m_pendingConnectRequests.erase(queued);
                m_pendingConnectRequests.push_front(deviceId);
            }

            return;
        }

        if (auto queued = std::find(m_pendingRetryRequests.begin(), m_pendingRetryRequests.end(), deviceId);
            queued != m_pendingRetryRequests.end())
        {
            if (trigger != ConnectTrigger::Retry)
            {
                m_pendingRetryRequests.erase(queued);

                if (trigger == ConnectTrigger::DeviceHeard)
                {
                    m_pendingConnectRequests.push_front(deviceId);
                }
                else
                {
                    m_pendingConnectRequests.push_back(deviceId);
                }
            }

            return;
        }

        // Advertisements arrive several times a second. Without this the queue would fill with
        // duplicate attempts faster than the worker can drain them. A retry with no sign of the
        // device also waits longer after each failure, because each one costs a Bluetooth timeout.
        auto const now = NowInMilliseconds();

        uint32_t failures{ 0 };

        if (trigger == ConnectTrigger::Retry)
        {
            if (auto entry = m_consecutiveConnectFailures.find(deviceId); entry != m_consecutiveConnectFailures.end())
            {
                failures = entry->second;
            }
        }

        auto const interval = MidiBleUtilities::ConnectRetryIntervalMilliseconds(
            failures,
            MIDI_BLE_CONNECT_RETRY_INTERVAL_MS,
            MIDI_BLE_CONNECT_RETRY_MAX_INTERVAL_MS);

        if (auto attempt = m_lastConnectAttemptTimestamp.find(deviceId); attempt != m_lastConnectAttemptTimestamp.end())
        {
            if (attempt->second + interval > now)
            {
                return;
            }
        }

        m_lastConnectAttemptTimestamp[deviceId] = now;

        if (trigger == ConnectTrigger::DeviceHeard)
        {
            m_pendingConnectRequests.push_front(deviceId);
        }
        else if (trigger == ConnectTrigger::Requested)
        {
            m_pendingConnectRequests.push_back(deviceId);
        }
        else
        {
            m_pendingRetryRequests.push_back(deviceId);
        }
    }

    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}


void
CMidi2BluetoothMidiEndpointManager::QueueWantedConnections()
{
    std::vector<winrt::hstring> wanted;

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        wanted.assign(m_desiredConnections.begin(), m_desiredConnections.end());
    }

    // Copied out before the loop because QueueConnectIfWanted takes the same lock.
    for (auto const& deviceId : wanted)
    {
        QueueConnectIfWanted(deviceId, ConnectTrigger::Retry);
    }
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::OnSystemPowerEvent(
    MidiSystemPowerEvent powerEvent,
    MidiSystemPowerEventFlags flags,
    UINT64 sequence,
    UINT64 sleepDurationTicks,
    UINT32 deadlineMilliseconds
)
{
    try
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"System power event", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(powerEvent), "power event"),
            TraceLoggingUInt32(static_cast<uint32_t>(flags), "flags"),
            TraceLoggingUInt64(sequence, "sequence"),
            TraceLoggingUInt64(sleepDurationTicks, "sleep duration ticks"),
            TraceLoggingUInt32(deadlineMilliseconds, "deadline milliseconds")
        );

        // Every resume is handled the same way, whether or not a Suspending came first and however
        // many times it is sent, so the flags and the sequence number don't change anything.
        auto const work = MidiBlePowerEvents::WorkForPowerEvent(powerEvent);

        if (!work.Any() || !m_initialized)
        {
            return S_OK;
        }

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            m_pendingResumeWork.Add(work);
        }

        LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());

        return S_OK;
    }
    CATCH_RETURN();
}


void
CMidi2BluetoothMidiEndpointManager::ProcessPendingResumeWork()
{
    try
    {
        MidiBlePowerEvents::ResumeWork work{ };

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            work = m_pendingResumeWork.Take();
        }

        if (!work.Any())
        {
            return;
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Handling a system resume", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingBool(work.ResynchronizeIncomingClocks, "resynchronize incoming clocks"),
            TraceLoggingBool(work.RestartStoppedDiscovery, "restart stopped discovery"),
            TraceLoggingBool(work.ReconnectDroppedDevices, "reconnect dropped devices")
        );

        if (work.ResynchronizeIncomingClocks)
        {
            for (auto const& connection : TransportState::Current().GetConnections())
            {
                if (connection != nullptr)
                {
                    connection->ResynchronizeIncomingClock();
                }
            }
        }

        if (work.RestartStoppedDiscovery && !IsStopping())
        {
            RestartStoppedWatchers();

            if (auto peripheral = TransportState::Current().GetPeripheral())
            {
                LOG_IF_FAILED(peripheral->RestartAdvertisingIfStopped());
            }
        }

        if (work.ReconnectDroppedDevices && !IsStopping())
        {
            ReconnectAfterResume();
        }
    }
    CATCH_LOG();
}


void
CMidi2BluetoothMidiEndpointManager::RestartStoppedWatchers()
{
    // Once Initialize has returned, only this worker and Shutdown touch the watchers, and Shutdown
    // joins this worker before it does. A watcher which is null was never started, because the
    // radio cannot connect to devices, so it stays that way.
    try
    {
        if (m_advertisementWatcher != nullptr)
        {
            auto const status = m_advertisementWatcher.Status();

            // Created means an earlier start threw before the watcher was running
            if (status == bt::Advertisement::BluetoothLEAdvertisementWatcherStatus::Created ||
                status == bt::Advertisement::BluetoothLEAdvertisementWatcherStatus::Stopped ||
                status == bt::Advertisement::BluetoothLEAdvertisementWatcherStatus::Aborted)
            {
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Restarting the BLE advertisement watcher after a resume", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingUInt32(static_cast<uint32_t>(status), "watcher status")
                );

                try
                {
                    if (m_advertisementReceivedToken)
                    {
                        m_advertisementWatcher.Received(m_advertisementReceivedToken);
                    }

                    if (m_advertisementStoppedToken)
                    {
                        m_advertisementWatcher.Stopped(m_advertisementStoppedToken);
                    }
                }
                CATCH_LOG();

                m_advertisementReceivedToken = {};
                m_advertisementStoppedToken = {};
                m_advertisementWatcher = nullptr;

                LOG_IF_FAILED(StartAdvertisementWatcher());
            }
        }
    }
    CATCH_LOG();

    try
    {
        if (m_deviceWatcher != nullptr)
        {
            auto const status = m_deviceWatcher.Status();

            if (status == enumeration::DeviceWatcherStatus::Created ||
                status == enumeration::DeviceWatcherStatus::Stopped ||
                status == enumeration::DeviceWatcherStatus::Aborted)
            {
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Restarting the BLE MIDI GATT service watcher after a resume", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingUInt32(static_cast<uint32_t>(status), "watcher status")
                );

                try
                {
                    if (m_deviceWatcherAddedToken)
                    {
                        m_deviceWatcher.Added(m_deviceWatcherAddedToken);
                    }

                    if (m_deviceWatcherUpdatedToken)
                    {
                        m_deviceWatcher.Updated(m_deviceWatcherUpdatedToken);
                    }

                    if (m_deviceWatcherRemovedToken)
                    {
                        m_deviceWatcher.Removed(m_deviceWatcherRemovedToken);
                    }
                }
                CATCH_LOG();

                m_deviceWatcherAddedToken = {};
                m_deviceWatcherUpdatedToken = {};
                m_deviceWatcherRemovedToken = {};
                m_deviceWatcher = nullptr;

                // The new watcher reports every paired device again, which is also what queues a
                // connect for one which is remembered.
                LOG_IF_FAILED(StartGattServiceWatcher());
            }
        }
    }
    CATCH_LOG();
}


void
CMidi2BluetoothMidiEndpointManager::ReconnectAfterResume()
{
    // A link Windows was maintaining may have been closed for the sleep. The endpoint is kept for
    // it, as for any dropped link, so apps carry on once it is back.
    for (auto const& connection : TransportState::Current().GetConnections())
    {
        if (IsStopping())
        {
            return;
        }

        if (connection != nullptr && !connection->IsPeripheral())
        {
            connection->RequestLinkAfterResume();
        }
    }

    std::vector<winrt::hstring> wanted;

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        for (auto const& deviceId : m_desiredConnections)
        {
            if (m_connectAttemptsInProgress.contains(deviceId))
            {
                continue;
            }

            // Failures from before the sleep say nothing about whether the device is there now
            m_lastConnectAttemptTimestamp.erase(deviceId);
            m_consecutiveConnectFailures.erase(deviceId);

            wanted.push_back(deviceId);
        }
    }

    // Copied out before the loop because QueueConnectIfWanted takes the same lock. It skips a
    // device which already has a connection, so a connected one is not touched.
    for (auto const& deviceId : wanted)
    {
        QueueConnectIfWanted(deviceId, ConnectTrigger::Requested);
    }
}


// A message handed to a BLE link is not sent immediately: it waits for the next connection event,
// so on average it waits half a connection interval. That mean wait is what the outbound scheduler
// compensates for. The interval is negotiated by the link rather than chosen by us and can change
// during a connection, so this is written whenever it does, not only at endpoint creation.
_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::UpdateCalculatedLatency(
    std::wstring const& endpointDeviceInterfaceId,
    uint16_t const connectionIntervalUnits)
{
    if (endpointDeviceInterfaceId.empty() || connectionIntervalUnits == 0)
    {
        return;
    }

    // Reached from a Bluetooth callback when the link renegotiates, and writing the property calls
    // into the service, so the worker does it. Only the latest interval for an endpoint matters.
    try
    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        m_pendingLatencyUpdates.insert_or_assign(endpointDeviceInterfaceId, connectionIntervalUnits);
    }
    CATCH_LOG_RETURN();

    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::WriteCalculatedLatency(
    std::wstring const& endpointDeviceInterfaceId,
    uint16_t const connectionIntervalUnits)
{
    auto const midiDeviceManager = DeviceManager();

    if (endpointDeviceInterfaceId.empty() || connectionIntervalUnits == 0 || midiDeviceManager == nullptr)
    {
        return;
    }

    uint64_t const halfIntervalMicroseconds =
        (static_cast<uint64_t>(connectionIntervalUnits) * MIDI_BLE_CONNECTION_INTERVAL_UNIT_MICROSECONDS) / 2;

    uint64_t latencyTicks =
        (halfIntervalMicroseconds * internal::GetMidiTimestampFrequency()) / MICROSECONDS_PER_SECOND;

    DEVPROPERTY props[] =
    {
        { { PKEY_MIDI_MidiOutCalculatedLatencyTicks, DEVPROP_STORE_SYSTEM, nullptr },
          DEVPROP_TYPE_UINT64, static_cast<ULONG>(sizeof(uint64_t)), (PVOID)&latencyTicks },
    };

    LOG_IF_FAILED(midiDeviceManager->UpdateEndpointProperties(
        endpointDeviceInterfaceId.c_str(),
        ARRAYSIZE(props),
        props));

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Wrote calculated outgoing latency for BLE endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD),
        TraceLoggingUInt16(connectionIntervalUnits, "connection interval units"),
        TraceLoggingUInt64(halfIntervalMicroseconds, "calculated latency microseconds")
    );
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::OnConnectionDropped(winrt::hstring const& deviceId)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"A connected BLE MIDI device dropped its link", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id")
    );

    // Only the connected flag. UpdateDiscoveredDeviceConnectionState would also clear the protocol
    // and the endpoint id, which are both still true of this device while the link is down.
    bool assumedPairingRequired{ false };

    // Read before the lock is taken, because the connection table has its own.
    bool receivedAnyMessages{ false };

    if (auto const connection = TransportState::Current().GetConnectionByDeviceId(deviceId))
    {
        receivedAnyMessages = connection->MessagesReceived() > 0;
    }

    {
        auto lock = m_discoveredDevicesLock.lock_exclusive();

        if (auto entry = m_discoveredDevices.find(deviceId); entry != m_discoveredDevices.end())
        {
            entry->second.IsConnected = false;

            auto const now = NowInMilliseconds();

            auto const linkWasBrief =
                entry->second.ConnectedSinceTimestamp != 0 &&
                now >= entry->second.ConnectedSinceTimestamp &&
                now - entry->second.ConnectedSinceTimestamp < MIDI_BLE_UNPAIRED_EARLY_DROP_MS;

            auto const evaluation = MidiBleUtilities::EvaluateUnpairedDrop(
                entry->second.UnpairedEarlyDropCount,
                entry->second.IsPaired,
                linkWasBrief,
                receivedAnyMessages,
                MIDI_BLE_UNPAIRED_EARLY_DROPS_BEFORE_PAIRING_ASSUMED);

            entry->second.UnpairedEarlyDropCount = evaluation.EarlyDropCount;

            if (evaluation.AssumePairingRequired && !entry->second.RequiresPairing)
            {
                entry->second.RequiresPairing = true;
                assumedPairingRequired = true;
            }

            entry->second.ConnectedSinceTimestamp = 0;
        }
    }

    if (assumedPairingRequired)
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"An unpaired device keeps dropping its link moments after connecting, which is what a device asking for security over SMP looks like. Treating it as needing pairing.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id")
        );
    }

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        // First drop wins, so a device which flaps does not keep resetting its own retention clock.
        m_connectionDropTimestamp.try_emplace(deviceId, NowInMilliseconds());
    }

    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::OnNotificationSubscriptionLost(winrt::hstring const& deviceId)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_WARNING,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Rebuilding a BLE MIDI connection which could not turn notifications back on", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id")
    );

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        // a device the customer has since disconnected is already being torn down, and stays down
        if (m_desiredConnections.find(deviceId) == m_desiredConnections.end())
        {
            return;
        }

        // Torn down without being forgotten, then connected from scratch in the same worker pass,
        // because disconnects run first.
        m_pendingDisconnectRequests.push_back(deviceId);
        m_consecutiveConnectFailures.erase(deviceId);
        std::erase(m_pendingRetryRequests, deviceId);

        if (std::find(m_pendingConnectRequests.begin(), m_pendingConnectRequests.end(), deviceId) == m_pendingConnectRequests.end())
        {
            m_pendingConnectRequests.push_front(deviceId);
        }
    }

    LOG_IF_FAILED(WakeupBackgroundEndpointCreatorThread());
}


void
CMidi2BluetoothMidiEndpointManager::EnforceOfflineRetention()
{
    std::vector<winrt::hstring> expired;

    auto const now = NowInMilliseconds();

    for (auto const& connection : TransportState::Current().GetConnections())
    {
        if (connection == nullptr || connection->IsPeripheral())
        {
            continue;
        }

        auto const deviceId = connection->DeviceId();

        if (connection->IsDeviceConnected())
        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            m_connectionDropTimestamp.erase(deviceId);

            continue;
        }

        auto const retentionSeconds = TransportState::Current().GetEffectiveOfflineRetentionSeconds(deviceId);

        if (retentionSeconds == MidiBleProtocol::OfflineRetentionKeepAlways)
        {
            continue;
        }

        uint64_t droppedAt{ 0 };

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            auto entry = m_connectionDropTimestamp.find(deviceId);

            if (entry == m_connectionDropTimestamp.end())
            {
                // Offline without a recorded drop, which happens if the link was already down when
                // the connection was made. Treated as dropping now so it still ages out.
                m_connectionDropTimestamp.try_emplace(deviceId, now);

                continue;
            }

            droppedAt = entry->second;
        }

        if (now < droppedAt + (static_cast<uint64_t>(retentionSeconds) * 1000ull))
        {
            continue;
        }

        expired.push_back(deviceId);
    }

    for (auto const& deviceId : expired)
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Removing the endpoint of a device which has been offline past its retention", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id"),
            TraceLoggingInt32(TransportState::Current().GetEffectiveOfflineRetentionSeconds(deviceId), "retention seconds")
        );

        // Deliberately not DisconnectDevice: the device stays in the wanted set, so it reconnects
        // and its endpoint is rebuilt as soon as it comes back.
        LOG_IF_FAILED(DisconnectDeviceInternal(deviceId));

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            m_connectionDropTimestamp.erase(deviceId);

            // The device is wanted again straight away, so an immediate retention does not have to
            // wait out the retry interval before its endpoint can come back.
            m_lastConnectAttemptTimestamp.erase(deviceId);
        }
    }
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::DisconnectDevice(winrt::hstring const& deviceId)
{
    // Reached from a configuration call, where an exception would take the service down
    try
    {
        RETURN_HR_IF(E_INVALIDARG, deviceId.empty());

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            // the user no longer wants this device, so stop retrying it
            m_desiredConnections.erase(deviceId);
            m_lastConnectAttemptTimestamp.erase(deviceId);
            m_consecutiveConnectFailures.erase(deviceId);
            std::erase(m_pendingConnectRequests, deviceId);
            std::erase(m_pendingRetryRequests, deviceId);

            m_pendingDisconnectRequests.push_back(deviceId);
        }

        RETURN_IF_FAILED(WakeupBackgroundEndpointCreatorThread());

        return S_OK;
    }
    CATCH_RETURN();
}


HRESULT
CMidi2BluetoothMidiEndpointManager::WakeupBackgroundEndpointCreatorThread()
{
    m_backgroundEndpointCreatorThreadWakeup.Signal();

    return S_OK;
}


HRESULT
CMidi2BluetoothMidiEndpointManager::StartBackgroundEndpointCreator()
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    m_backgroundEndpointCreatorThread = std::jthread([this](std::stop_token stopToken)
        {
            // LOG_IF_FAILED handles an HRESULT, not an exception, and an exception leaving a
            // jthread body terminates the whole service.
            try
            {
                LOG_IF_FAILED(EndpointCreatorWorker(stopToken));
            }
            CATCH_LOG();
        });

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::EndpointCreatorWorker(std::stop_token stopToken)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

        // COM and WinRT calls from this thread fail CO_E_NOTINITIALIZED without this
        winrt::init_apartment();

        // Without this the thread parks in wait() and never sees the stop request, so the jthread
        // destructor's join would hang forever. It signals under the queue lock: see
        // MidiBleWorkerWakeup for why a stop raised outside it can be lost.
        std::stop_callback wakeOnStop{ stopToken, [this]() { m_backgroundEndpointCreatorThreadWakeup.SignalStop(m_pendingRequestsLock); } };

        while (!stopToken.stop_requested())
        {
            try
            {
                winrt::hstring connectRequest{ };
                std::deque<winrt::hstring> disconnectRequests;
                std::deque<std::wstring> negotiations;
                winrt::hstring nameResolution{ };
                std::map<std::wstring, uint16_t> latencyUpdates;
                bool peripheralClientChanged{ false };

                bool haveWork{ false };
                bool haveWantedDevices{ false };
                bool stopping{ false };

                {
                    auto lock = m_pendingRequestsLock.lock_exclusive();

                    // One connection per pass, so a request which arrives during a slow attempt
                    // waits for that attempt only, not for everything queued before it.
                    if (!m_pendingConnectRequests.empty())
                    {
                        connectRequest = m_pendingConnectRequests.front();
                        m_pendingConnectRequests.pop_front();
                    }
                    else if (!m_pendingRetryRequests.empty())
                    {
                        connectRequest = m_pendingRetryRequests.front();
                        m_pendingRetryRequests.pop_front();
                    }

                    // One name per pass as well. Each lookup can take a full Bluetooth timeout, so
                    // a crowd of nameless devices must not hold up a connection.
                    if (!m_pendingNameResolutions.empty())
                    {
                        nameResolution = m_pendingNameResolutions.front();
                        m_pendingNameResolutions.pop_front();
                    }

                    disconnectRequests.swap(m_pendingDisconnectRequests);
                    negotiations.swap(m_pendingNegotiations);
                    latencyUpdates.swap(m_pendingLatencyUpdates);

                    peripheralClientChanged = m_peripheralClientChangePending;
                    m_peripheralClientChangePending = false;

                    haveWork =
                        !connectRequest.empty() ||
                        !disconnectRequests.empty() ||
                        !negotiations.empty() ||
                        !nameResolution.empty() ||
                        !latencyUpdates.empty() ||
                        peripheralClientChanged;

                    if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
                    {
                        // Taken by ProcessPendingResumeWork later in this pass
                        if (m_pendingResumeWork.HasWork())
                        {
                            haveWork = true;
                        }
                    }
                    else
                    {
                        // No resume work.
                    }

                    haveWantedDevices = !m_desiredConnections.empty();

                    // Reset under the same lock the producers queue under. Resetting outside it can
                    // clear a signal raised for work queued after the swap, and the worker then sleeps
                    // with a request sitting in the queue. The stop request is checked here too, for
                    // the same reason.
                    if (!haveWork)
                    {
                        stopping = !m_backgroundEndpointCreatorThreadWakeup.PrepareToSleep(stopToken.stop_requested());
                    }
                }

                if (stopping)
                {
                    break;
                }

                if (!haveWork)
                {
                    if (haveWantedDevices)
                    {
                        // Timed rather than infinite. Advertisements are the usual trigger for a connect,
                        // but a bonded device which is not advertising produces none, so a device that
                        // failed once would otherwise never be tried again.
                        m_backgroundEndpointCreatorThreadWakeup.Sleep(MIDI_BLE_CONNECT_SWEEP_INTERVAL_MS);

                        if (!stopToken.stop_requested())
                        {
                            EnforceOfflineRetention();
                            QueueWantedConnections();
                        }
                    }
                    else
                    {
                        // Nothing is remembered, so a timer would have nothing to retry. A machine with no
                        // Bluetooth MIDI devices configured should not wake this thread at all.
                        m_backgroundEndpointCreatorThreadWakeup.Sleep(INFINITE);
                    }

                    continue;
                }

                // disconnects run first so a reconnect request in the same pass gets a clean slate
                for (auto const& deviceId : disconnectRequests)
                {
                    if (stopToken.stop_requested())
                    {
                        break;
                    }

                    LOG_IF_FAILED(DisconnectDeviceInternal(deviceId));
                }

                if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
                {
                    if (!stopToken.stop_requested())
                    {
                        ProcessPendingResumeWork();
                    }
                }
                else
                {
                    // No resume work.
                }

                if (peripheralClientChanged && !stopToken.stop_requested())
                {
                    LOG_IF_FAILED(ProcessPeripheralClientChange());
                }

                if (!connectRequest.empty() && !stopToken.stop_requested())
                {
                    LOG_IF_FAILED(ConnectDeviceInternal(connectRequest));
                }

                for (auto const& latencyUpdate : latencyUpdates)
                {
                    if (stopToken.stop_requested())
                    {
                        break;
                    }

                    WriteCalculatedLatency(latencyUpdate.first, latencyUpdate.second);
                }

                for (auto const& endpointDeviceInterfaceId : negotiations)
                {
                    if (stopToken.stop_requested())
                    {
                        break;
                    }

                    LOG_IF_FAILED(InitiateDiscoveryAndNegotiation(endpointDeviceInterfaceId));
                }

                // last, because it is cosmetic and must never delay a connection
                if (!nameResolution.empty() && !stopToken.stop_requested())
                {
                    LOG_IF_FAILED(ResolveDeviceNameInternal(nameResolution));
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

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::ConnectDeviceInternal(winrt::hstring const& deviceId)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        winrt::hstring failureDetail{};
        uint32_t errorCode{ BLUETOOTH_MIDI_ERROR_CODE_UNKNOWN_ERROR };

        auto hr = ConnectDeviceCore(deviceId, failureDetail, errorCode);

        RecordConnectResult(deviceId, hr, failureDetail, errorCode);

        return hr;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::ConnectDeviceCore(
    winrt::hstring const& deviceId,
    winrt::hstring& failureDetail,
    uint32_t& errorCode
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id")
    );

    failureDetail = L"";
    errorCode = BLUETOOTH_MIDI_ERROR_CODE_UNKNOWN_ERROR;

    if (TransportState::Current().GetConnectionByDeviceId(deviceId) != nullptr)
    {
        return S_OK;
    }

    // Opening a GATT session takes seconds, and nothing else can tell a device being worked on
    // from one merely waiting to be retried.
    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        m_connectAttemptsInProgress.insert(deviceId);
    }

    auto clearAttemptInProgress = wil::scope_exit([&]()
        {
            auto lock = m_pendingRequestsLock.lock_exclusive();

            m_connectAttemptsInProgress.erase(deviceId);
        });

    MidiBleProtocol::DiscoveredDevice discoveredDevice{};

    if (!TryGetDiscoveredDevice(deviceId, discoveredDevice) || discoveredDevice.BluetoothAddress == 0)
    {
        failureDetail = internal::ResourceGetHString(IDS_CONNECT_DEVICE_NOT_DISCOVERED);
        errorCode = BLUETOOTH_MIDI_ERROR_CODE_DEVICE_NOT_DISCOVERED;
        RETURN_IF_FAILED(E_NOTFOUND);
    }

    bt::BluetoothLEDevice bleDevice{ nullptr };
    gatt::GattDeviceService service{ nullptr };
    gatt::GattSession session{ nullptr };
    BleMidiCharacteristicSelection selection{};

    bool connectionOwnsResources{ false };

    // Windows hands back a cached BluetoothLEDevice for an address, so one left open here is the
    // object a later attempt is given, stale DeviceInformation snapshot and all.
    auto closeResources = wil::scope_exit([&]() noexcept
    {
        if (connectionOwnsResources)
        {
            return;
        }

        MidiBleUtilities::CloseIfOpen(service);
        MidiBleUtilities::CloseIfOpen(session);
        MidiBleUtilities::CloseIfOpen(bleDevice);
    });

    // Declared after closeResources so it runs first, while the device can still be asked. A link
    // slower than BLE MIDI allows is a likely reason a device gave up, and it is something the
    // customer can change, so a failed attempt says so. Success clears failureDetail.
    auto noteSlowConnectionInterval = wil::scope_exit([&]() noexcept
    {
        if (failureDetail.empty() || bleDevice == nullptr)
        {
            return;
        }

        try
        {
            auto const parameters = bleDevice.GetConnectionParameters();

            if (parameters != nullptr && parameters.ConnectionInterval() > MIDI_BLE_MAXIMUM_CONNECTION_INTERVAL_UNITS)
            {
                auto const milliseconds =
                    (static_cast<double>(parameters.ConnectionInterval()) * MIDI_BLE_CONNECTION_INTERVAL_UNIT_MICROSECONDS) / 1000.0;

                failureDetail = failureDetail + L" " + FormatResourceString(IDS_CONNECT_SLOW_CONNECTION_INTERVAL, milliseconds);
            }
        }
        catch (...)
        {
            // the link is already gone, so there is nothing to add
        }
    });

    try
    {
        bleDevice = MidiBleUtilities::AwaitWithTimeout(
            MidiBleUtilities::OpenBluetoothDeviceAsync(discoveredDevice.BluetoothAddress, discoveredDevice.AddressType),
            MidiBleUtilities::BleConnectOperationTimeoutMilliseconds,
            bt::BluetoothLEDevice{ nullptr });

        if (bleDevice == nullptr)
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_DEVICE_NOT_AVAILABLE);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_DEVICE_NOT_AVAILABLE;
            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_AVAILABLE));
        }

        if (discoveredDevice.Name.empty())
        {
            discoveredDevice.Name = bleDevice.Name();
        }

        auto const pairingState = MidiBleUtilities::GetPairingState(bleDevice);

        auto const lookup = MidiBleUtilities::LookupBleMidiService(bleDevice, discoveredDevice.GattServiceDeviceId);

        service = lookup.Service;

        // Everything a "it will not connect" report needs, in one event: what the radio said,
        // what the device said, and whether the two ends are bonded.
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI service lookup finished", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id"),
            TraceLoggingBool(lookup.Service != nullptr, "service found"),
            TraceLoggingBool(lookup.StatusKnown, "gatt status known"),
            TraceLoggingUInt32(static_cast<uint32_t>(lookup.Status), "gatt communication status"),
            TraceLoggingBool(lookup.TimedOut, "timed out"),
            TraceLoggingBool(lookup.Failed, "call failed"),
            TraceLoggingBool(lookup.OpenedFromServiceNode, "opened from service node"),
            TraceLoggingBool(lookup.OpenedFromServiceList, "opened from service list"),
            TraceLoggingHResult(lookup.ErrorCode, "error code"),
            TraceLoggingUInt32(MidiBleUtilities::BleConnectOperationTimeoutMilliseconds, "timeout ms"),
            TraceLoggingBool(lookup.HasProtocolError, "has att error"),
            TraceLoggingUInt8(lookup.ProtocolError, "att error"),
            TraceLoggingBool(lookup.RequiresPairing, "requires pairing"),
            TraceLoggingBool(lookup.ByUuid.StatusKnown, "by uuid status known"),
            TraceLoggingUInt32(static_cast<uint32_t>(lookup.ByUuid.Status), "by uuid status"),
            TraceLoggingBool(lookup.ByUuid.TimedOut, "by uuid timed out"),
            TraceLoggingBool(lookup.ByUuid.Failed, "by uuid call failed"),
            TraceLoggingHResult(lookup.ByUuid.ErrorCode, "by uuid error code"),
            TraceLoggingUInt32(lookup.ByUuid.ResultCount, "by uuid service count"),
            TraceLoggingBool(lookup.ServiceList.Attempted, "service list tried"),
            TraceLoggingBool(lookup.ServiceList.StatusKnown, "service list status known"),
            TraceLoggingUInt32(static_cast<uint32_t>(lookup.ServiceList.Status), "service list status"),
            TraceLoggingBool(lookup.ServiceList.TimedOut, "service list timed out"),
            TraceLoggingBool(lookup.ServiceList.Failed, "service list call failed"),
            TraceLoggingHResult(lookup.ServiceList.ErrorCode, "service list error code"),
            TraceLoggingUInt32(lookup.ServiceList.ResultCount, "service list service count"),
            TraceLoggingBool(pairingState.Known, "pairing state known"),
            TraceLoggingBool(pairingState.IsPaired, "is paired"),
            TraceLoggingBool(pairingState.CanPair, "can pair"),
            TraceLoggingUInt32(pairingState.ProtectionLevel, "pairing protection level"),
            TraceLoggingBool(discoveredDevice.IsPaired, "listed as paired"),
            TraceLoggingBool(discoveredDevice.PairingStateKnown, "listed pairing state known"),

            // whether the link is still up after the lookup is what separates a device which
            // dropped us from one which was simply never reachable
            TraceLoggingUInt32(static_cast<uint32_t>(bleDevice.ConnectionStatus()), "connection status after lookup")
        );

        if (IsStopping())
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_SHUTTING_DOWN);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_OPERATION_ABORTED;
            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED));
        }

        if (service == nullptr)
        {
            if (lookup.RequiresPairing)
            {
                failureDetail = internal::ResourceGetHString(IDS_CONNECT_PAIRING_REQUIRED);
                errorCode = BLUETOOTH_MIDI_ERROR_CODE_PAIRING_REQUIRED;
                RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
            }

            // A call the system failed outright is not a timeout, and the two need different
            // advice. The HRESULT is the only field which names the real fault, so it goes in
            // front of the customer rather than staying in a trace nobody captures.
            if (lookup.Failed)
            {
                // Pairing gives Windows the service node, the one route which does not go through
                // the query that failed.
                auto const pairingMayHelp = pairingState.Known && !pairingState.IsPaired && pairingState.CanPair;

                failureDetail = FormatResourceString(
                    pairingMayHelp ? IDS_CONNECT_SERVICE_READ_FAILED_PAIRING_MAY_HELP : IDS_CONNECT_SERVICE_READ_FAILED,
                    static_cast<uint32_t>(lookup.ErrorCode));

                errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_CALL_FAILED;
                RETURN_IF_FAILED(FAILED(lookup.ErrorCode) ? lookup.ErrorCode : E_FAIL);
            }

            // A device which stops answering partway through is not the same as one the radio
            // could not reach, and the difference is what the customer has to act on. Devices
            // which demand encryption drop the link rather than returning an ATT error.
            if (lookup.TimedOut || !lookup.StatusKnown)
            {
                failureDetail = internal::ResourceGetHString(pairingState.Known && !pairingState.IsPaired && pairingState.CanPair ?
                    IDS_CONNECT_STOPPED_ANSWERING_PAIRING_MAY_HELP :
                    IDS_CONNECT_STOPPED_ANSWERING);

                errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_TIMEOUT;
                RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
            }

            switch (lookup.Status)
            {
            case gatt::GattCommunicationStatus::Unreachable:
                // by far the most common outcome: BLE peripherals sleep aggressively
                failureDetail = DescribeUnreachableDevice(discoveredDevice.LastSeenTimestamp);
                errorCode = BLUETOOTH_MIDI_ERROR_CODE_DEVICE_UNREACHABLE;
                break;

            case gatt::GattCommunicationStatus::AccessDenied:
                failureDetail = internal::ResourceGetHString(IDS_CONNECT_SERVICE_ACCESS_DENIED);
                errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_ACCESS_DENIED;
                break;

            case gatt::GattCommunicationStatus::ProtocolError:
                failureDetail = DescribeProtocolError(lookup.HasProtocolError, lookup.ProtocolError);
                errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_PROTOCOL_ERROR;
                break;

            default:
                failureDetail = internal::ResourceGetHString(IDS_CONNECT_MIDI_SERVICE_NOT_FOUND);
                errorCode = BLUETOOTH_MIDI_ERROR_CODE_MIDI_SERVICE_NOT_FOUND;
                break;
            }

            RETURN_IF_FAILED(E_NOTFOUND);
        }

        auto openStatus = MidiBleUtilities::AwaitWithTimeout(
            service.OpenAsync(gatt::GattSharingMode::SharedReadAndWrite),
            MidiBleUtilities::BleConnectOperationTimeoutMilliseconds,
            gatt::GattOpenStatus::Unspecified);

        if (openStatus == gatt::GattOpenStatus::AccessDenied)
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_OPEN_ACCESS_DENIED);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_GATT_ACCESS_DENIED;
            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
        }

        if (openStatus == gatt::GattOpenStatus::SharingViolation)
        {
            // the in-box Bluetooth MIDI 1.0 stack claims paired devices and holds them exclusively
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_DEVICE_IN_USE);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_DEVICE_IN_USE;
            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION));
        }

        if (openStatus != gatt::GattOpenStatus::Success && openStatus != gatt::GattOpenStatus::AlreadyOpened)
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_OPEN_FAILED);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_SESSION_CREATION_FAILED;
            RETURN_IF_FAILED(E_FAIL);
        }

        selection = SelectPreferredMidiCharacteristic(bleDevice, service);

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI characteristic lookup finished", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id"),
            TraceLoggingUInt32(static_cast<uint32_t>(selection.Protocol), "protocol"),
            TraceLoggingBool(selection.FoundInCharacteristicList, "found in characteristic list"),
            TraceLoggingBool(selection.Ump.StatusKnown, "ump status known"),
            TraceLoggingUInt32(static_cast<uint32_t>(selection.Ump.Status), "ump status"),
            TraceLoggingBool(selection.Ump.TimedOut, "ump timed out"),
            TraceLoggingBool(selection.Ump.Failed, "ump call failed"),
            TraceLoggingHResult(selection.Ump.ErrorCode, "ump error code"),
            TraceLoggingUInt8(selection.Ump.ProtocolError, "ump att error"),
            TraceLoggingUInt32(selection.Ump.ResultCount, "ump count"),
            TraceLoggingBool(selection.Midi1.Attempted, "midi1 tried"),
            TraceLoggingBool(selection.Midi1.StatusKnown, "midi1 status known"),
            TraceLoggingUInt32(static_cast<uint32_t>(selection.Midi1.Status), "midi1 status"),
            TraceLoggingBool(selection.Midi1.TimedOut, "midi1 timed out"),
            TraceLoggingBool(selection.Midi1.Failed, "midi1 call failed"),
            TraceLoggingHResult(selection.Midi1.ErrorCode, "midi1 error code"),
            TraceLoggingUInt8(selection.Midi1.ProtocolError, "midi1 att error"),
            TraceLoggingUInt32(selection.Midi1.ResultCount, "midi1 count"),
            TraceLoggingBool(selection.CharacteristicList.Attempted, "characteristic list tried"),
            TraceLoggingBool(selection.CharacteristicList.StatusKnown, "characteristic list status known"),
            TraceLoggingUInt32(static_cast<uint32_t>(selection.CharacteristicList.Status), "characteristic list status"),
            TraceLoggingBool(selection.CharacteristicList.TimedOut, "characteristic list timed out"),
            TraceLoggingBool(selection.CharacteristicList.Failed, "characteristic list call failed"),
            TraceLoggingHResult(selection.CharacteristicList.ErrorCode, "characteristic list error code"),
            TraceLoggingUInt32(selection.CharacteristicList.ResultCount, "characteristic list count"),
            TraceLoggingBool(MidiBleUtilities::IsLinkConnected(bleDevice), "link connected after lookup")
        );

        if (IsStopping())
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_SHUTTING_DOWN);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_OPERATION_ABORTED;
            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED));
        }

        if (selection.Protocol == MidiBleProtocol::Protocol::Unknown || selection.Characteristic == nullptr)
        {
            RETURN_IF_FAILED(DescribeCharacteristicSelectionFailure(selection, failureDetail, errorCode));
        }

        session = MidiBleUtilities::AwaitWithTimeout(
            gatt::GattSession::FromDeviceIdAsync(bleDevice.BluetoothDeviceId()),
            MidiBleUtilities::BleConnectOperationTimeoutMilliseconds,
            gatt::GattSession{ nullptr });

        if (session == nullptr)
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_SESSION_FAILED);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_SESSION_CREATION_FAILED;
            RETURN_IF_FAILED(E_FAIL);
        }

        // BLE devices drop out constantly. This asks the system to re-establish the link rather
        // than leaving an app holding an endpoint that has silently stopped working.
        session.MaintainConnection(true);

        // Both specifications make a connection interval of 15 ms or less mandatory and prefer the
        // lowest both ends support, with 7.5 ms recommended for live performance. WinRT offers
        // only presets and no way to name an interval, and the throughput-optimized one asks for
        // 15 ms as both floor and ceiling, so which preset is actually best is a measurement.
        try
        {
            auto const preference = TransportState::Current().GetConnectionParameterPreference();
            auto const preferredParameters = MidiBleUtilities::GetPreferredConnectionParameters(preference);

            if (preferredParameters != nullptr)
            {
                auto connectionParametersRequest = bleDevice.RequestPreferredConnectionParameters(preferredParameters);

                // Connection intervals are in units of 1.25 ms, so these are logged raw and
                // converted, because the preset's name says nothing about what it asks for.
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Requested preferred connection parameters", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(deviceId.c_str(), "device id"),
                    TraceLoggingWideString(
                        MidiBleUtilities::ConnectionParameterPreferenceToJsonString(preference).c_str(), "preference"),
                    TraceLoggingUInt16(preferredParameters.MinConnectionInterval(), "min interval units"),
                    TraceLoggingUInt16(preferredParameters.MaxConnectionInterval(), "max interval units"),
                    TraceLoggingFloat32(preferredParameters.MinConnectionInterval() * 1.25f, "min interval ms"),
                    TraceLoggingFloat32(preferredParameters.MaxConnectionInterval() * 1.25f, "max interval ms"),
                    TraceLoggingUInt32(
                        connectionParametersRequest != nullptr ? static_cast<uint32_t>(connectionParametersRequest.Status()) : 0xFFFFFFFF,
                        "request status")
                );

                // The request object must outlive the connection, because releasing it withdraws
                // the preference and the link reverts to the system default.
                if (connectionParametersRequest != nullptr)
                {
                    auto lock = m_connectionParameterRequestsLock.lock_exclusive();

                    m_connectionParameterRequests.insert_or_assign(deviceId, connectionParametersRequest);
                }
            }
            else
            {
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Leaving connection parameters to the system", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(deviceId.c_str(), "device id")
                );
            }
        }
        CATCH_LOG();
    }
    catch (...)
    {
        failureDetail = internal::ResourceGetHString(IDS_CONNECT_UNEXPECTED_ERROR);
        errorCode = BLUETOOTH_MIDI_ERROR_CODE_UNKNOWN_ERROR;
        RETURN_CAUGHT_EXCEPTION();
    }

    // Held only while a connection exists, so an attempt which fails from here on withdraws it
    auto releaseConnectionParameters = wil::scope_exit([&]() noexcept
        {
            auto lock = m_connectionParameterRequestsLock.lock_exclusive();

            m_connectionParameterRequests.erase(deviceId);
        });

    auto connection = std::make_shared<MidiBleConnection>();
    RETURN_IF_NULL_ALLOC(connection);

    errorCode = BLUETOOTH_MIDI_ERROR_CODE_NOTIFY_FAILED;
    failureDetail = internal::ResourceGetHString(IDS_CONNECT_SUBSCRIBE_FAILED);

    RETURN_IF_FAILED(connection->Initialize(
        deviceId,
        discoveredDevice.Name,
        selection.Protocol,
        bleDevice,
        service,
        selection.Characteristic,
        session));

    connectionOwnsResources = true;

    auto hr = connection->Start();

    if (FAILED(hr))
    {
        if (connection->RequiresPairing())
        {
            failureDetail = internal::ResourceGetHString(IDS_CONNECT_PAIRING_REQUIRED);
            errorCode = BLUETOOTH_MIDI_ERROR_CODE_PAIRING_REQUIRED;
        }

        LOG_IF_FAILED(connection->Shutdown());
        RETURN_IF_FAILED(hr);
    }

    // Registered before the endpoint exists, because activating it can bring a client in through
    // the bidi immediately and the bidi resolves its connection out of this table.
    RETURN_IF_FAILED(TransportState::Current().AddConnection(connection));

    errorCode = BLUETOOTH_MIDI_ERROR_CODE_ENDPOINT_CREATION_FAILED;
    failureDetail = internal::ResourceGetHString(IDS_CONNECT_ENDPOINT_CREATION_FAILED);

    hr = CreateEndpointForConnection(connection);

    if (FAILED(hr))
    {
        LOG_IF_FAILED(TransportState::Current().RemoveConnection(deviceId));
        RETURN_IF_FAILED(hr);
    }

    failureDetail = L"";
    errorCode = BLUETOOTH_MIDI_ERROR_CODE_UNKNOWN_ERROR;

    releaseConnectionParameters.release();

    UpdateDiscoveredDeviceConnectionState(
        deviceId,
        true,
        selection.Protocol,
        winrt::hstring{ connection->EndpointDeviceInterfaceId() });

    // A BLE MIDI 2.0 endpoint is a real UMP endpoint, so it goes through the normal endpoint
    // discovery and protocol negotiation. A BLE MIDI 1.0 endpoint has nothing to negotiate.
    if (selection.Protocol == MidiBleProtocol::Protocol::Midi2Ump)
    {
        LOG_IF_FAILED(InitiateDiscoveryAndNegotiation(connection->EndpointDeviceInterfaceId()));
    }

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"BLE MIDI device connected", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id"),
        TraceLoggingWideString(discoveredDevice.Name.c_str(), "name"),
        TraceLoggingUInt8(static_cast<uint8_t>(selection.Protocol), "protocol")
    );

    return S_OK;
}


_Use_decl_annotations_
void
CMidi2BluetoothMidiEndpointManager::RecordConnectResult(
    winrt::hstring const& deviceId,
    HRESULT const hr,
    winrt::hstring const& detail,
    uint32_t const errorCode
)
{
    {
        auto lock = m_discoveredDevicesLock.lock_exclusive();

        if (auto entry = m_discoveredDevices.find(deviceId); entry != m_discoveredDevices.end())
        {
            entry->second.LastConnectErrorHresult = SUCCEEDED(hr) ? 0 : static_cast<int32_t>(hr);
            entry->second.LastConnectErrorDetail = SUCCEEDED(hr) ? winrt::hstring{} : detail;
            entry->second.LastConnectErrorCode = SUCCEEDED(hr) ? 0 : errorCode;

            entry->second.RequiresPairing =
                FAILED(hr) && errorCode == BLUETOOTH_MIDI_ERROR_CODE_PAIRING_REQUIRED;

            if (SUCCEEDED(hr))
            {
                entry->second.ConnectedSinceTimestamp = NowInMilliseconds();
            }
        }
    }

    uint32_t consecutiveFailures{ 0 };

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();

        if (SUCCEEDED(hr))
        {
            m_consecutiveConnectFailures.erase(deviceId);
        }
        else if (m_desiredConnections.find(deviceId) != m_desiredConnections.end())
        {
            consecutiveFailures = ++m_consecutiveConnectFailures[deviceId];

            // Counted from the end of the attempt, so a slow failure does not use up the gap
            m_lastConnectAttemptTimestamp[deviceId] = NowInMilliseconds();
        }
    }

    if (FAILED(hr))
    {
        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_ERROR,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI device connection failed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id"),
            TraceLoggingWideString(detail.c_str(), "detail"),
            TraceLoggingUInt32(errorCode, "error code"),
            TraceLoggingUInt32(consecutiveFailures, "consecutive failures"),
            TraceLoggingHResult(hr, MIDI_TRACE_EVENT_HRESULT_FIELD)
        );
    }
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::ResolveDeviceNameInternal(winrt::hstring const& deviceId)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        MidiBleProtocol::DiscoveredDevice discoveredDevice{};

        RETURN_HR_IF(S_FALSE, !TryGetDiscoveredDevice(deviceId, discoveredDevice));
        RETURN_HR_IF(S_FALSE, !discoveredDevice.Name.empty());
        RETURN_HR_IF(S_FALSE, discoveredDevice.BluetoothAddress == 0);

        winrt::hstring resolvedName{};
        bool isPaired{ false };

        try
        {
            // Works for unpaired devices too: this reads what the Bluetooth stack already knows
            // about the device rather than connecting to it.
            auto bleDevice = MidiBleUtilities::AwaitWithTimeout(
                MidiBleUtilities::OpenBluetoothDeviceAsync(discoveredDevice.BluetoothAddress, discoveredDevice.AddressType),
                MidiBleUtilities::BleOperationTimeoutMilliseconds,
                bt::BluetoothLEDevice{ nullptr });

            if (bleDevice == nullptr)
            {
                return S_FALSE;
            }

            // Discovery runs this for every advertisement, so leaving it open is what puts a stale
            // cached device object in the way of the connect path later.
            auto closeDevice = wil::scope_exit([&]() noexcept
            {
                MidiBleUtilities::CloseIfOpen(bleDevice);
            });

            resolvedName = bleDevice.Name();

            // Windows supplies "Bluetooth <address>" when it has no name for the device. Accepting
            // that would stop the retries which are waiting for a scan response to arrive.
            if (MidiBleUtilities::IsSynthesizedBluetoothName(resolvedName, discoveredDevice.BluetoothAddress))
            {
                resolvedName = winrt::hstring{};
            }

            if (auto deviceInformation = bleDevice.DeviceInformation())
            {
                if (auto pairing = deviceInformation.Pairing())
                {
                    isPaired = pairing.IsPaired();
                }
            }
        }
        CATCH_RETURN();

        if (resolvedName.empty())
        {
            bool gaveUp{ false };

            {
                auto lock = m_pendingRequestsLock.lock_exclusive();

                if (auto attempts = m_nameResolutionAttempts.find(deviceId); attempts != m_nameResolutionAttempts.end())
                {
                    if (attempts->second.Count >= MIDI_BLE_NAME_RESOLUTION_MAX_ATTEMPTS && !attempts->second.GaveUp)
                    {
                        attempts->second.GaveUp = true;
                        gaveUp = true;
                    }
                }
            }

            if (gaveUp)
            {
                TraceLoggingWrite(
                    MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Could not resolve a name for this device. It will be listed by address.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(deviceId.c_str(), "device id")
                );

                // it is listable now, so a connection which was waiting on the name can proceed
                QueueConnectIfWanted(deviceId, ConnectTrigger::Requested);
            }

            return S_FALSE;
        }

        {
            auto lock = m_discoveredDevicesLock.lock_exclusive();

            if (auto entry = m_discoveredDevices.find(deviceId); entry != m_discoveredDevices.end())
            {
                if (entry->second.Name.empty())
                {
                    entry->second.Name = resolvedName;
                }

                entry->second.IsPaired = entry->second.IsPaired || isPaired;
            }
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Resolved a BLE MIDI device name which was not advertised", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceId.c_str(), "device id"),
            TraceLoggingWideString(resolvedName.c_str(), "name")
        );

        // a connection which was waiting on the name can proceed now that the endpoint can be named
        QueueConnectIfWanted(deviceId, ConnectTrigger::Requested);

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::DisconnectDeviceInternal(winrt::hstring const& deviceId)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceId.c_str(), "device id")
    );

    // Out of the table first, so a connect asked for while this one is still tearing down starts
    // a new connection instead of finding this one and doing nothing.
    auto connection = TransportState::Current().TakeConnection(deviceId);

    if (connection == nullptr)
    {
        UpdateDiscoveredDeviceConnectionState(deviceId, false, MidiBleProtocol::Protocol::Unknown, L"");

        return S_OK;
    }

    // Refuses sends, drops the queue, releases the callback and cuts the writer's Bluetooth wait
    // short, without waiting. The callback has to be gone before the endpoint goes, because
    // removal re-enters synchronously through the bidi's Shutdown.
    connection->BeginShutdown();

    // It is out of the table, so nothing else will shut it down
    auto shutdownConnection = wil::scope_exit([&]() noexcept { LOG_IF_FAILED(connection->Shutdown()); });

    auto const deviceInstanceId = connection->EndpointDeviceInstanceId();

    {
        auto lock = m_connectionParameterRequestsLock.lock_exclusive();

        m_connectionParameterRequests.erase(deviceId);
    }

    {
        auto lock = m_createdEndpointsLock.lock_exclusive();

        std::erase_if(m_createdEndpoints, [&deviceId](CreatedEndpointRecord const& record) { return record.DeviceId == deviceId; });
    }

    // Removed before the Bluetooth teardown below, which can take seconds on a busy link. Apps
    // see the device go as soon as it is asked for, not when the radio has finished.
    if (!deviceInstanceId.empty())
    {
        LOG_IF_FAILED(DeleteEndpoint(deviceInstanceId));
    }

    shutdownConnection.reset();

    UpdateDiscoveredDeviceConnectionState(deviceId, false, MidiBleProtocol::Protocol::Unknown, L"");

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::CreateEndpointForConnection(std::shared_ptr<MidiBleConnection> connection)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, connection);

    MidiBleProtocol::DiscoveredDevice discoveredDevice{};
    RETURN_HR_IF(E_NOTFOUND, !TryGetDiscoveredDevice(connection->DeviceId(), discoveredDevice));

    if (discoveredDevice.Name.empty())
    {
        discoveredDevice.Name = connection->DeviceName();
    }

    std::wstring endpointName{ discoveredDevice.Name };

    if (endpointName.empty())
    {
        endpointName = std::wstring{ FormatResourceString(IDS_UNNAMED_DEVICE_ENDPOINT_NAME, std::wstring{ discoveredDevice.Id }) };
    }

    bool const isUmpNative = connection->Protocol() == MidiBleProtocol::Protocol::Midi2Ump;

    return CreateEndpoint(
        connection,
        endpointName,
        internal::ResourceGetWString(isUmpNative ? IDS_MIDI2_ENDPOINT_DESCRIPTION : IDS_MIDI1_ENDPOINT_DESCRIPTION),
        BuildEndpointDeviceInstanceId(discoveredDevice),
        std::wstring{ discoveredDevice.Id });
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::CreateEndpoint(
    std::shared_ptr<MidiBleConnection> connection,
    std::wstring const& endpointName,
    std::wstring const& endpointDescription,
    std::wstring const& instanceId,
    std::wstring const& uniqueIdentifier
)
{
    // Declared HRESULT, so it must not throw: callers use RETURN_IF_FAILED and an
    // escaping WinRT exception would unwind past them into a worker thread.
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, connection);

        auto const midiDeviceManager = DeviceManager();
        RETURN_HR_IF_NULL(E_UNEXPECTED, midiDeviceManager);
        RETURN_HR_IF(E_UNEXPECTED, m_parentDeviceId.empty());
        RETURN_HR_IF(E_INVALIDARG, endpointName.empty());
        RETURN_HR_IF(E_INVALIDARG, instanceId.empty());

        bool const isUmpNative = connection->Protocol() == MidiBleProtocol::Protocol::Midi2Ump;

        std::wstring transportCode{ TRANSPORT_CODE };

        std::vector<DEVPROPERTY> interfaceDevProperties;

        // The user's customization is looked up before the device node is created, so an endpoint is
        // never published under the wrong name and then renamed a moment later.
        WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria matchCriteria{};
        matchCriteria.DeviceInstanceId = winrt::hstring{ instanceId };
        matchCriteria.TransportSuppliedEndpointName = winrt::hstring{ endpointName };

        std::wstring customName{};
        std::wstring customDescription{};
        std::shared_ptr<WindowsMidiServicesPluginConfigurationLib::MidiEndpointCustomProperties> customProperties{ nullptr };

        if (auto configurationManager = TransportState::Current().GetConfigurationManager())
        {
            customProperties = configurationManager->CustomPropertiesCache()->GetProperties(matchCriteria);

            if (customProperties != nullptr)
            {
                if (!customProperties->Name.empty())
                {
                    customName = customProperties->Name;
                }

                if (!customProperties->Description.empty())
                {
                    customDescription = customProperties->Description;
                }

                // image, MIDI 1.0 port naming, and the device capability hints
                customProperties->WriteNonCommonProperties(interfaceDevProperties);
            }
        }

        // The user's name is what every app shows, including those which know nothing about MIDI
        // properties, so it becomes the device node name and not only a MIDI property.
        std::wstring friendlyName = customName.empty() ? endpointName : customName;

        DEVPROP_BOOLEAN devPropTrue = DEVPROP_TRUE;

        // These two own the memory the group terminal block and name table properties point at, so
        // they have to outlive the ActivateEndpoint call below.
        std::vector<std::byte> groupTerminalBlockData{ };
        WindowsMidiServicesNamingLib::MidiEndpointNameTable nameTable{ };

        if (!isUmpNative)
        {
            // A BLE MIDI 1.0 device presents as a UMP endpoint but has no endpoint discovery to run,
            // so the service is told discovery is done and can create the MIDI 1.0 ports immediately
            // instead of waiting for a negotiation that will never happen.
            interfaceDevProperties.push_back({ { PKEY_MIDI_EndpointDiscoveryProcessComplete, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(devPropTrue)), (PVOID)&devPropTrue });

            LOG_IF_FAILED(MidiBleUtilities::BuildMidi1PortProperties(
                friendlyName,
                customProperties,
                groupTerminalBlockData,
                nameTable,
                interfaceDevProperties));
        }

        MIDIENDPOINTCOMMONPROPERTIES commonProperties{};

        commonProperties.TransportId = TRANSPORT_LAYER_GUID;
        commonProperties.EndpointDeviceType = MidiEndpointDeviceType::MidiEndpointDeviceType_Normal;
        commonProperties.FriendlyName = friendlyName.c_str();
        commonProperties.TransportCode = transportCode.c_str();
        commonProperties.EndpointName = endpointName.c_str();
        commonProperties.EndpointDescription = endpointDescription.c_str();
        commonProperties.CustomEndpointName = customName.empty() ? nullptr : customName.c_str();
        commonProperties.CustomEndpointDescription = customDescription.empty() ? nullptr : customDescription.c_str();
        commonProperties.UniqueIdentifier = uniqueIdentifier.c_str();

        // Either way the service sees UMP. The native format is what tells apps, and the service's
        // own transform selection, that the wire format is really a MIDI 1.0 byte stream.
        commonProperties.SupportedDataFormats = MidiDataFormats::MidiDataFormats_UMP;
        commonProperties.NativeDataFormat = isUmpNative ? MidiDataFormats::MidiDataFormats_UMP : MidiDataFormats::MidiDataFormats_ByteStream;

        UINT32 capabilities{ 0 };
        capabilities |= MidiEndpointCapabilities_SupportsMidi1Protocol;
        capabilities |= MidiEndpointCapabilities_SupportsMultiClient;
        capabilities |= MidiEndpointCapabilities_GenerateIncomingTimestamps;

        if (isUmpNative)
        {
            capabilities |= MidiEndpointCapabilities_SupportsMidi2Protocol;
        }

        commonProperties.Capabilities = (MidiEndpointCapabilities)capabilities;

        SW_DEVICE_CREATE_INFO createInfo{};
        createInfo.cbSize = sizeof(createInfo);
        createInfo.pszInstanceId = instanceId.c_str();
        createInfo.CapabilityFlags = SWDeviceCapabilitiesNone;
        createInfo.pszDeviceDescription = friendlyName.c_str();

        wil::unique_cotaskmem_string newDeviceInterfaceId;

        auto activateHR = midiDeviceManager->ActivateEndpoint(
            m_parentDeviceId.c_str(),
            false,                                          // when false, WinMM MIDI 1.0 ports are created as well
            MidiFlow::MidiFlowBidirectional,
            &commonProperties,
            (ULONG)interfaceDevProperties.size(),
            (ULONG)0,
            interfaceDevProperties.size() > 0 ? interfaceDevProperties.data() : nullptr,
            nullptr,
            &createInfo,
            &newDeviceInterfaceId);

        RETURN_IF_FAILED(activateHR);

        // S_FALSE means the instance id is already active and no interface id was returned, which
        // RETURN_IF_FAILED does not catch
        if (activateHR == S_FALSE || newDeviceInterfaceId.get() == nullptr)
        {
            TraceLoggingWrite(
                MidiBluetoothMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"This device already has an active endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(instanceId.c_str(), "instance id")
            );

            RETURN_IF_FAILED(HRESULT_FROM_WIN32(ERROR_DEVICE_ALREADY_ATTACHED));
        }

        connection->SetEndpointDeviceInstanceId(internal::NormalizeDeviceInstanceIdWStringCopy(instanceId));
        connection->SetEndpointDeviceInterfaceId(internal::NormalizeEndpointInterfaceIdWStringCopy(newDeviceInterfaceId.get()));

        {
            auto lock = m_createdEndpointsLock.lock_exclusive();

            m_createdEndpoints.push_back(CreatedEndpointRecord{
                connection->DeviceId(),
                winrt::hstring{ connection->EndpointDeviceInterfaceId() },
                winrt::hstring{ connection->EndpointDeviceInstanceId() },
                winrt::hstring{ endpointName } });
        }

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"BLE MIDI endpoint activated", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(instanceId.c_str(), "instance id"),
            TraceLoggingWideString(friendlyName.c_str(), "friendly name"),
            TraceLoggingWideString(newDeviceInterfaceId.get(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        return S_OK;
    }
    CATCH_RETURN()
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::RefreshMidi1PortsForRenamedEndpoint(
    winrt::hstring const& endpointDeviceInterfaceId,
    std::shared_ptr<WindowsMidiServicesPluginConfigurationLib::MidiEndpointCustomProperties> const customProperties
)
{
    RETURN_HR_IF(E_INVALIDARG, endpointDeviceInterfaceId.empty());

    auto const midiDeviceManager = DeviceManager();
    RETURN_HR_IF_NULL(E_UNEXPECTED, midiDeviceManager);

    auto connection = TransportState::Current().GetConnectionByEndpointDeviceInterfaceId(
        std::wstring{ endpointDeviceInterfaceId });

    // Only BLE MIDI 1.0 endpoints get their blocks from this transport. A BLE MIDI 2.0 endpoint
    // declares function blocks of its own during discovery, and the service names the ports
    // from those.
    RETURN_HR_IF(S_FALSE, connection == nullptr);
    RETURN_HR_IF(S_FALSE, connection->Protocol() != MidiBleProtocol::Protocol::Midi1);

    std::wstring portName{ };

    if (customProperties != nullptr && !customProperties->Name.empty())
    {
        portName = customProperties->Name;
    }
    else
    {
        // the customization was cleared, so the name reverts to the one the device reported
        auto lock = m_createdEndpointsLock.lock_exclusive();

        auto const record = std::find_if(
            m_createdEndpoints.begin(),
            m_createdEndpoints.end(),
            [&connection](CreatedEndpointRecord const& entry) { return entry.DeviceId == connection->DeviceId(); });

        RETURN_HR_IF(S_FALSE, record == m_createdEndpoints.end());

        portName = record->TransportSuppliedEndpointName;
    }

    RETURN_HR_IF(S_FALSE, portName.empty());

    std::vector<std::byte> groupTerminalBlockData{ };
    WindowsMidiServicesNamingLib::MidiEndpointNameTable nameTable{ };
    std::vector<DEVPROPERTY> properties{ };

    RETURN_IF_FAILED(MidiBleUtilities::BuildMidi1PortProperties(
        portName,
        customProperties,
        groupTerminalBlockData,
        nameTable,
        properties));

    RETURN_IF_FAILED(midiDeviceManager->UpdateEndpointProperties(
        endpointDeviceInterfaceId.c_str(),
        static_cast<ULONG>(properties.size()),
        properties.data()));

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Rebuilt MIDI 1.0 ports for renamed endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD),
        TraceLoggingWideString(portName.c_str(), "port name")
    );

    return S_OK;
}


_Use_decl_annotations_
winrt::hstring
CMidi2BluetoothMidiEndpointManager::FindMatchingInstantiatedEndpoint(
    WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& criteria)
{
    criteria.Normalize();

    auto lock = m_createdEndpointsLock.lock_exclusive();

    for (auto const& record : m_createdEndpoints)
    {
        WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria available{};

        available.EndpointDeviceId = record.EndpointDeviceId;
        available.DeviceInstanceId = record.DeviceInstanceId;
        available.TransportSuppliedEndpointName = record.TransportSuppliedEndpointName;

        if (available.Matches(criteria))
        {
            return available.EndpointDeviceId;
        }
    }

    return L"";
}


HRESULT
CMidi2BluetoothMidiEndpointManager::CreateParentDevice()
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    auto const midiDeviceManager = DeviceManager();
    RETURN_HR_IF_NULL(E_UNEXPECTED, midiDeviceManager);

    std::wstring parentDeviceName{ internal::ResourceGetWString(IDS_TRANSPORT_PARENT_DEVICE_NAME) };
    std::wstring parentDeviceId{ internal::NormalizeDeviceInstanceIdWStringCopy(TRANSPORT_PARENT_ID) };

    SW_DEVICE_CREATE_INFO createInfo = {};
    createInfo.cbSize = sizeof(createInfo);
    createInfo.pszInstanceId = parentDeviceId.c_str();
    createInfo.CapabilityFlags = SWDeviceCapabilitiesNone;
    createInfo.pszDeviceDescription = parentDeviceName.c_str();

    // The service allocates the returned id with CoTaskMemAlloc, and the caller frees it
    wil::unique_cotaskmem_string newDeviceId;

    RETURN_IF_FAILED(midiDeviceManager->ActivateVirtualParentDevice(
        0,
        nullptr,
        &createInfo,
        &newDeviceId
    ));

    RETURN_HR_IF_NULL(E_UNEXPECTED, newDeviceId.get());

    m_parentDeviceId = internal::NormalizeDeviceInstanceIdWStringCopy(newDeviceId.get());

    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(newDeviceId.get(), "New parent device instance id")
    );

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::DeleteEndpoint(
    std::wstring deviceInstanceId)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(deviceInstanceId.c_str(), "deviceShortInstanceId")
    );

    auto const midiDeviceManager = DeviceManager();
    RETURN_HR_IF_NULL(E_UNEXPECTED, midiDeviceManager);

    auto instanceId = internal::NormalizeDeviceInstanceIdWStringCopy(deviceInstanceId);

    RETURN_HR_IF(E_INVALIDARG, instanceId.empty());
    RETURN_IF_FAILED(midiDeviceManager->RemoveEndpoint(instanceId.c_str()));

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::InitiateDiscoveryAndNegotiation(
    std::wstring const& endpointDeviceInterfaceId
)
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    auto const midiProtocolManager = ProtocolManager();
    RETURN_HR_IF_NULL(E_UNEXPECTED, midiProtocolManager);
    RETURN_HR_IF(E_INVALIDARG, endpointDeviceInterfaceId.empty());

    ENDPOINTPROTOCOLNEGOTIATIONPARAMS negotiationParams{ };
    negotiationParams.PreferredMidiProtocol = MIDI_PROP_CONFIGURED_PROTOCOL_MIDI2;

    // PROVISIONAL, from BLE MIDI 2.0 Working Group discussion: JR Timestamps are asked for in both
    // directions through the normal negotiation. The service drops either request when the
    // device's Endpoint Info Notification says it cannot do it, and the connection turns JR on
    // only for what the device's own Stream Configuration Notification agrees to. A device which
    // declines simply gets messages with no JR, and its incoming messages are timestamped on
    // arrival.
    negotiationParams.PreferToSendJitterReductionTimestampsToEndpoint = true;
    negotiationParams.PreferToReceiveJitterReductionTimestampsFromEndpoint = true;

    RETURN_IF_FAILED(midiProtocolManager->DiscoverAndNegotiate(
        m_transportId,
        endpointDeviceInterfaceId.c_str(),
        negotiationParams
    ));

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2BluetoothMidiEndpointManager::QueueDiscoveryAndNegotiation(
    std::wstring const& endpointDeviceInterfaceId
)
{
    RETURN_HR_IF(E_INVALIDARG, endpointDeviceInterfaceId.empty());

    {
        auto lock = m_pendingRequestsLock.lock_exclusive();
        m_pendingNegotiations.push_back(endpointDeviceInterfaceId);
    }

    RETURN_IF_FAILED(WakeupBackgroundEndpointCreatorThread());

    return S_OK;
}


HRESULT
CMidi2BluetoothMidiEndpointManager::Shutdown()
{
    TraceLoggingWrite(
        MidiBluetoothMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    try
    {
        m_initialized = false;

        // Stopped before the worker is joined, so its client-changed callback cannot queue work for a
        // thread which is going away.
        if (auto peripheral = TransportState::Current().GetPeripheral())
        {
            peripheral->SetClientChangedCallback(nullptr);
        }

        // Stopped here rather than left to TransportState::Shutdown, so the GATT service provider
        // stops advertising before the worker is joined and gets its own short teardown budget
        // below.
        LOG_IF_FAILED(TransportState::Current().StopPeripheral());

        // Set only now, so peripheral teardown above keeps its own short budget. A connect attempt in
        // flight makes several Bluetooth calls back to back, and the join below cannot begin until
        // they return, so those abandon instead of running to their full timeouts.
        MidiBleUtilities::SetShuttingDown(true);

        // The worker's stop callback signals under the queue lock, which is what keeps this from
        // being lost. Signaled here too for a worker which has not registered that callback yet.
        m_backgroundEndpointCreatorThread.request_stop();
        m_backgroundEndpointCreatorThreadWakeup.SignalStop(m_pendingRequestsLock);

        if (m_backgroundEndpointCreatorThread.joinable() && m_backgroundEndpointCreatorThread.get_id() != std::this_thread::get_id())
        {
            m_backgroundEndpointCreatorThread.join();
        }

        try
        {
            if (m_advertisementWatcher != nullptr)
            {
                if (m_advertisementReceivedToken)
                {
                    m_advertisementWatcher.Received(m_advertisementReceivedToken);
                    m_advertisementReceivedToken = {};
                }

                if (m_advertisementStoppedToken)
                {
                    m_advertisementWatcher.Stopped(m_advertisementStoppedToken);
                    m_advertisementStoppedToken = {};
                }

                m_advertisementWatcher.Stop();
                m_advertisementWatcher = nullptr;
            }
        }
        CATCH_LOG();

        try
        {
            if (m_deviceWatcher != nullptr)
            {
                if (m_deviceWatcherAddedToken)
                {
                    m_deviceWatcher.Added(m_deviceWatcherAddedToken);
                }

                if (m_deviceWatcherRemovedToken)
                {
                    m_deviceWatcher.Removed(m_deviceWatcherRemovedToken);
                }

                if (m_deviceWatcherUpdatedToken)
                {
                    m_deviceWatcher.Updated(m_deviceWatcherUpdatedToken);
                }

                m_deviceWatcher.Stop();
                m_deviceWatcher = nullptr;
            }
        }
        CATCH_LOG();

        TransportState::Current().ShutdownAllConnections();

        {
            auto lock = m_connectionParameterRequestsLock.lock_exclusive();
            m_connectionParameterRequests.clear();
        }

        {
            auto lock = m_discoveredDevicesLock.lock_exclusive();
            m_discoveredDevices.clear();
        }

        {
            auto lock = m_pendingRequestsLock.lock_exclusive();
            m_pendingConnectRequests.clear();
            m_pendingRetryRequests.clear();
            m_pendingDisconnectRequests.clear();
            m_pendingNegotiations.clear();
            m_pendingNameResolutions.clear();
            m_pendingLatencyUpdates.clear();
            m_nameResolutionAttempts.clear();
        }

        // TransportState::Shutdown releases its reference to this object
        wil::com_ptr<CMidi2BluetoothMidiEndpointManager> keepAlive{ this };

        // Drops the transport's references to both managers. Held there, they lived until DLL unload
        // and then released service objects the service had already destroyed. This object's own
        // service pointers are released by its destructor, which now runs when the service lets go of
        // it, not here: a Bluetooth callback already running when its connection closed may still be
        // using them.
        TransportState::Current().Shutdown();

        TraceLoggingWrite(
            MidiBluetoothMidiTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

        return S_OK;
    }
    CATCH_RETURN();
}
