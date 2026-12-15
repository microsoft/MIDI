// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "pch.h"
#include "midi2.kstransport.h"

#include "MidiPnpUtilities.h"

#include "Feature_Servicing_MIDI2PortNamingRework.h"
#include "Feature_Servicing_MIDI2DuplicateDeviceNaming.h"
#include "Feature_Servicing_MIDI2SystemPowerEvents.h"
#include "Feature_Servicing_MIDI2KSReaddReenabledInterface.h"

using namespace wil;
using namespace winrt::Windows::Devices::Enumeration;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Foundation::Collections;
using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;

#define INITIAL_ENUMERATION_TIMEOUT_MS 10000

_Use_decl_annotations_
HRESULT
CMidi2KSMidiEndpointManager::Initialize(
    IMidiDeviceManager* midiDeviceManager,
    IMidiEndpointProtocolManager* midiEndpointProtocolManager
)
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    RETURN_HR_IF(E_INVALIDARG, nullptr == midiDeviceManager);
    RETURN_HR_IF(E_INVALIDARG, nullptr == midiEndpointProtocolManager);

    RETURN_IF_FAILED(midiDeviceManager->QueryInterface(__uuidof(IMidiDeviceManager), (void**)&m_midiDeviceManager));
    RETURN_IF_FAILED(midiEndpointProtocolManager->QueryInterface(__uuidof(IMidiEndpointProtocolManager), (void**)&m_midiProtocolManager));
    winrt::hstring deviceSelector(
        L"System.Devices.InterfaceClassGuid:=\"{6994AD04-93EF-11D0-A3CC-00A0C9223196}\" AND " \
        L"System.Devices.InterfaceEnabled:=System.StructuredQueryType.Boolean#True");

    try
    {
        m_Watcher = DeviceInformation::CreateWatcher(deviceSelector);
    }
    CATCH_RETURN();
    if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        // The watcher callbacks hand every change to the worker, so it starts before the watcher.
        RETURN_IF_FAILED(m_reconcileRequested.create(wil::EventOptions::None));

        try
        {
            m_reconcileThread = std::jthread(std::bind_front(&CMidi2KSMidiEndpointManager::ReconcileWorker, this));
        }
        CATCH_RETURN();

        RETURN_IF_FAILED(RegisterWatcherHandlers());
    }
    else
    {
        auto deviceAddedHandler = TypedEventHandler<DeviceWatcher, DeviceInformation>(this, &CMidi2KSMidiEndpointManager::OnDeviceAdded);
        auto deviceRemovedHandler = TypedEventHandler<DeviceWatcher, DeviceInformationUpdate>(this, &CMidi2KSMidiEndpointManager::OnDeviceRemoved);
        auto deviceUpdatedHandler = TypedEventHandler<DeviceWatcher, DeviceInformationUpdate>(this, &CMidi2KSMidiEndpointManager::OnDeviceUpdated);
        auto deviceStoppedHandler = TypedEventHandler<DeviceWatcher, winrt::Windows::Foundation::IInspectable>(this, &CMidi2KSMidiEndpointManager::OnDeviceStopped);
        auto deviceEnumerationCompletedHandler = TypedEventHandler<DeviceWatcher, winrt::Windows::Foundation::IInspectable>(this, &CMidi2KSMidiEndpointManager::OnEnumerationCompleted);

        m_DeviceAdded = m_Watcher.Added(winrt::auto_revoke, deviceAddedHandler);
        m_DeviceRemoved = m_Watcher.Removed(winrt::auto_revoke, deviceRemovedHandler);
        m_DeviceUpdated = m_Watcher.Updated(winrt::auto_revoke, deviceUpdatedHandler);
        m_DeviceStopped = m_Watcher.Stopped(winrt::auto_revoke, deviceStoppedHandler);
        m_DeviceEnumerationCompleted = m_Watcher.EnumerationCompleted(winrt::auto_revoke, deviceEnumerationCompletedHandler);
    }

    m_Watcher.Start();

    // Wait for everything to be created so that they're available immediately after service start.
    m_EnumerationCompleted.wait(INITIAL_ENUMERATION_TIMEOUT_MS);

    return S_OK;
}

_Use_decl_annotations_
std::wstring
CMidi2KSMidiEndpointManager::ResolveUniqueHardwareParentDeviceName(
    std::wstring const& hardwareParentName,
    std::wstring const& hardwareParentInstanceId,
    uint32_t& indexOfDevicesWithThisSameName
) noexcept
{
    indexOfDevicesWithThisSameName = 0;

    if (hardwareParentInstanceId.empty()) return hardwareParentName;

    try
    {
        auto key = internal::NormalizeDeviceInstanceIdWStringCopy(hardwareParentInstanceId);

        auto lock = m_hardwareParentDeviceNamesLock.lock();

        // a device with more than one filter arrives here repeatedly, and is not its own duplicate
        auto existing = m_hardwareParentDeviceNames.find(key);
        if (existing != m_hardwareParentDeviceNames.end())
        {
            indexOfDevicesWithThisSameName = existing->second.IndexOfDevicesWithThisSameName;
            return existing->second.ResolvedName;
        }

        KsHardwareParentDeviceName entry{ };
        entry.BaseName = hardwareParentName;
        entry.ResolvedName = hardwareParentName;

        bool sameNameExists{ false };
        uint32_t currentMaxIndex{ 0 };

        for (auto const& other : m_hardwareParentDeviceNames)
        {
            if (other.second.BaseName == entry.BaseName)
            {
                currentMaxIndex = max(currentMaxIndex, other.second.IndexOfDevicesWithThisSameName);
                sameNameExists = true;
            }
        }

        if (sameNameExists)
        {
            entry.IndexOfDevicesWithThisSameName = currentMaxIndex + 1;
            entry.ResolvedName = std::format(L"{0} ({1})", entry.BaseName, entry.IndexOfDevicesWithThisSameName + 1);

            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Another device of this model is present, so this one is numbered.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(entry.ResolvedName.c_str(), "resolved name"),
                TraceLoggingWideString(key.c_str(), "hardware parent instance id")
            );
        }

        m_hardwareParentDeviceNames.emplace(key, entry);

        indexOfDevicesWithThisSameName = entry.IndexOfDevicesWithThisSameName;

        return entry.ResolvedName;
    }
    CATCH_LOG();

    return hardwareParentName;
}

_Use_decl_annotations_
HRESULT 
CMidi2KSMidiEndpointManager::OnDeviceAdded(
    DeviceWatcher , 
    DeviceInformation device
)
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"OnDeviceAdded. Processing new device.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(device.Id().c_str(), "device id")
    );

//    DEVPROP_BOOLEAN devPropTrue = DEVPROP_TRUE;
//    DEVPROP_BOOLEAN devPropFalse = DEVPROP_FALSE;

    std::wstring deviceName;
    std::wstring filterName{ device.Name() };
    std::wstring deviceId;
    std::wstring deviceInstanceId;
    std::wstring hash;
    ULONG cPins{ 0 };

    std::wstring transportCode(TRANSPORT_CODE);

    auto additionalProperties = winrt::single_threaded_vector<winrt::hstring>();

    auto properties = device.Properties();

    // retrieve the device instance id from the DeviceInformation property store
    auto prop = properties.Lookup(L"System.Devices.DeviceInstanceId");
    RETURN_HR_IF_NULL(E_INVALIDARG, prop);
    deviceInstanceId = winrt::unbox_value<winrt::hstring>(prop).c_str();
    deviceId = device.Id().c_str();

    // DeviceInterfaces often lack names, so the above device.Name() is likely the name
    // of the machine. Grab the parent device friendly name and use that instead.
    //
    // TODO: use a provided name from a json first, if it is available for this device+filter+pin.
    // second, can we retrieve the localized part name for the interface using KS? That would likely require
    // calling a property to get the name GUID from the filter, and then using that guid to locate the string
    // from the KS friendly name registry path.
    //
    // MIDI 1 port Name hierarchy for friendly name (and generated GTB name) from most preferred to least
    // - User-supplied Name from config
    // - iJack (some devices use this for the port name)
    // - iInterface (+ index if more than one pin)
    // - iProduct from USB (+ index if more than one pin)
    //
    // A single device can have multiple filters. Roland / Yamaha would prefer we aggregate those
    // when creating the bidi interface.
    //
    // The SWD id generated for a MIDI 2.0 UMP endpoint should have the iSerialNumber, if provided, as the
    // primary differentiator in the id. No hashing required unless it is too long.
    //

    auto parentDeviceInfo = DeviceInformation::CreateFromIdAsync(deviceInstanceId,
        additionalProperties,winrt::Windows::Devices::Enumeration::DeviceInformationKind::Device).get();
    deviceName = parentDeviceInfo.Name();

    // WinMM marked the Nth unit of a model with a leading "2- " rather than a trailing " (2)",
    // so the legacy names are composed from their own form of the device name.
    std::wstring legacyDeviceName{ deviceName };

    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        // The node above is the driver's, so it is named for the driver. Walk up to the physical
        // device, where the USB iProduct string lands, and use the name the customer sees.
        std::wstring hardwareParentName{ };
        std::wstring hardwareParentInstanceId{ };

        if (internal::GetHardwareParentDeviceName(deviceInstanceId, hardwareParentName, hardwareParentInstanceId))
        {
            uint32_t indexOfDevicesWithThisSameName{ 0 };

            if (Feature_Servicing_MIDI2DuplicateDeviceNaming::IsEnabled())
            {
                // The service numbers duplicate devices now, so that a second unit of a model is
                // recognized even when it arrives on a different transport.
                deviceName = hardwareParentName;
                legacyDeviceName = hardwareParentName;
            }
            else
            {
                deviceName = ResolveUniqueHardwareParentDeviceName(hardwareParentName, hardwareParentInstanceId, indexOfDevicesWithThisSameName);
                legacyDeviceName = WindowsMidiServicesNamingLib::ApplyLegacyDuplicateDeviceMarker(hardwareParentName, indexOfDevicesWithThisSameName + 1);
            }
        }
    }

    if (Feature_Servicing_MIDI2EndpointCustomizationEnhancements::IsEnabled())
    {
        hash = internal::StableWideStringHashString(deviceId);
    }
    else
    {
        std::hash<std::wstring> hasher;
        hash = std::to_wstring(hasher(deviceId));
    }

    std::vector<std::unique_ptr<MIDI_PIN_INFO>> newMidiPins;

    // instantiate the interface

    // Wrapper opens the handle internally.
    KsHandleWrapper deviceHandleWrapper(deviceId.c_str());
    RETURN_IF_FAILED(deviceHandleWrapper.Open());

    // Using lamba function to prevent handle from dissapearing when being used. 
    RETURN_IF_FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
        return PinPropertySimple(h, 0, KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, &cPins, sizeof(cPins));
    }));

    //UINT portNumberDifferentiatorInput{ 0 };
    //UINT portNumberDifferentiatorOutput{ 0 };

    for (UINT i = 0; i < cPins; i++)
    {
        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Processing pin", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(device.Id().c_str(), "device id"),
            TraceLoggingUInt32(i, "pin id")
        );

        KSPIN_DATAFLOW dataFlow = (KSPIN_DATAFLOW)0;
        MidiTransport transportCapability { MidiTransport_Invalid };
        MidiDataFormats dataFormatCapability { MidiDataFormats_Invalid };
        KSPIN_COMMUNICATION communication = (KSPIN_COMMUNICATION)0;
        GUID nativeDataFormat {0};

        std::unique_ptr<BYTE> groupTerminalBlockData;
        ULONG groupTerminalBlockDataSize {0};

        std::unique_ptr<WCHAR> serialNumberData;
        ULONG serialNumberDataSize{ 0 };

        std::unique_ptr<WCHAR> manufacturerNameData;
        ULONG manufacturerNameDataSize{ 0 };

        //std::unique_ptr<WCHAR> pinNameData;
        //ULONG pinNameDataSize{ 0 };

        UINT16 deviceVID{ 0 };
        UINT16 devicePID{ 0 };

        RETURN_IF_FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
            return PinPropertySimple(h, i, KSPROPSETID_Pin, KSPROPERTY_PIN_COMMUNICATION, &communication, sizeof(KSPIN_COMMUNICATION));
        }));

        // The external connector pin representing the physical connection
        // has KSPIN_COMMUNICATION_NONE. We can only create on software IO pins which
        // have a valid communication. Skip connector pins.
        if (KSPIN_COMMUNICATION_NONE == communication)
        {
            continue;
        }

        std::unique_ptr<KSMULTIPLE_ITEM> dataRanges;
        ULONG dataRangesSize {0};

        // skip this pin if for some reason data ranges aren't valid
        if (FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
                return RetrieveDataRanges(h, i, (PKSMULTIPLE_ITEM*)&dataRanges, &dataRangesSize);
            })))
        {
            continue;
        }

        // Skip this pin if it doesn't support cyclic UMP
        if (FAILED(DataRangeSupportsTransport(dataRanges.get(), MidiTransport_CyclicUMP)))
        {
            continue;
        }

        // ================== Cyclic UMP Interfaces ===============================================
        // attempt to instantiate using cyclic streaming for UMP buffers
        // and set that flag if we can.

        // Duplicate the handle to safely pass it to another component or store it.
        wil::unique_handle handleDupe(deviceHandleWrapper.GetHandle());
        RETURN_IF_NULL_ALLOC(handleDupe);

        KsHandleWrapper pinHandleWrapper(deviceId.c_str(), i, MidiTransport_CyclicUMP, handleDupe.get());

        RETURN_IF_FAILED(pinHandleWrapper.Open());

        // Using lamba function to prevent handle from dissapearing when being used.
        RETURN_IF_FAILED(pinHandleWrapper.Execute([&](HANDLE handle)
        {
            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Pin is MidiTransport_CyclicUMP pin", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(device.Id().c_str(), "device id"),
                TraceLoggingUInt32(i, "pin id"));

            transportCapability = (MidiTransport)((DWORD)transportCapability | (DWORD)MidiTransport_CyclicUMP);
            dataFormatCapability = (MidiDataFormats)((DWORD)dataFormatCapability | (DWORD)MidiDataFormats_UMP);

            LOG_IF_FAILED_WITH_EXPECTED(
                PinPropertySimple(
                    handle,
                    i,
                    KSPROPSETID_MIDI2_ENDPOINT_INFORMATION,
                    KSPROPERTY_MIDI2_NATIVEDATAFORMAT,
                    &nativeDataFormat,
                    sizeof(nativeDataFormat)),
                HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND));

            LOG_IF_FAILED_WITH_EXPECTED(
                PinPropertyAllocate(
                    handle,
                    i,
                    KSPROPSETID_MIDI2_ENDPOINT_INFORMATION,
                    KSPROPERTY_MIDI2_GROUP_TERMINAL_BLOCKS,
                    (PVOID*)&groupTerminalBlockData,
                    &groupTerminalBlockDataSize),
                HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND));

            // Get the serial number
            LOG_IF_FAILED_WITH_EXPECTED(
                PinPropertyAllocate(
                    handle, i, KSPROPSETID_MIDI2_ENDPOINT_INFORMATION, KSPROPERTY_MIDI2_SERIAL_NUMBER, (PVOID*)&serialNumberData, &serialNumberDataSize),
                HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND));

            // Get the manufacturer name
            LOG_IF_FAILED_WITH_EXPECTED(
                PinPropertyAllocate(
                    handle,
                    i,
                    KSPROPSETID_MIDI2_ENDPOINT_INFORMATION,
                    KSPROPERTY_MIDI2_DEVICE_MANUFACTURER,
                    (PVOID*)&manufacturerNameData,
                    &manufacturerNameDataSize),
                HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND));

            // VID iVendor
            LOG_IF_FAILED_WITH_EXPECTED(
                PinPropertySimple(
                    handle, i, KSPROPSETID_MIDI2_ENDPOINT_INFORMATION, KSPROPERTY_MIDI2_DEVICE_VID, &deviceVID, sizeof(deviceVID)),
                HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND));

            // PID iProduct
            LOG_IF_FAILED_WITH_EXPECTED(
                PinPropertySimple(
                    handle, i, KSPROPSETID_MIDI2_ENDPOINT_INFORMATION, KSPROPERTY_MIDI2_DEVICE_PID, &devicePID, sizeof(devicePID)),
                HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND));

            return S_OK;
        }));

        // if this pin supports nothing, then it's not a streaming pin,
        // continue on
        if (0 == transportCapability)
        {
            continue;
        }

        RETURN_IF_FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
            return PinPropertySimple(h, i, KSPROPSETID_Pin, KSPROPERTY_PIN_DATAFLOW, &dataFlow, sizeof(KSPIN_DATAFLOW));
        }));

        std::unique_ptr<MIDI_PIN_INFO> midiPin = std::make_unique<MIDI_PIN_INFO>();
        RETURN_IF_NULL_ALLOC(midiPin);

        // for render (MIDIOut) we need KSPIN_DATAFLOW_IN
        midiPin->Flow = (KSPIN_DATAFLOW_IN == dataFlow) ? MidiFlowOut : MidiFlowIn;
        midiPin->PinId = i;
        midiPin->TransportCapability = transportCapability;
        midiPin->DataFormatCapability = dataFormatCapability;
        midiPin->Name = deviceName;
        midiPin->Id = deviceId;
        midiPin->ParentInstanceId = deviceInstanceId;

        midiPin->VID = deviceVID;
        midiPin->PID = devicePID;

        // Group Terminal Blocks from the MIDI 2 driver. For MIDI 1 devices on the UMP driver, these are created to represent the ports
        // we need them up-front because we base names on them later
        midiPin->Blocks = internal::ReadGroupTerminalBlocksFromPropertyData(
            groupTerminalBlockData.get(),
            groupTerminalBlockDataSize);


        // Native Data format (UMP or bytestream) from the driver
        midiPin->NativeDataFormat = nativeDataFormat;


        // Serial number from the driver. Empty serials are a 1 character nul, so check for size > sizeof(WCHAR)
        if (serialNumberDataSize > sizeof(WCHAR))
        {
            midiPin->SerialNumber = std::wstring(serialNumberData.get(), (size_t)(serialNumberDataSize / sizeof(WCHAR)));
        }

        // Manufacturer from the driver. Empty manufacturer is a 1 character nul, so check for size > sizeof(WCHAR)
        if (manufacturerNameDataSize > sizeof(WCHAR))
        {
            midiPin->ManufacturerName = std::wstring(manufacturerNameData.get(), (size_t)(manufacturerNameDataSize / sizeof(WCHAR)));
        }

        midiPin->InstanceId = MIDI_KS_INSTANCE_ID_PREFIX;
        midiPin->InstanceId += (midiPin->Flow == MidiFlowOut) ? L"OUT_" : L"IN_";

        midiPin->InstanceId += hash;

        midiPin->InstanceId += L"_PIN.";
        midiPin->InstanceId += std::to_wstring(midiPin->PinId);

        newMidiPins.push_back(std::move(midiPin));
    }

    // UMP devices only. Some redundant checking here, but just in case
    if (newMidiPins.size() == 2 && 
        (newMidiPins[0]->Flow != newMidiPins[1]->Flow) &&
        (newMidiPins[0]->TransportCapability == newMidiPins[1]->TransportCapability) &&
        (newMidiPins[0]->DataFormatCapability & MidiDataFormats::MidiDataFormats_UMP) == MidiDataFormats::MidiDataFormats_UMP )
    {
        auto midiInPinIndex = newMidiPins[0]->Flow == MidiFlowIn?0:1;
        auto midiOutPinIndex = newMidiPins[0]->Flow == MidiFlowOut?0:1;

        // create a new bidi entry
        std::unique_ptr<MIDI_PIN_INFO> midiPin = std::make_unique<MIDI_PIN_INFO>();

        RETURN_IF_NULL_ALLOC(midiPin);

        midiPin->PinId = newMidiPins[midiOutPinIndex]->PinId;
        midiPin->PinIdIn = newMidiPins[midiInPinIndex]->PinId;
        midiPin->TransportCapability = newMidiPins[midiInPinIndex]->TransportCapability;
        midiPin->DataFormatCapability = newMidiPins[midiInPinIndex]->DataFormatCapability;
        midiPin->Name = deviceName;
        midiPin->Id = deviceId;
        midiPin->ParentInstanceId = deviceInstanceId;

        midiPin->PID = newMidiPins[midiInPinIndex]->PID;
        midiPin->VID = newMidiPins[midiInPinIndex]->VID;
        midiPin->SerialNumber = newMidiPins[midiInPinIndex]->SerialNumber;
        midiPin->ManufacturerName = newMidiPins[midiInPinIndex]->ManufacturerName;

        // in and out pins should have the same GTB's, we just pick one for this bidirectional midiPin.
        midiPin->Blocks = newMidiPins[midiInPinIndex]->Blocks;

        midiPin->NativeDataFormat = newMidiPins[midiInPinIndex]->NativeDataFormat;
        midiPin->Flow = MidiFlowBidirectional;

        midiPin->InstanceId = MIDI_KS_INSTANCE_ID_PREFIX;
        midiPin->InstanceId += hash;

        midiPin->InstanceId += L"_OUTPIN.";
        midiPin->InstanceId += std::to_wstring(midiPin->PinId);
        midiPin->InstanceId += L"_INPIN.";
        midiPin->InstanceId += std::to_wstring(midiPin->PinIdIn);

        // replace the existing entries with this one bidi entry
        newMidiPins.clear();

        // add our new bidirectional MIDI pin
        newMidiPins.push_back(std::move(midiPin));

        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"New pin added", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(device.Id().c_str(), "device id")
        );
    }
    else
    {
        // this should only be hit if there are 0 new MIDI Pins
        // if there's only one pin at the point of this check, something is wrong.
        return S_OK;
    }
        
    // in the added callback we're going to go ahead and create the SWD's:
    // at this point, assuming BIDI_REPLACES_INOUT_SWDS, we should have only 1 bidirectional MIDI pin
    for (auto const& MidiPin : newMidiPins)
    {
        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"creating endpoint from pin", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(MidiPin->Name.c_str(), "pin name"),
            TraceLoggingUInt32(MidiPin->PinId, "pin id")
        );

        GUID KsTransportLayerGUID = TRANSPORT_LAYER_GUID;

        std::vector<DEVPROPERTY> interfaceDevProperties;


        MIDIENDPOINTCOMMONPROPERTIES commonProperties {};
        commonProperties.TransportId = KsTransportLayerGUID;
        commonProperties.EndpointDeviceType = MidiEndpointDeviceType_Normal;
        commonProperties.FriendlyName = MidiPin->Name.c_str();
        commonProperties.TransportCode = transportCode.c_str();
        commonProperties.EndpointName = MidiPin->Name.c_str();
        commonProperties.EndpointDescription = nullptr;
        commonProperties.CustomEndpointName = nullptr;
        commonProperties.CustomEndpointDescription = nullptr;
        commonProperties.UniqueIdentifier = MidiPin->SerialNumber.c_str();
        commonProperties.ManufacturerName = MidiPin->ManufacturerName.c_str();
        commonProperties.SupportedDataFormats = MidiPin->DataFormatCapability;

        UINT32 capabilities {0};
        capabilities |= MidiEndpointCapabilities_SupportsMultiClient;
        capabilities |= MidiEndpointCapabilities_GenerateIncomingTimestamps;


        interfaceDevProperties.push_back({ {DEVPKEY_KsMidiPort_KsFilterInterfaceId, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_STRING, static_cast<ULONG>((MidiPin->Id.length() + 1) * sizeof(WCHAR)), (PVOID)MidiPin->Id.c_str() });

        // duplicate data, but needed for other non-KS transports as well. Specifically used for WinMM DRV_QUERYDEVICEINTERFACE
        // also needs to be lowercase (the WinMM call always returned a lowercase id)
        std::wstring driverDeviceInterface = internal::ToLowerTrimmedWStringCopy(MidiPin->Id);
        interfaceDevProperties.push_back({ {PKEY_MIDI_DriverDeviceInterface, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_STRING, static_cast<ULONG>((driverDeviceInterface.length() + 1) * sizeof(WCHAR)), (PVOID)driverDeviceInterface.c_str() });

        interfaceDevProperties.push_back({ {DEVPKEY_KsTransport, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_UINT32, static_cast<ULONG>(sizeof(UINT32)), (PVOID)&MidiPin->TransportCapability });

        // VID and PID

        interfaceDevProperties.push_back({ { PKEY_MIDI_UsbVID, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_UINT16, static_cast<ULONG>(sizeof(UINT16)), (PVOID)&(MidiPin->VID) });

        interfaceDevProperties.push_back({ { PKEY_MIDI_UsbPID, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_UINT16, static_cast<ULONG>(sizeof(UINT16)), (PVOID)&(MidiPin->PID) });

        if (MidiPin->NativeDataFormat != GUID_NULL)
        {
            if (MidiPin->NativeDataFormat == KSDATAFORMAT_SUBTYPE_UNIVERSALMIDIPACKET)
            {
                TraceLoggingWrite(
                    MidiKSTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Pin native data format is UMP", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(MidiPin->Name.c_str(), "pin name")
                );

                // default native UMP devices to support MIDI 1.0 and MIDI 2.0 until they negotiation otherwise
                // These properties were originally meant only for the results of protocol negotiation, but they were confusing when not set

                commonProperties.NativeDataFormat = MidiDataFormats_UMP;
                capabilities |= MidiEndpointCapabilities_SupportsMidi1Protocol;
                capabilities |= MidiEndpointCapabilities_SupportsMidi2Protocol;
            }
            else if (MidiPin->NativeDataFormat == KSDATAFORMAT_SUBTYPE_MIDI)
            {
                TraceLoggingWrite(
                    MidiKSTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Pin native data format is bytestream", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(MidiPin->Name.c_str(), "pin name")
                );

                // default bytestream devices to MIDI 1.0 protocol only
                // These properties were originally meant only for the results of protocol negotiation, but they were confusing when not set

                commonProperties.NativeDataFormat = MidiDataFormats_ByteStream;
                capabilities |= MidiEndpointCapabilities_SupportsMidi1Protocol;
            }
            else
            {
                RETURN_IF_FAILED(E_UNEXPECTED);
            }
        }

        commonProperties.Capabilities = (MidiEndpointCapabilities) capabilities;

        // Bidirectional uses a different property for the in and out pins, since we currently require two separate ones.
        if (MidiPin->Flow == MidiFlowBidirectional)
        {
            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Pin is MidiFlowBidirectional", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(MidiPin->Name.c_str(), "pin name")
            );

            interfaceDevProperties.push_back({ { DEVPKEY_KsMidiPort_OutPinId, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_UINT32, static_cast<ULONG>(sizeof(UINT32)), &(MidiPin->PinId) });

            interfaceDevProperties.push_back({ { DEVPKEY_KsMidiPort_InPinId, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_UINT32, static_cast<ULONG>(sizeof(UINT32)), &(MidiPin->PinIdIn) });
        }
        else if (MidiPin->Flow == MidiFlowIn || MidiPin->Flow == MidiFlowOut)
        {
            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Pin is unidirectional", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(MidiPin->Name.c_str(), "pin name")
            );

            // In and out have only a single pin id to create.
            interfaceDevProperties.push_back({ { DEVPKEY_KsMidiPort_KsPinId, DEVPROP_STORE_SYSTEM, nullptr },
                DEVPROP_TYPE_UINT32, static_cast<ULONG>(sizeof(UINT32)), &(MidiPin->PinId) });
        }


        // Fold in custom properties, including MIDI 1 port names and naming approach
        // ===============================================================================

        WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria matchCriteria{};
        matchCriteria.DeviceInstanceId = MidiPin->InstanceId;
        matchCriteria.UsbVendorId = MidiPin->VID;
        matchCriteria.UsbProductId = MidiPin->PID;
        matchCriteria.UsbSerialNumber = MidiPin->SerialNumber;
        matchCriteria.TransportSuppliedEndpointName = MidiPin->Name;

        auto customProperties = TransportState::Current().GetConfigurationManager()->CustomPropertiesCache()->GetProperties(matchCriteria);
        std::wstring customName{ };
        std::wstring customDescription{ };

        if (customProperties != nullptr)
        {
            if (!customProperties->Name.empty())
            {
                customName = customProperties->Name;
                commonProperties.CustomEndpointName = customName.c_str();
            }

            if (!customProperties->Description.empty())
            {
                customDescription = customProperties->Description;
                commonProperties.CustomEndpointDescription = customDescription.c_str();
            }
        }
        else
        {
            // we do this so defaults get created and added to the interfaceDevProperties vector
            customProperties = std::make_shared<WindowsMidiServicesPluginConfigurationLib::MidiEndpointCustomProperties>();
        }

        // this includes image, the Midi 1 naming approach, etc.
        customProperties->WriteNonCommonProperties(interfaceDevProperties);


        // Write Name table property
        // ===============================================================================

        // we have group terminal blocks data, so we need to create names starting from that
        


        // these variables need to be out here, to make sure the data is still available when the properties are created
        WindowsMidiServicesNamingLib::MidiEndpointNameTable nameTable{};

        if (!MidiPin->CreateUMPOnly)
        {
            if (MidiPin->NativeDataFormat == KSDATAFORMAT_SUBTYPE_UNIVERSALMIDIPACKET)
            {
                // MIDI 2 device using the UMP driver
                if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                {
                    LOG_IF_FAILED(nameTable.PopulateAllEntriesForNativeUmpDevice(legacyDeviceName.c_str(), MidiPin->Blocks));
                    LOG_IF_FAILED(nameTable.RebuildNewStyleNames(deviceName, false));
                }
                else
                {
                    LOG_IF_FAILED(nameTable.PopulateAllEntriesForNativeUmpDevice(parentDeviceInfo.Name().c_str(), MidiPin->Blocks));
                }
            }
            else if (MidiPin->NativeDataFormat == KSDATAFORMAT_SUBTYPE_MIDI)
            {
                // MIDI 1 device using the UMP driver
                if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                {
                    LOG_IF_FAILED(nameTable.PopulateAllEntriesForMidi1DeviceUsingUmpDriver(legacyDeviceName.c_str(), MidiPin->Blocks));
                    LOG_IF_FAILED(nameTable.RebuildNewStyleNames(deviceName, false));
                }
                else
                {
                    LOG_IF_FAILED(nameTable.PopulateAllEntriesForMidi1DeviceUsingUmpDriver(parentDeviceInfo.Name().c_str(), MidiPin->Blocks));
                }

                // first, update the names as needed. We do this only for MIDI 1.0 devices attached to the new driver
                for (auto& gtb : MidiPin->Blocks)
                {
                    if (gtb.Direction == MIDI_GROUP_TERMINAL_BLOCK_INPUT)               // gtb input is a midi output (destination)
                    {
                        auto nameTableEntry = nameTable.GetDestinationEntry(gtb.FirstGroupIndex);
                        if (nameTableEntry != nullptr && nameTableEntry->NewStyleName[0] != static_cast<wchar_t>(0))
                        {
                            gtb.Name = internal::TrimmedWStringCopy(nameTableEntry->NewStyleName);
                        }
                    }
                    else if (gtb.Direction == MIDI_GROUP_TERMINAL_BLOCK_OUTPUT)              // gtb output is a midi input (source)
                    {
                        auto nameTableEntry = nameTable.GetSourceEntry(gtb.FirstGroupIndex);
                        if (nameTableEntry != nullptr && nameTableEntry->NewStyleName[0] != static_cast<wchar_t>(0))
                        {
                            gtb.Name = internal::TrimmedWStringCopy(nameTableEntry->NewStyleName);
                        }
                    }

                    // name fallback
                    if (gtb.Name.empty())
                    {
                        gtb.Name = MidiPin->Name;

                        if (gtb.FirstGroupIndex > 0)
                        {
                            if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                            {
                                // std::wstring{ index } picks the initializer_list constructor and
                                // yields a control character rather than a digit.
                                gtb.Name += L" " + std::to_wstring(gtb.FirstGroupIndex + 1);
                            }
                            else
                            {
                                gtb.Name += L" " + std::wstring{ gtb.FirstGroupIndex };
                            }
                        }
                    }
                }


            }

            // this update is done for all names, not just for MIDI 1.0 devices
            for (auto const& gtb : MidiPin->Blocks)
            {
                // process each group. For MIDI 1 devices, count will always be 1. For MIDI 2, it could be anything from 1-16
                for (uint8_t groupIndex = gtb.FirstGroupIndex; groupIndex < gtb.FirstGroupIndex + gtb.GroupCount; groupIndex++)
                {
                    if (gtb.Direction == MIDI_GROUP_TERMINAL_BLOCK_BIDIRECTIONAL ||
                        gtb.Direction == MIDI_GROUP_TERMINAL_BLOCK_OUTPUT)              // gtb output is a midi input (source)
                    {
                        if (customProperties != nullptr)
                        {
                            // get the custom name for this group index and direction (MIDI Source)
                            if (auto customConfiguredName = customProperties->Midi1Sources.find(groupIndex); 
                                customConfiguredName != customProperties->Midi1Sources.end())
                            {
                                nameTable.UpdateSourceEntryCustomName(groupIndex, customConfiguredName->second.Name);
                            }
                        }
                    }

                    if (gtb.Direction == MIDI_GROUP_TERMINAL_BLOCK_BIDIRECTIONAL ||
                        gtb.Direction == MIDI_GROUP_TERMINAL_BLOCK_INPUT)               // gtb input is a midi output (destination)
                    {
                        if (customProperties != nullptr)
                        {
                            // get the custom name for this group index and direction (MIDI Source)
                            if (auto customConfiguredName = customProperties->Midi1Destinations.find(groupIndex);
                                customConfiguredName != customProperties->Midi1Destinations.end())
                            {
                                nameTable.UpdateDestinationEntryCustomName(groupIndex, customConfiguredName->second.Name);
                            }
                        }
                    }
                }
            }

            LOG_IF_FAILED(nameTable.WriteProperties(interfaceDevProperties));
        }


        // ==============================================
        // Write Group Terminal Block Data, which may have been updated during name selection and property customizing

        if (MidiPin->Blocks.size() > 0)
        {
            internal::WriteGroupTerminalBlocksToPropertyDataPointer(MidiPin->Blocks, MidiPin->GroupTerminalBlockPropertyData);

            interfaceDevProperties.push_back({ { PKEY_MIDI_GroupTerminalBlocks, DEVPROP_STORE_SYSTEM, nullptr },
                    DEVPROP_TYPE_BINARY, static_cast<ULONG>(MidiPin->GroupTerminalBlockPropertyData.size()), (PVOID)MidiPin->GroupTerminalBlockPropertyData.data() });
        }
        else
        {
            // no gtbs, so null out the property

            interfaceDevProperties.push_back({ { PKEY_MIDI_GroupTerminalBlocks, DEVPROP_STORE_SYSTEM, nullptr },
                    DEVPROP_TYPE_EMPTY, 0, nullptr });
        }


        // ==============================================

        SW_DEVICE_CREATE_INFO createInfo{ 0 };

        createInfo.cbSize = sizeof(createInfo);
        createInfo.pszInstanceId = MidiPin->InstanceId.c_str();
        createInfo.CapabilityFlags = SWDeviceCapabilitiesNone;
        createInfo.pszDeviceDescription = MidiPin->Name.c_str();

        wil::unique_cotaskmem_string newDeviceInterfaceId;


        // log telemetry in the event activating the SWD for this pin has failed,
        // but push forward with creation for other pins.
        LOG_IF_FAILED(MidiPin->SwdCreation = m_midiDeviceManager->ActivateEndpoint(
                                                            MidiPin->ParentInstanceId.c_str(),
                                                            MidiPin->CreateUMPOnly,
                                                            MidiPin->Flow,
                                                            &commonProperties,
                                                            (ULONG)interfaceDevProperties.size(),
                                                            (ULONG)0,
                                                            interfaceDevProperties.data(),
                                                            nullptr,
                                                            &createInfo,
                                                            &newDeviceInterfaceId));

        // If SWD creation is aborted, newDeviceInterfaceId will be NULL,
        // don't crash and continue to push forward with the available pins.
        if (SUCCEEDED(MidiPin->SwdCreation))
        {
            // keep the created endpoint device interface id because this is used in some lookups later
            // specifically around matching for customization
            MidiPin->EndpointDeviceId = static_cast<LPWSTR>(newDeviceInterfaceId.get());
        }

        // Now we deal with metadata provided in-protocol and also by the user

        if (SUCCEEDED(MidiPin->SwdCreation))
        {
            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"SWD Creation succeeded", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(MidiPin->Name.c_str(), "name")
            );


            // we only perform protocol negotiation if it's a bidirectional UMP (native) endpoint. We
            // don't want to perform this on translated byte stream endpoints
            if (MidiPin->Flow == MidiFlowBidirectional && MidiPin->NativeDataFormat == KSDATAFORMAT_SUBTYPE_UNIVERSALMIDIPACKET)
            {
                if (m_midiProtocolManager != nullptr && m_midiProtocolManager->IsEnabled())
                {
                    TraceLoggingWrite(
                        MidiKSTransportTelemetryProvider::Provider(),
                        MIDI_TRACE_EVENT_INFO,
                        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                        TraceLoggingPointer(this, "this"),
                        TraceLoggingWideString(L"Starting up protocol negotiator for endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                        TraceLoggingWideString(newDeviceInterfaceId.get(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD),
                        TraceLoggingWideString(MidiPin->Id.c_str(), "Pin id")
                    );

                    // Required MIDI 2.0 Protocol step
                    // Invoke the protocol negotiator to now capture updated endpoint info.

                    ENDPOINTPROTOCOLNEGOTIATIONPARAMS negotiationParams{ };

                    negotiationParams.PreferredMidiProtocol = MIDI_PROP_CONFIGURED_PROTOCOL_MIDI2;
                    negotiationParams.PreferToSendJitterReductionTimestampsToEndpoint = false;
                    negotiationParams.PreferToReceiveJitterReductionTimestampsFromEndpoint = false;

                    LOG_IF_FAILED(m_midiProtocolManager->DiscoverAndNegotiate(
                        __uuidof(Midi2KSTransport),
                        newDeviceInterfaceId.get(),
                        negotiationParams
                    ));
                }
            }
        }
        else
        {
            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingHResult(MidiPin->SwdCreation, MIDI_TRACE_EVENT_HRESULT_FIELD),
                TraceLoggingWideString(L"Failed to activate endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD)
            );
        }

    }

    // move the newMidiPins to the m_AvailableMidiPins list, which contains a list of
    // all KS pins (and their swd's), which exist on the system.
    while (newMidiPins.size() > 0)
    {
        m_AvailableMidiPins.push_back(std::move(newMidiPins.back()));
        newMidiPins.pop_back();
    }

    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"KS Device processing complete", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(device.Id().c_str(), "device id")
    );

    return S_OK;
}



// BEGIN removal of Feature_Servicing_MIDI2SystemPowerEvents
_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::OnDeviceRemoved(DeviceWatcher, DeviceInformationUpdate device)
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Device removed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(device.Id().c_str(), "device id")
    );

    // the interface is no longer active, search through our m_AvailableMidiPins to identify
    // every entry with this filter interface id, and remove the SWD and remove the pin(s) from
    // the m_AvailableMidiPins list.
    do
    {
        auto item = std::find_if(m_AvailableMidiPins.begin(), m_AvailableMidiPins.end(), [&](const std::unique_ptr<MIDI_PIN_INFO>& Pin)
        {
            if (device.Id() == Pin->Id)
            {
                TraceLoggingWrite(
                    MidiKSTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Removing endpoint / pin entry", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(device.Id().c_str(), "device id")
                );

                return true;
            }

            return false;
        });

        if (item == m_AvailableMidiPins.end())
        {
            break;
        }

        // notify the device manager using the InstanceId for this midi device
        LOG_IF_FAILED(m_midiDeviceManager->RemoveEndpoint(item->get()->InstanceId.c_str()));

        // remove the MIDI_PIN_INFO from the list
        m_AvailableMidiPins.erase(item);
    }
    while (TRUE);

    return S_OK;
}
// END removal of Feature_Servicing_MIDI2SystemPowerEvents


_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::RemoveDeviceInterface(std::wstring const& filterDeviceId)
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Device removed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDeviceId.c_str(), "device id")
    );

    // the interface is no longer active, search through our m_AvailableMidiPins to identify
    // every entry with this filter interface id, and remove the SWD and remove the pin(s) from
    // the m_AvailableMidiPins list.
    do
    {
        auto item = std::find_if(m_AvailableMidiPins.begin(), m_AvailableMidiPins.end(), [&](const std::unique_ptr<MIDI_PIN_INFO>& Pin)
        {
            if (filterDeviceId == Pin->Id)
            {
                TraceLoggingWrite(
                    MidiKSTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Removing endpoint / pin entry", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(filterDeviceId.c_str(), "device id")
                );

                return true;
            }

            return false;
        });

        if (item == m_AvailableMidiPins.end())
        {
            break;
        }

        // notify the device manager using the InstanceId for this midi device
        LOG_IF_FAILED(m_midiDeviceManager->RemoveEndpoint(item->get()->InstanceId.c_str()));

        // remove the MIDI_PIN_INFO from the list
        m_AvailableMidiPins.erase(item);
    }
    while (TRUE);

    return S_OK;
}

_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::OnDeviceUpdated(DeviceWatcher, DeviceInformationUpdate update)
{
    if (Feature_Servicing_MIDI2KSReaddReenabledInterface::IsEnabled())
    {
        // The tracked arrival and removal handling this relies on only exists with the sleep
        // and resume handling enabled.
        if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
        {
            LOG_IF_FAILED(QueueReenabledInterface(update));
        }
        else
        {
            // nothing to do without the tracked arrival and removal handling
        }

        return S_OK;
    }
    else
    {
        //see this function for info on the IDeviceInformationUpdate object: https://learn.microsoft.com/en-us/windows/uwp/devices-sensors/enumerate-devices#enumerate-and-watch-devices

        for (auto const& prop : update.Properties())
        {
            OutputDebugString((std::wstring(L"KS: ") + std::wstring(prop.Key().c_str())).c_str() );
        }

        return S_OK;
    }
}

_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::QueueReenabledInterface(DeviceInformationUpdate const& update)
{
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, update);

        if (m_shuttingDown.load())
        {
            return S_OK;
        }

        // Only an Updated event that says the interface is enabled means it may have been
        // removed and added again. Other property changes are not acted on.
        auto const enabled = update.Properties().TryLookup(L"System.Devices.InterfaceEnabled");
        if (!enabled || !winrt::unbox_value_or<bool>(enabled, false))
        {
            return S_OK;
        }

        std::wstring filterDeviceId{ update.Id().c_str() };

        {
            auto queueLock = m_interfaceChangeQueueLock.lock();

            // the watcher sends two Updated events for one restart. Act on the first only.
            constexpr ULONGLONG ReaddQuietPeriodMilliseconds{ 1000 };
            auto const now = GetTickCount64();
            auto const previous = m_reenabledInterfaceQueueTicks.find(filterDeviceId);

            if (previous != m_reenabledInterfaceQueueTicks.end() && now - previous->second < ReaddQuietPeriodMilliseconds)
            {
                return S_OK;
            }

            m_reenabledInterfaceQueueTicks.insert_or_assign(filterDeviceId, now);
        }

        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Interface reported as enabled again. Queued for the worker.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(filterDeviceId.c_str(), "device id")
        );

        QueueInterfaceChange({ KsInterfaceChangeType::Reenabled, nullptr, std::move(filterDeviceId) });

        return S_OK;
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::ProcessReenabledInterface(std::wstring const& filterDeviceId)
{
    try
    {
        // This is the worker thread, so waiting here holds up nothing else, and nothing else
        // changes the endpoints meanwhile. A failed lookup means the interface is gone.
        DeviceInformation device{ nullptr };

        try
        {
            device = DeviceInformation::CreateFromIdAsync(
                filterDeviceId,
                winrt::single_threaded_vector<winrt::hstring>(),
                DeviceInformationKind::DeviceInterface).get();
        }
        CATCH_LOG();

        auto lock = m_interfaceProcessingLock.lock();

        bool const tracked = std::any_of(m_AvailableMidiPins.begin(), m_AvailableMidiPins.end(),
            [&](std::unique_ptr<MIDI_PIN_INFO> const& pin) { return filterDeviceId == pin->Id; });

        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Interface was enabled again. Replacing its endpoints.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(filterDeviceId.c_str(), "device id"),
            TraceLoggingBool(tracked, "tracked"),
            TraceLoggingBool(static_cast<bool>(device), "found")
        );

        // the old endpoints may reach nothing after the restart, so they go even when the lookup failed
        if (tracked)
        {
            m_knownInterfaceIds.erase(filterDeviceId);
            LOG_IF_FAILED(RemoveDeviceInterface(filterDeviceId));
        }

        // added whether or not it was tracked, in case a reconcile removed it during the restart.
        // An interface already known and without endpoints is skipped, as for an arrival.
        if (device)
        {
            RETURN_IF_FAILED(ProcessTrackedDeviceAdded(device));
        }

        return S_OK;
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::OnDeviceStopped(DeviceWatcher, winrt::Windows::Foundation::IInspectable)
{
    m_EnumerationCompleted.SetEvent();
    return S_OK;
}

_Use_decl_annotations_
HRESULT CMidi2KSMidiEndpointManager::OnEnumerationCompleted(DeviceWatcher, winrt::Windows::Foundation::IInspectable)
{
    m_EnumerationCompleted.SetEvent();
    return S_OK;
}



namespace
{
    // the same selector Initialize gives the watcher
    winrt::hstring KsFilterInterfaceSelector()
    {
        return winrt::hstring(
            L"System.Devices.InterfaceClassGuid:=\"{6994AD04-93EF-11D0-A3CC-00A0C9223196}\" AND " \
            L"System.Devices.InterfaceEnabled:=System.StructuredQueryType.Boolean#True");
    }
}

HRESULT
CMidi2KSMidiEndpointManager::RegisterWatcherHandlers()
{
    try
    {
        auto deviceAddedHandler = TypedEventHandler<DeviceWatcher, DeviceInformation>(this, &CMidi2KSMidiEndpointManager::OnTrackedDeviceAdded);
        auto deviceRemovedHandler = TypedEventHandler<DeviceWatcher, DeviceInformationUpdate>(this, &CMidi2KSMidiEndpointManager::OnTrackedDeviceRemoved);
        auto deviceUpdatedHandler = TypedEventHandler<DeviceWatcher, DeviceInformationUpdate>(this, &CMidi2KSMidiEndpointManager::OnDeviceUpdated);
        auto deviceStoppedHandler = TypedEventHandler<DeviceWatcher, winrt::Windows::Foundation::IInspectable>(this, &CMidi2KSMidiEndpointManager::OnDeviceStopped);
        auto deviceEnumerationCompletedHandler = TypedEventHandler<DeviceWatcher, winrt::Windows::Foundation::IInspectable>(this, &CMidi2KSMidiEndpointManager::OnTrackedEnumerationCompleted);

        m_DeviceAdded = m_Watcher.Added(winrt::auto_revoke, deviceAddedHandler);
        m_DeviceRemoved = m_Watcher.Removed(winrt::auto_revoke, deviceRemovedHandler);
        m_DeviceUpdated = m_Watcher.Updated(winrt::auto_revoke, deviceUpdatedHandler);
        m_DeviceStopped = m_Watcher.Stopped(winrt::auto_revoke, deviceStoppedHandler);
        m_DeviceEnumerationCompleted = m_Watcher.EnumerationCompleted(winrt::auto_revoke, deviceEnumerationCompletedHandler);
    }
    CATCH_RETURN();

    return S_OK;
}

HRESULT
CMidi2KSMidiEndpointManager::RestartStoppedWatcher()
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_WARNING,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Device watcher is not running. Recreating it.", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    m_DeviceAdded.revoke();
    m_DeviceRemoved.revoke();
    m_DeviceUpdated.revoke();
    m_DeviceStopped.revoke();
    m_DeviceEnumerationCompleted.revoke();

    try
    {
        m_Watcher = DeviceInformation::CreateWatcher(KsFilterInterfaceSelector());
    }
    CATCH_RETURN();

    RETURN_HR_IF(E_FAIL, !m_Watcher);
    RETURN_IF_FAILED(RegisterWatcherHandlers());

    // the new watcher replays an arrival for every interface, and the ones already
    // known are skipped
    try
    {
        m_Watcher.Start();
    }
    CATCH_RETURN();

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2KSMidiEndpointManager::ProcessTrackedDeviceAdded(DeviceInformation device)
{
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, device);

        std::wstring filterDeviceId{ device.Id().c_str() };

        bool alreadyProcessed = m_knownInterfaceIds.find(filterDeviceId) != m_knownInterfaceIds.end();

        if (!alreadyProcessed)
        {
            alreadyProcessed = std::any_of(m_AvailableMidiPins.begin(), m_AvailableMidiPins.end(),
                [&](std::unique_ptr<MIDI_PIN_INFO> const& pin) { return filterDeviceId == pin->Id; });
        }

        if (alreadyProcessed)
        {
            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Interface already processed. Nothing to do.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDeviceId.c_str(), "device id")
            );

            m_knownInterfaceIds.insert(filterDeviceId);
            return S_OK;
        }

        // a failure is not recorded, so the next reconcile tries this interface again
        RETURN_IF_FAILED(OnDeviceAdded(nullptr, device));

        m_knownInterfaceIds.insert(filterDeviceId);

        return S_OK;
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
HRESULT
CMidi2KSMidiEndpointManager::OnTrackedDeviceAdded(DeviceWatcher, DeviceInformation device)
{
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, device);

        QueueInterfaceChange({ KsInterfaceChangeType::Added, device, std::wstring{ device.Id().c_str() } });

        return S_OK;
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
HRESULT
CMidi2KSMidiEndpointManager::OnTrackedDeviceRemoved(DeviceWatcher, DeviceInformationUpdate update)
{
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, update);

        QueueInterfaceChange({ KsInterfaceChangeType::Removed, nullptr, std::wstring{ update.Id().c_str() } });

        return S_OK;
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
HRESULT
CMidi2KSMidiEndpointManager::OnTrackedEnumerationCompleted(DeviceWatcher, winrt::Windows::Foundation::IInspectable)
{
    // Initialize waits for this so the endpoints exist when the service starts. The worker
    // signals it once it has built everything the watcher reported before it.
    try
    {
        QueueInterfaceChange({ KsInterfaceChangeType::EnumerationCompleted, nullptr, std::wstring{ } });
    }
    catch (...)
    {
        LOG_CAUGHT_EXCEPTION();
        m_EnumerationCompleted.SetEvent();
    }

    return S_OK;
}

_Use_decl_annotations_
void
CMidi2KSMidiEndpointManager::QueueInterfaceChange(KsInterfaceChange&& change)
{
    if (m_shuttingDown.load()) return;

    {
        auto queueLock = m_interfaceChangeQueueLock.lock();
        m_interfaceChangeQueue.push_back(std::move(change));
    }

    m_reconcileRequested.SetEvent();
}

_Use_decl_annotations_
void
CMidi2KSMidiEndpointManager::DrainInterfaceChanges(std::stop_token const& token) noexcept
{
    while (!m_shuttingDown.load() && !token.stop_requested())
    {
        KsInterfaceChange change{ };

        try
        {
            auto queueLock = m_interfaceChangeQueueLock.lock();

            if (m_interfaceChangeQueue.empty())
            {
                return;
            }

            change = std::move(m_interfaceChangeQueue.front());
            m_interfaceChangeQueue.pop_front();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return;
        }

        try
        {
            switch (change.Type)
            {
            case KsInterfaceChangeType::Added:
            {
                auto lock = m_interfaceProcessingLock.lock();
                LOG_IF_FAILED(ProcessTrackedDeviceAdded(change.Device));
                break;
            }

            case KsInterfaceChangeType::Removed:
            {
                auto lock = m_interfaceProcessingLock.lock();
                m_knownInterfaceIds.erase(change.FilterDeviceId);
                LOG_IF_FAILED(RemoveDeviceInterface(change.FilterDeviceId));
                break;
            }

            case KsInterfaceChangeType::Reenabled:
                if (Feature_Servicing_MIDI2KSReaddReenabledInterface::IsEnabled())
                {
                    LOG_IF_FAILED(ProcessReenabledInterface(change.FilterDeviceId));
                }
                else
                {
                    // nothing queues this type
                }
                break;

            case KsInterfaceChangeType::EnumerationCompleted:
                m_EnumerationCompleted.SetEvent();
                break;

            default:
                break;
            }
        }
        CATCH_LOG();
    }
}

_Use_decl_annotations_
void
CMidi2KSMidiEndpointManager::ReconcileDeviceInterfaces(std::stop_token const& token) noexcept
{
    if (m_shuttingDown.load() || token.stop_requested()) return;

    try
    {
        // a watcher that stopped or aborted while the PC was asleep delivers nothing further.
        // Shutdown joins this thread before it touches the watcher, so replacing it here is safe.
        auto const watcherStatus = m_Watcher ? m_Watcher.Status() : DeviceWatcherStatus::Aborted;

        if (watcherStatus == DeviceWatcherStatus::Stopped || watcherStatus == DeviceWatcherStatus::Aborted)
        {
            LOG_IF_FAILED(RestartStoppedWatcher());
        }

        // This is our own thread, not a watcher callback, so waiting here holds up nothing else.
        // Watcher changes that arrive while the query runs are queued, and this thread applies
        // them after the reconcile, so the newer answer wins.
        auto presentInterfaces = DeviceInformation::FindAllAsync(KsFilterInterfaceSelector()).get();

        if (m_shuttingDown.load() || token.stop_requested()) return;

        KsInterfaceReconcile::InterfaceIdSet presentIds{ };
        std::map<std::wstring, DeviceInformation, KsInterfaceReconcile::InterfaceIdLess> presentDevices{ };

        for (auto const& device : presentInterfaces)
        {
            std::wstring id{ device.Id().c_str() };

            presentIds.insert(id);
            presentDevices.insert_or_assign(id, device);
        }

        KsInterfaceReconcile::InterfaceIdSet trackedIds{ };

        {
            auto lock = m_interfaceProcessingLock.lock();

            trackedIds = m_knownInterfaceIds;

            for (auto const& pin : m_AvailableMidiPins)
            {
                trackedIds.insert(pin->Id);
            }
        }

        auto const plan = KsInterfaceReconcile::BuildPlan(trackedIds, presentIds);

        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Compared present interfaces with tracked interfaces", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(presentIds.size()), "present interface count"),
            TraceLoggingUInt32(static_cast<uint32_t>(trackedIds.size()), "tracked interface count"),
            TraceLoggingUInt32(static_cast<uint32_t>(plan.InterfacesToRemove.size()), "interfaces gone"),
            TraceLoggingUInt32(static_cast<uint32_t>(plan.InterfacesToAdd.size()), "interfaces new")
        );

        for (auto const& id : plan.InterfacesToRemove)
        {
            if (m_shuttingDown.load() || token.stop_requested()) return;

            try
            {
                auto lock = m_interfaceProcessingLock.lock();

                TraceLoggingWrite(
                    MidiKSTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Tracked interface is no longer present. Removing it.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(id.c_str(), "device id")
                );

                m_knownInterfaceIds.erase(id);
                LOG_IF_FAILED(RemoveDeviceInterface(id));
            }
            CATCH_LOG();
        }

        for (auto const& id : plan.InterfacesToAdd)
        {
            if (m_shuttingDown.load() || token.stop_requested()) return;

            auto const device = presentDevices.find(id);
            if (device == presentDevices.end()) continue;

            auto lock = m_interfaceProcessingLock.lock();

            TraceLoggingWrite(
                MidiKSTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Present interface is not tracked. Adding it.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(id.c_str(), "device id")
            );

            LOG_IF_FAILED(ProcessTrackedDeviceAdded(device->second));
        }

        TraceLoggingWrite(
            MidiKSTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Interface reconcile complete", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );
    }
    CATCH_LOG();
}

_Use_decl_annotations_
void
CMidi2KSMidiEndpointManager::ReconcileWorker(std::stop_token token) noexcept
{
    try
    {
        std::stop_callback wakeOnStop(token, [this]() noexcept { m_reconcileRequested.SetEvent(); });

        while (!token.stop_requested())
        {
            m_reconcileRequested.wait(INFINITE);

            if (token.stop_requested()) break;

            // watcher changes first, in the order they arrived. A reconcile runs only when a
            // resume asked for one, not every time a watcher change wakes this thread.
            DrainInterfaceChanges(token);

            if (m_reconcileAfterResume.exchange(false))
            {
                ReconcileDeviceInterfaces(token);
            }
        }
    }
    CATCH_LOG();
}

void
CMidi2KSMidiEndpointManager::StopReconcileWorker() noexcept
{
    m_shuttingDown.store(true);

    if (m_reconcileThread.joinable())
    {
        m_reconcileThread.request_stop();
        m_reconcileThread.join();
    }
}

_Use_decl_annotations_
HRESULT
CMidi2KSMidiEndpointManager::OnSystemPowerEvent(
    MidiSystemPowerEvent powerEvent,
    MidiSystemPowerEventFlags flags,
    UINT64 sequence,
    UINT64 sleepDurationTicks,
    UINT32 deadlineMilliseconds
)
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"System power event", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(static_cast<uint32_t>(powerEvent), "power event"),
        TraceLoggingUInt32(static_cast<uint32_t>(flags), "flags"),
        TraceLoggingUInt64(sequence, "sequence"),
        TraceLoggingUInt64(sleepDurationTicks, "sleep duration ticks"),
        TraceLoggingUInt32(deadlineMilliseconds, "deadline ms")
    );

    if (m_shuttingDown.load()) return S_OK;

    switch (powerEvent)
    {
    case MidiSystemPowerEvent_Resumed:
    case MidiSystemPowerEvent_ResumeSettled:
        // Initialize started the worker. It does the work; this returns right away.
        if (!m_reconcileRequested)
        {
            return S_OK;
        }

        m_reconcileAfterResume.store(true);
        m_reconcileRequested.SetEvent();
        break;

    case MidiSystemPowerEvent_Suspending:
    default:
        // pins stay open through sleep, so apps keep their connections
        break;
    }

    return S_OK;
}


_Use_decl_annotations_
winrt::hstring CMidi2KSMidiEndpointManager::FindMatchingInstantiatedEndpoint(WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& criteria)
{
    criteria.Normalize();

    for (auto const& pin : m_AvailableMidiPins)
    {
        WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria available{};

        available.DeviceInstanceId = pin->InstanceId;
        available.EndpointDeviceId = pin->EndpointDeviceId;
        available.UsbVendorId = pin->VID;
        available.UsbProductId = pin->PID;
        available.UsbSerialNumber = pin->SerialNumber;
        available.TransportSuppliedEndpointName = pin->Name;
        available.DeviceManufacturerName = pin->ManufacturerName;

        if (available.Matches(criteria))
        {
            return available.EndpointDeviceId;
        }
    }

    return L"";

}

HRESULT
CMidi2KSMidiEndpointManager::Shutdown()
{
    TraceLoggingWrite(
        MidiKSTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this")
        );

    if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
    {
        // joined before the watcher, the pin list and the device manager go away
        StopReconcileWorker();
    }
    else
    {
        // no reconcile worker to stop
    }

    TransportState::Current().Shutdown();
    m_Watcher.Stop();
    m_EnumerationCompleted.wait(500);
    m_DeviceAdded.revoke();
    m_DeviceRemoved.revoke();
    m_DeviceUpdated.revoke();
    m_DeviceStopped.revoke();
    m_DeviceEnumerationCompleted.revoke();

    m_midiDeviceManager.reset();
    m_midiProtocolManager.reset();

    // Clear pin information after enumeration is shut down
    // to prevent it from being cleared while in use by the
    // watcher.
    m_AvailableMidiPins.clear();

    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        auto lock = m_hardwareParentDeviceNamesLock.lock();
        m_hardwareParentDeviceNames.clear();
    }

    return S_OK;
}