// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================



#include "pch.h"

#include <sstream>      // for the string stream in parsing of VID/PID/Serial from parent id
#include <iostream>     // for getline for string parsing of VID/PID/Serial from parent id

#include "MidiPnpUtilities.h"
#include "midi_ksa_usb_strings.h"
#include "Feature_Servicing_MIDI2CustomOutgoingLatency.h"
#include "Feature_Servicing_MIDI2PortNamingRework.h"
#include "Feature_Servicing_MIDI2DuplicateDeviceNaming.h"
#include "Feature_Servicing_MIDI2KSAShutdownCrash.h"
#include "Feature_Servicing_MIDI2KSAPinChangesWhileOpen.h"
#include "Feature_Servicing_MIDI2SystemPowerEvents.h"

using namespace wil;
using namespace winrt::Windows::Devices::Enumeration;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Foundation::Collections;
using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;

namespace
{
    // Read from the device before the parent definition lock is taken, because this touches the USB
    // hub and that must never happen with the map held.
    KsaUsbStrings::UsbDeviceStrings ResolveUsbDeviceStrings(_In_ DeviceInformation const& parentDevice) noexcept
    {
        try
        {
            if (parentDevice == nullptr) { return { }; }

            std::wstring hardwareParentName{ };
            std::wstring hardwareParentInstanceId{ };

            if (!internal::GetHardwareParentDeviceName(
                std::wstring{ parentDevice.Id().c_str() }, hardwareParentName, hardwareParentInstanceId))
            {
                return { };
            }

            return KsaUsbStrings::GetUsbDeviceStrings(hardwareParentInstanceId);
        }
        CATCH_LOG();

        return { };
    }
}

namespace
{
    // DeviceWatcherStatus as a loggable value. 0xFFFFFFFF means the watcher itself is null.
    uint32_t GetWatcherStatusValue(_In_ DeviceWatcher const& watcher) noexcept
    {
        try
        {
            return watcher ? static_cast<uint32_t>(watcher.Status()) : 0xFFFFFFFF;
        }
        catch (...)
        {
            return 0xFFFFFFFE;
        }
    }

    uint32_t ElapsedMillisecondsSince(_In_ uint64_t const startTicks) noexcept
    {
        auto const frequency = internal::GetMidiTimestampFrequency();
        if (frequency == 0) return 0;

        return static_cast<uint32_t>(((internal::GetCurrentMidiTimestamp() - startTicks) * MILLISECONDS_PER_SECOND) / frequency);
    }
}

#define INITIAL_ENUMERATION_TIMEOUT_MS 40000        // on my PC, with 70+ inputs and outputs this can take 30 seconds. 
_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::Initialize(
    IMidiDeviceManager* midiDeviceManager,
    IMidiEndpointProtocolManager* midiEndpointProtocolManager
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"), 
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    RETURN_HR_IF_NULL(E_INVALIDARG, midiDeviceManager);
    RETURN_HR_IF_NULL(E_INVALIDARG, midiEndpointProtocolManager);

    RETURN_IF_FAILED(midiDeviceManager->QueryInterface(__uuidof(IMidiDeviceManager), (void**)&m_midiDeviceManager));
    RETURN_IF_FAILED(midiEndpointProtocolManager->QueryInterface(__uuidof(IMidiEndpointProtocolManager), (void**)&m_midiProtocolManager));

    if (SUCCEEDED(wil::reg::get_value_dword_nothrow(HKEY_LOCAL_MACHINE, MIDI_ROOT_REG_KEY, KSA_INTERFACE_ENUM_TIMEOUT_REG_VALUE, &m_individualInterfaceEnumTimeoutMilliseconds)))
    {
        m_individualInterfaceEnumTimeoutMilliseconds = max(m_individualInterfaceEnumTimeoutMilliseconds, KSA_INTERFACE_ENUM_TIMEOUT_MS_MINIMUM_VALUE);
        m_individualInterfaceEnumTimeoutMilliseconds = min(m_individualInterfaceEnumTimeoutMilliseconds, KSA_INTERFACE_ENUM_TIMEOUT_MS_MAXIMUM_VALUE);
    }
    else
    {
        m_individualInterfaceEnumTimeoutMilliseconds = DEFAULT_KSA_INTERFACE_ENUM_TIMEOUT_MS;
    }

    // calculate the timeout in ticks
    m_individualInterfaceEnumTimeoutTicks = static_cast<uint64_t>(m_individualInterfaceEnumTimeoutMilliseconds * static_cast<double>(internal::GetMidiTimestampFrequency()) / MILLISECONDS_PER_SECOND);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Calculated max timeout for interfact arrival", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(m_individualInterfaceEnumTimeoutTicks, "in ticks"),
        TraceLoggingUInt32(m_individualInterfaceEnumTimeoutMilliseconds, "in milliseconds")
        );


    // events must exist before the worker thread starts, and the worker must be running
    // before the watcher starts delivering into the change queue
    m_initialEndpointCreationCompleted.create(wil::EventOptions::ManualReset);
    m_EnumerationCompleted.create(wil::EventOptions::ManualReset);
    m_endpointCreationThreadWakeup.create(wil::EventOptions::ManualReset);
    m_interfaceChangeQueued.create(wil::EventOptions::ManualReset);
    m_watcherStopped.create(wil::EventOptions::ManualReset);

    // worker thread to handle endpoint creation, since we're enumerating interfaces now and need to aggregate them
    std::jthread endpointCreationWorkerThread(std::bind_front(&CMidi2KSAggregateMidiEndpointManager3::EndpointCreationThreadWorker, this));
    m_endpointCreationThread = std::move(endpointCreationWorkerThread);

    RETURN_IF_FAILED(CreateAndStartWatcher());

    // Wait for everything to be created so that they're available immediately after service start.
    bool const enumerationSignaled = m_EnumerationCompleted.wait(INITIAL_ENUMERATION_TIMEOUT_MS);
    bool const endpointCreationSignaled = m_initialEndpointCreationCompleted.wait(INITIAL_ENUMERATION_TIMEOUT_MS);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Initial enumeration waits completed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingBool(enumerationSignaled, "enumeration signaled"),
        TraceLoggingBool(endpointCreationSignaled, "endpoint creation signaled"),
        TraceLoggingBool(m_watcherStopped.is_signaled(), "watcher stopped"),
        TraceLoggingUInt32(GetWatcherStatusValue(m_watcher), "watcher status")
    );

    if (!m_pendingEndpointDefinitions.empty())
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Enumeration completed or timed out with endpoint definitions left pending.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(m_pendingEndpointDefinitions.size()), "count pending definitions")
        );
    }

    return S_OK;
}


typedef struct {
    BYTE GroupIndex;        // index (0-15) of the group this pin maps to. It's also use when deciding on WinMM names
    UINT32 PinId;           // KS Pin number
    MidiFlow PinDataFlow;   // an input pin is MidiFlowIn, and from the user's perspective, a MIDI Output
    std::wstring FilterId;  // full filter id for this pin
} PinMapEntryStagingEntry3;


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::UpdateNameTableWithCustomProperties(
    std::shared_ptr<KsAggregateEndpointDefinition3> masterEndpointDefinition,
    std::shared_ptr<WindowsMidiServicesPluginConfigurationLib::MidiEndpointCustomProperties> customProperties)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, masterEndpointDefinition);
    RETURN_HR_IF_NULL_EXPECTED(S_OK, customProperties);
    RETURN_HR_IF(S_OK, customProperties->Midi1Destinations.size() == 0 && customProperties->Midi1Sources.size() == 0);

    for (auto const& pinEntry : masterEndpointDefinition->MidiDestinationPins)
    {
        // message destination (output port), pin flow is In
        if (auto customConfiguredName = customProperties->Midi1Destinations.find(pinEntry->GroupIndex);
            customConfiguredName != customProperties->Midi1Destinations.end())
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Found custom name for a Midi 1 destination.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(masterEndpointDefinition->EndpointDeviceInstanceId.c_str(), MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD),
                TraceLoggingWideString(customConfiguredName->second.Name.c_str(), "custom name"),
                TraceLoggingUInt8(pinEntry->GroupIndex, "group index")
            );

            masterEndpointDefinition->EndpointNameTable.UpdateDestinationEntryCustomName(pinEntry->GroupIndex, customConfiguredName->second.Name);
        }
    }

    for (auto const& pinEntry : masterEndpointDefinition->MidiSourcePins)
    {
        // message source (input port), pin flow is Out
        if (auto customConfiguredName = customProperties->Midi1Sources.find(pinEntry->GroupIndex);
            customConfiguredName != customProperties->Midi1Sources.end())
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Found custom name for a Midi 1 source.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(masterEndpointDefinition->EndpointDeviceInstanceId.c_str(), MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD),
                TraceLoggingWideString(customConfiguredName->second.Name.c_str(), "custom name"),
                TraceLoggingUInt8(pinEntry->GroupIndex, "group index")
            );

            masterEndpointDefinition->EndpointNameTable.UpdateSourceEntryCustomName(pinEntry->GroupIndex, customConfiguredName->second.Name);
        }
    }


    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::BuildPinsAndGroupTerminalBlocksPropertyData(
    std::shared_ptr<KsAggregateEndpointDefinition3> masterEndpointDefinition,
    std::vector<std::byte>& pinMapPropertyData,
    std::vector<internal::GroupTerminalBlockInternal>& groupTerminalBlocks)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, masterEndpointDefinition);

    uint8_t currentBlockNumber{ 0 };
    std::vector<PinMapEntryStagingEntry3> pinMapEntries{ };

    for (auto const& pin : masterEndpointDefinition->GetAllPins())
    {
        RETURN_HR_IF(E_INVALIDARG, pin->FilterDeviceId.empty());

        internal::GroupTerminalBlockInternal gtb;

        gtb.Number = ++currentBlockNumber;
        gtb.GroupCount = 1; // always a single group for aggregate MIDI 1.0 devices

        PinMapEntryStagingEntry3 pinMapEntry{ };

        pinMapEntry.PinId = pin->PinNumber;
        pinMapEntry.FilterId = pin->FilterDeviceId;
        pinMapEntry.PinDataFlow = pin->PinDataFlow;

        //MidiFlow flowFromUserPerspective;

        pinMapEntry.GroupIndex = pin->GroupIndex;
        gtb.FirstGroupIndex = pin->GroupIndex;

        if (pin->PinDataFlow == MidiFlow::MidiFlowIn)  // pin in, so user out : A MIDI Destination
        {
            gtb.Direction = MIDI_GROUP_TERMINAL_BLOCK_INPUT;   // from the pin/gtb's perspective

            auto nameTableEntry = masterEndpointDefinition->EndpointNameTable.GetDestinationEntry(gtb.FirstGroupIndex);
            if (nameTableEntry != nullptr && nameTableEntry->NewStyleName[0] != static_cast<wchar_t>(0))
            {
                gtb.Name = internal::TrimmedWStringCopy(nameTableEntry->NewStyleName);
            }
        }
        else if (pin->PinDataFlow == MidiFlow::MidiFlowOut)  // pin out, so user in : A MIDI Source
        {
            gtb.Direction = MIDI_GROUP_TERMINAL_BLOCK_OUTPUT;   // from the pin/gtb's perspective
            auto nameTableEntry = masterEndpointDefinition->EndpointNameTable.GetSourceEntry(gtb.FirstGroupIndex);
            if (nameTableEntry != nullptr && nameTableEntry->NewStyleName[0] != static_cast<wchar_t>(0))
            {
                gtb.Name = internal::TrimmedWStringCopy(nameTableEntry->NewStyleName);
            }
        }
        else
        {
            RETURN_IF_FAILED(E_INVALIDARG);
        }

        // name fallback
        if (gtb.Name.empty())
        {
            gtb.Name = masterEndpointDefinition->EndpointName;

            if (gtb.FirstGroupIndex > 0)
            {
                gtb.Name += L" " + std::wstring{ gtb.FirstGroupIndex };
            }
        }

        // default values as defined in the MIDI 2.0 USB spec
        gtb.Protocol = 0x01;                // midi 1.0
        gtb.MaxInputBandwidth = 0x0001;     // 31.25 kbps
        gtb.MaxOutputBandwidth = 0x0001;    // 31.25 kbps

        groupTerminalBlocks.push_back(gtb);
        pinMapEntries.push_back(pinMapEntry);
    }

    // Write Pin Map Property
    // =====================================================

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Building pin map property", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(masterEndpointDefinition->EndpointName.c_str(), "name")
    );

    // build the pin map property value
    KSAGGMIDI_PIN_MAP_PROPERTY_VALUE pinMap{ };

    size_t totalStringSizesIncludingNulls{ 0 };
    for (auto const& entry : pinMapEntries)
    {
        totalStringSizesIncludingNulls += ((entry.FilterId.length() + 1) * sizeof(wchar_t));
    }

    size_t totalMemoryBytes{
        SIZET_KSAGGMIDI_PIN_MAP_PROPERTY_VALUE_HEADER +
        SIZET_KSAGGMIDI_PIN_MAP_PROPERTY_ENTRY_WITHOUT_STRING * pinMapEntries.size() +
        totalStringSizesIncludingNulls };

    pinMapPropertyData.resize(totalMemoryBytes);
    auto currentPos = pinMapPropertyData.data();

    // header
    auto pinMapHeader = (PKSAGGMIDI_PIN_MAP_PROPERTY_VALUE)currentPos;
    pinMapHeader->TotalByteCount = (UINT32)totalMemoryBytes;
    currentPos += SIZET_KSAGGMIDI_PIN_MAP_PROPERTY_VALUE_HEADER;

    for (auto const& entry : pinMapEntries)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Processing Pin Map entry", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(masterEndpointDefinition->EndpointName.c_str(), "name"),
            TraceLoggingUInt32(entry.PinId, "Pin Id"),
            TraceLoggingUInt8(entry.GroupIndex, "Group Index"),
            TraceLoggingUInt32(static_cast<uint32_t>(entry.PinDataFlow), "Pin Data Flow"),
            TraceLoggingWideString(entry.FilterId.c_str(), "Filter Id")
        );

        PKSAGGMIDI_PIN_MAP_PROPERTY_ENTRY propEntry = (PKSAGGMIDI_PIN_MAP_PROPERTY_ENTRY)currentPos;

        propEntry->ByteCount = (UINT)(SIZET_KSAGGMIDI_PIN_MAP_PROPERTY_ENTRY_WITHOUT_STRING + ((entry.FilterId.length() + 1) * sizeof(wchar_t)));
        propEntry->GroupIndex = entry.GroupIndex;
        propEntry->PinDataFlow = entry.PinDataFlow;
        propEntry->PinId = entry.PinId;

        if (!entry.FilterId.empty())
        {
            wcscpy_s((wchar_t*)propEntry->FilterId, entry.FilterId.length() + 1, entry.FilterId.c_str());
        }

        currentPos += propEntry->ByteCount;
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"All pin map entries copied to property memory", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(masterEndpointDefinition->EndpointName.c_str(), "name")
    );


    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::DeviceCreateMidiUmpEndpoint(
    std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition    
)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, endpointDefinition);

    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDevice { nullptr };
    RETURN_IF_FAILED(FindExistingParentDeviceDefinitionForEndpoint(endpointDefinition, parentDevice));
    RETURN_HR_IF_NULL(E_UNEXPECTED, parentDevice);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointDeviceInstanceId.c_str(), "device instance id"),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "endpoint name"),
        TraceLoggingWideString(parentDevice->DeviceName.c_str(), "device name"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointDefinition->MidiSourcePins.size()), "source pin count"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointDefinition->MidiDestinationPins.size()), "destination pin count")
        );

    DEVPROP_BOOLEAN devPropTrue = DEVPROP_TRUE;

    // we require at least one valid pin, and no more than 32 total pins (16 in, 16 out, max)
    RETURN_HR_IF(E_INVALIDARG, endpointDefinition->MidiSourcePins.size() > 16);
    RETURN_HR_IF(E_INVALIDARG, endpointDefinition->MidiDestinationPins.size() > 16);
    RETURN_HR_IF(E_INVALIDARG, endpointDefinition->MidiSourcePins.empty() && endpointDefinition->MidiDestinationPins.empty());


    // update the pins set set all the needed properties
    RETURN_IF_FAILED(UpdateNewPinDefinitions(endpointDefinition, parentDevice));



    std::vector<DEVPROPERTY> interfaceDevProperties;

    MIDIENDPOINTCOMMONPROPERTIES commonProperties{};
    commonProperties.TransportId = TRANSPORT_LAYER_GUID;
    commonProperties.EndpointDeviceType = MidiEndpointDeviceType_Normal;
    commonProperties.FriendlyName = endpointDefinition->EndpointName.c_str();
    commonProperties.TransportCode = TRANSPORT_CODE;
    commonProperties.EndpointName = endpointDefinition->EndpointName.c_str();
    commonProperties.EndpointDescription = nullptr;
    commonProperties.CustomEndpointName = nullptr;
    commonProperties.CustomEndpointDescription = nullptr;
    commonProperties.UniqueIdentifier = parentDevice->SerialNumber.empty() ? nullptr : parentDevice->SerialNumber.c_str();
    commonProperties.ManufacturerName = parentDevice->ManufacturerName.empty() ? nullptr : parentDevice->ManufacturerName.c_str();
    commonProperties.SupportedDataFormats = MidiDataFormats::MidiDataFormats_UMP;
    commonProperties.NativeDataFormat = MidiDataFormats_ByteStream;

    UINT32 capabilities{ 0 };
    capabilities |= MidiEndpointCapabilities_SupportsMultiClient;
    capabilities |= MidiEndpointCapabilities_GenerateIncomingTimestamps;
    capabilities |= MidiEndpointCapabilities_SupportsMidi1Protocol;
    commonProperties.Capabilities = (MidiEndpointCapabilities)capabilities;


    std::vector<std::byte> pinMapPropertyData;
    std::vector<internal::GroupTerminalBlockInternal> groupTerminalBlocks{ };
    std::vector<std::byte> nameTablePropertyData;

    RETURN_IF_FAILED(BuildPinsAndGroupTerminalBlocksPropertyData(
        endpointDefinition,
        pinMapPropertyData,
        groupTerminalBlocks));

    // Write out the KSComponentId information, if available.
    if (endpointDefinition->KsComponentIdSize > 0)
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_KsComponentId, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BINARY, static_cast<uint32_t>(endpointDefinition->KsComponentIdSize), &endpointDefinition->KsComponentId });
    }
    else
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_KsComponentId, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_EMPTY, 0, nullptr });
    }

    interfaceDevProperties.push_back({ { DEVPKEY_KsAggMidiGroupPinMap, DEVPROP_STORE_SYSTEM, nullptr },
        DEVPROP_TYPE_BINARY, static_cast<uint32_t>(pinMapPropertyData.size()), pinMapPropertyData.data() });


    // Write Group Terminal Block Property
    // =====================================================

    std::vector<std::byte> groupTerminalBlockPropertyData{};

    if (internal::WriteGroupTerminalBlocksToPropertyDataPointer(groupTerminalBlocks, groupTerminalBlockPropertyData))
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_GroupTerminalBlocks, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BINARY, static_cast<uint32_t>(groupTerminalBlockPropertyData.size()),
            (PVOID)groupTerminalBlockPropertyData.data() });
    }
    else
    {
        // write empty data
        interfaceDevProperties.push_back({ { PKEY_MIDI_GroupTerminalBlocks, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_EMPTY, 0, nullptr });
    }


    // Fold in custom properties, including MIDI 1 port names and naming approach
    // ===============================================================================

    WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria matchCriteria{};
    matchCriteria.DeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(endpointDefinition->EndpointDeviceInstanceId);
    matchCriteria.UsbVendorId = parentDevice->VID;
    matchCriteria.UsbProductId = parentDevice->PID;
    matchCriteria.UsbSerialNumber = parentDevice->SerialNumber;
    matchCriteria.TransportSuppliedEndpointName = endpointDefinition->EndpointName;

    auto customProperties = TransportState::Current().GetConfigurationManager()->CustomPropertiesCache()->GetProperties(matchCriteria);

    // rebuild the name table, using the custom properties if present
    RETURN_IF_FAILED(UpdateNameTableWithCustomProperties(endpointDefinition, customProperties));

    std::wstring customName{ };
    std::wstring customDescription{ };
    if (customProperties != nullptr)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Found custom properties cached for this endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointDeviceInstanceId.c_str(), MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(customProperties->Midi1Sources.size()), "MIDI 1 Source count"),
            TraceLoggingUInt32(static_cast<uint32_t>(customProperties->Midi1Destinations.size()), "MIDI 1 Destination count")
        );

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

        // this includes image, the Midi 1 naming approach, etc.
        customProperties->WriteNonCommonProperties(interfaceDevProperties);
    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No cached custom properties for this endpoint.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointDeviceInstanceId.c_str(), MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD)
        );
    }

    // Write Name table property, folding in the custom names we discovered earlier
    // ===============================================================================================
    RETURN_IF_FAILED(UpdateNameTableWithCustomProperties(endpointDefinition, customProperties));
    endpointDefinition->EndpointNameTable.WriteProperties(interfaceDevProperties);


    // Write USB VID/PID Data
    // =====================================================

    if (parentDevice->VID > 0)
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_UsbVID, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_UINT16, static_cast<ULONG>(sizeof(UINT16)), (PVOID)&parentDevice->VID });
    }
    else
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_UsbVID, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_EMPTY, 0, nullptr });
    }

    if (parentDevice->PID > 0)
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_UsbPID, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_UINT16, static_cast<ULONG>(sizeof(UINT16)), (PVOID)&parentDevice->PID });
    }
    else
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_UsbPID, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_EMPTY, 0, nullptr });
    }


    // Despite being a MIDI 1 device, we present as a UMP endpoint, so we need to set 
    // this property so the service can create the MIDI 1 ports without waiting for 
    // function blocks/discovery to complete or timeout (which it never will)
    interfaceDevProperties.push_back({ { PKEY_MIDI_EndpointDiscoveryProcessComplete, DEVPROP_STORE_SYSTEM, nullptr },
        DEVPROP_TYPE_BOOLEAN, (ULONG)sizeof(devPropTrue), (PVOID)&devPropTrue });

    SW_DEVICE_CREATE_INFO createInfo{ };

    createInfo.cbSize = sizeof(createInfo);
    createInfo.pszInstanceId = endpointDefinition->EndpointDeviceInstanceId.c_str();
    createInfo.CapabilityFlags = SWDeviceCapabilitiesNone;
    createInfo.pszDeviceDescription = endpointDefinition->EndpointName.c_str();

    // Call the device manager and finish the creation

    HRESULT swdCreationResult;
    wil::unique_cotaskmem_string newDeviceInterfaceId;

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Activating endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );

    // set to true if we only want to create UMP endpoints
    bool umpOnly = false;

    LOG_IF_FAILED(
        swdCreationResult = m_midiDeviceManager->ActivateEndpoint(
            parentDevice->DeviceInstanceId.c_str(),
            umpOnly,
            MidiFlow::MidiFlowBidirectional,            // bidi only for the UMP endpoint
            &commonProperties,
            (ULONG)interfaceDevProperties.size(),
            (ULONG)0,
            interfaceDevProperties.data(),
            nullptr,
            &createInfo,
            &newDeviceInterfaceId)
    );

    if (SUCCEEDED(swdCreationResult))
    {
        auto lock = m_activatedEndpointDefinitionsLock.lock();

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Aggregate UMP endpoint created", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name"),
            TraceLoggingWideString(newDeviceInterfaceId.get(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        // return new device interface id
        endpointDefinition->EndpointDeviceId = internal::NormalizeEndpointInterfaceIdWStringCopy(std::wstring{ newDeviceInterfaceId.get() });

        // Add to internal endpoint manager
        m_activatedEndpointDefinitions.insert_or_assign(
            internal::NormalizeDeviceInstanceIdWStringCopy(endpointDefinition->EndpointDeviceInstanceId),
            endpointDefinition);

        return swdCreationResult;
    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_ERROR,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Aggregate UMP endpoint creation failed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name"),
            TraceLoggingHResult(swdCreationResult, MIDI_TRACE_EVENT_HRESULT_FIELD)
        );

        return swdCreationResult;
    }
}



_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::DeviceUpdateExistingMidiUmpEndpointWithFilterChanges(
    std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition
)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, endpointDefinition);

    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDevice{ nullptr };
    RETURN_IF_FAILED(FindExistingParentDeviceDefinitionForEndpoint(endpointDefinition, parentDevice));
    RETURN_HR_IF_NULL(E_UNEXPECTED, parentDevice);


    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );

    // we require at least one valid pin
    RETURN_HR_IF(E_INVALIDARG, endpointDefinition->MidiDestinationPins.empty() && endpointDefinition->MidiSourcePins.empty());

    std::vector<DEVPROPERTY> interfaceDevProperties{ };

    std::vector<std::byte> pinMapPropertyData;
    std::vector<internal::GroupTerminalBlockInternal> groupTerminalBlocks{ };
    std::vector<std::byte> nameTablePropertyData;

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"About to build pins and GTB property data", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );

    // update the pin map to have all the existing pins
    // plus the new pins. Update Group Terminal Blocks at the same time.
    RETURN_IF_FAILED(BuildPinsAndGroupTerminalBlocksPropertyData(
        endpointDefinition,
        pinMapPropertyData,
        groupTerminalBlocks));


    // Write Pin Map Property
    // =====================================================
    interfaceDevProperties.push_back({ { DEVPKEY_KsAggMidiGroupPinMap, DEVPROP_STORE_SYSTEM, nullptr },
        DEVPROP_TYPE_BINARY, static_cast<uint32_t>(pinMapPropertyData.size()), pinMapPropertyData.data() });


    // Write Group Terminal Block Property
    // =====================================================

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"About to write group terminal blocks", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );

    std::vector<std::byte> groupTerminalBlockData;

    if (internal::WriteGroupTerminalBlocksToPropertyDataPointer(groupTerminalBlocks, groupTerminalBlockData))
    {
        interfaceDevProperties.push_back({ { PKEY_MIDI_GroupTerminalBlocks, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BINARY, (ULONG)groupTerminalBlockData.size(), (PVOID)groupTerminalBlockData.data() });
    }
    else
    {
        // write empty data
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"About to fold in custom properties", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );

    // Fold in custom properties, including MIDI 1 port names and naming approach
    // ===============================================================================

    WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria matchCriteria{};
    matchCriteria.DeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(endpointDefinition->EndpointDeviceInstanceId);

    // Removed VID/PID/Serial/Name from match criteria right now. Currently, wrong endpoints are matching
    // when there are multiple attached to the system. We're using DeviceInstanceId only. It's also getting
    // messed up when there are multiple of the same device, and that device has a bogus serial number like
    // "no serial number". I wish companies followed the USB spec.
    
    //matchCriteria.UsbVendorId = parentDevice->VID;
    //matchCriteria.UsbProductId = parentDevice->PID;
    //matchCriteria.UsbSerialNumber = parentDevice->SerialNumber;
    //matchCriteria.TransportSuppliedEndpointName = endpointDefinition->EndpointName;

    auto customProperties = TransportState::Current().GetConfigurationManager()->CustomPropertiesCache()->GetProperties(matchCriteria);

    std::wstring customName{ };
    std::wstring customDescription{ };
    if (customProperties != nullptr)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Found custom properties cached for this endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointDeviceInstanceId.c_str(), MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(customProperties->Midi1Sources.size()), "MIDI 1 Source count"),
            TraceLoggingUInt32(static_cast<uint32_t>(customProperties->Midi1Destinations.size()), "MIDI 1 Destination count")
        );

        // this includes image, the Midi 1 naming approach, etc.
        customProperties->WriteNonCommonProperties(interfaceDevProperties);
    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No cached custom properties for this endpoint.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointDeviceInstanceId.c_str(), MIDI_TRACE_EVENT_DEVICE_INSTANCE_ID_FIELD)
        );
    }

    // store the property data for the name table
    endpointDefinition->EndpointNameTable.WriteProperties(interfaceDevProperties);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"About to update name table", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );


    // Write Name table property, folding in the custom names we discovered earlier
    // ===============================================================================================
    RETURN_IF_FAILED(UpdateNameTableWithCustomProperties(endpointDefinition, customProperties));
    endpointDefinition->EndpointNameTable.WriteProperties(interfaceDevProperties);



    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"About to update endpoint properties in the MIDI Device Manager", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name")
    );
    HRESULT updateResult{};

    LOG_IF_FAILED(updateResult = m_midiDeviceManager->UpdateEndpointProperties(
        endpointDefinition->EndpointDeviceId.c_str(),
        static_cast<ULONG>(interfaceDevProperties.size()),
        interfaceDevProperties.data()
    ));


    if (SUCCEEDED(updateResult))
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Aggregate UMP endpoint updated with new filter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointDeviceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        // Add to internal endpoint manager
        m_activatedEndpointDefinitions.insert_or_assign(
            internal::NormalizeDeviceInstanceIdWStringCopy(endpointDefinition->EndpointDeviceInstanceId),
            endpointDefinition);

        if (Feature_Servicing_MIDI2KSAPinChangesWhileOpen::IsEnabled())
        {
            // a connection already open read the pin map when it opened
            LOG_IF_FAILED(TransportState::Current().PublishPinMapToOpenEndpoint(endpointDefinition->EndpointDeviceId, pinMapPropertyData));
        }

    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_ERROR,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Aggregate UMP endpoint update failed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "name"),
            TraceLoggingHResult(updateResult, MIDI_TRACE_EVENT_HRESULT_FIELD)
        );
    }

    return updateResult;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::GetPinName(HANDLE const hFilter, UINT const pinIndex, std::wstring& pinName)
{
    std::unique_ptr<WCHAR> pinNameData;
    ULONG pinNameDataSize{ 0 };

    auto pinNameHR = PinPropertyAllocate(
        hFilter,
        pinIndex,
        KSPROPSETID_Pin,
        KSPROPERTY_PIN_NAME,
        (PVOID*)&pinNameData,
        &pinNameDataSize
    );

    if (SUCCEEDED(pinNameHR) || pinNameHR == HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND))
    {
        // Check to see if the pin has an iJack name
        if (pinNameDataSize > 0)
        {
            pinName = pinNameData.get();
            
            return S_OK;
        }
    }

    return E_FAIL;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::GetPinDataFlow(_In_ HANDLE const hFilter, _In_ UINT const pinIndex, _Inout_ KSPIN_DATAFLOW& dataFlow)
{
    auto dataFlowHR = PinPropertySimple(
        hFilter,
        pinIndex,
        KSPROPSETID_Pin,
        KSPROPERTY_PIN_DATAFLOW,
        &dataFlow,
        sizeof(KSPIN_DATAFLOW)
    );

    if (SUCCEEDED(dataFlowHR))
    {
        return S_OK;
    }

    return E_FAIL;
}


_Use_decl_annotations_
HRESULT 
CMidi2KSAggregateMidiEndpointManager3::GetKSDriverSuppliedName(HANDLE hInstantiatedFilter, std::wstring& name, KSCOMPONENTID &ksComponentId, DWORD& ksComponentIdSize)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    // get the name GUID

    KSCOMPONENTID componentId{};
    KSPROPERTY prop{};
    ULONG countBytesReturned{};

    prop.Id = KSPROPERTY_GENERAL_COMPONENTID;
    prop.Set = KSPROPSETID_General;
    prop.Flags = KSPROPERTY_TYPE_GET;

    auto hrComponent = SyncIoctl(
        hInstantiatedFilter,
        IOCTL_KS_PROPERTY,
        &prop,
        sizeof(KSPROPERTY),
        &componentId,
        sizeof(KSCOMPONENTID),
        &countBytesReturned
    );

    // changed to not log the failure here. Failures are expected for many devices, and it's adding noise to error logs
    if (FAILED(hrComponent))
    {
        return hrComponent;
    }

    if (countBytesReturned == sizeof(KSCOMPONENTID))
    {
        memcpy(&ksComponentId, &componentId, countBytesReturned);
        ksComponentIdSize = (DWORD) countBytesReturned;
    }

    // componentId.Name, this is the GUID which points to the registry location with the driver-supplied name

    if (componentId.Name != GUID_NULL)
    {
        // we have the GUID where this name is stored, so get the driver-supplied name from the registry

        WCHAR nameFromRegistry[MAX_PATH]{ 0 };   // this should only be MAXPNAMELEN, but if someone tampered with it, could be larger, hence MAX_PATH

        std::wstring regKey = L"SYSTEM\\CurrentControlSet\\Control\\MediaCategories\\" + internal::GuidToString(componentId.Name);

        if (SUCCEEDED(wil::reg::get_value_string_nothrow(HKEY_LOCAL_MACHINE, regKey.c_str(), L"Name", nameFromRegistry)))
        {
            name = nameFromRegistry;
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Name found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(name.c_str(), "name")
        );
        
        return S_OK;
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Name not found found (this is common)", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    return E_NOTFOUND;
}



#define KS_CATEGORY_AUDIO_GUID L"{6994AD04-93EF-11D0-A3CC-00A0C9223196}"



_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::ParseParentIdIntoVidPidSerial(
    std::wstring systemDevicesParentValue, 
    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDevice)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, parentDevice);

    if (systemDevicesParentValue.empty())
    {
        RETURN_IF_FAILED(E_INVALIDARG);
    }


    // Examples
    // ---------------------------------------------------------------------------
    // Parent values with serial:    USB\VID_16C0&PID_05E4\ContinuuMini_SN024066
    //                               USB\VID_2573&PID_008A\no_serial_number (yes, this is the iSerialNumber in USB :/
    //                                        0x03	iSerialNumber   "no serial number"
    //                               USB\VID_12E6&PID_002C\251959d4f21fc283
    // 
    // Parent values without serial: USB\VID_F055&PID_0069\8&2858bbac&0&4
    //                               USB\VID_2662&PID_000D\8&24eb0394&0&4
    //                               USB\VID_05E3&PID_0610\7&2f028fc9&0&4
    //                               ROOT\MOTUBUS\0000

    std::wstring parentVal = systemDevicesParentValue.c_str();

    std::wstringstream ss(parentVal);
    std::wstring usbSection{};

    std::getline(ss, usbSection, static_cast<wchar_t>('\\'));

    if (usbSection == L"USB")
    {
        // get the VID/PID section

        std::wstring vidPidSection{};

        std::getline(ss, vidPidSection, static_cast<wchar_t>('\\'));

        if (!vidPidSection.empty())
        {
            std::wstring serialSection{};
            std::getline(ss, serialSection, static_cast<wchar_t>('\\'));

            std::wstring vidPidString1{};
            std::wstring vidPidString2{};

            std::wstringstream ssVidPid(vidPidSection);
            std::getline(ssVidPid, vidPidString1, static_cast<wchar_t>('&'));
            std::getline(ssVidPid, vidPidString2, static_cast<wchar_t>('&'));

            wchar_t* end{ nullptr };

            // find the VID
            if (vidPidString1.starts_with(L"VID_"))
            {               
                parentDevice->VID = static_cast<uint16_t>(wcstol(vidPidString1.substr(4).c_str(), &end, 16));
            }
            else if (vidPidString2.starts_with(L"VID_"))
            {
                parentDevice->VID = static_cast<uint16_t>(wcstol(vidPidString2.substr(4).c_str(), &end, 16));
            }

            // find the PID
            if (vidPidString1.starts_with(L"PID_"))
            {
                parentDevice->PID = static_cast<uint16_t>(wcstol(vidPidString1.substr(4).c_str(), &end, 16));
            }
            else if (vidPidString2.starts_with(L"PID_"))
            {
                parentDevice->PID = static_cast<uint16_t>(wcstol(vidPidString2.substr(4).c_str(), &end, 16));
            }

            // serial numbers with a & in them, are generated by our system
            // it's possible a vendor may have a serial number with this in it,
            // but in that case, we just ditch it.
            if (serialSection.find_first_of('&') == serialSection.npos)
            {
                // Windows replaces spaces in the serial number with the underscore.
                // yes, this will end up catching the few (if any) serials that do 
                // actually include an underscore. However, there are a bunch with spaces.
                std::replace(serialSection.begin(), serialSection.end(), '_', ' ');
                parentDevice->SerialNumber = serialSection;
            }
        }
    }
    else
    {
        // not a USB device, or otherwise uses a custom driver. We can't count
        // on being able to parse the parent id. Example: MOTU has
        // ROOT\MOTUBUS\0000 as the parent
    }

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindPendingEndpointDefinitionForParentDevice(
    std::wstring parentDeviceInstanceId,
    std::shared_ptr<KsAggregateEndpointDefinition3>& endpointDefinition)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(parentDeviceInstanceId.c_str(), "parent deviec instance id")
    );

    auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parentDeviceInstanceId);

    for (auto const& endpoint : m_pendingEndpointDefinitions)
    {
        if (internal::NormalizeDeviceInstanceIdWStringCopy(endpoint->ParentDeviceInstanceId) == cleanParentDeviceInstanceId)
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Match found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(parentDeviceInstanceId.c_str(), "parent deviec instance id")
            );

            endpointDefinition = endpoint;
            return S_OK;
        }
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"No match found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(parentDeviceInstanceId.c_str(), "parent deviec instance id")
    );

    endpointDefinition = nullptr;

    return E_NOTFOUND;
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindActivatedEndpointDefinitionForFilterDevice(
    std::wstring filterDeviceId,
    std::shared_ptr<KsAggregateEndpointDefinition3>& endpointDefinition
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDeviceId.c_str(), "filter device id")
    );

    auto cleanFilterDeviceId = internal::NormalizeEndpointInterfaceIdWStringCopy(filterDeviceId);

    for (auto const& endpoint : m_activatedEndpointDefinitions)
    {
        for (auto const& pin: endpoint.second->GetAllPins())
        {
            if (internal::NormalizeEndpointInterfaceIdWStringCopy(pin->FilterDeviceId) == cleanFilterDeviceId)
            {
                TraceLoggingWrite(
                    MidiKSAggregateTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_VERBOSE,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Matching Endpoint found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(cleanFilterDeviceId.c_str(), "filter device id")
                );

                endpointDefinition = endpoint.second;
                return S_OK;
            }
        }
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"No match found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanFilterDeviceId.c_str(), "filter device id")
    );

    endpointDefinition = nullptr;

    return E_NOTFOUND;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindAllActivatedEndpointDefinitionsForParentDevice(
    std::wstring parentDeviceInstanceId,
    std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>>& endpointDefinitions
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(parentDeviceInstanceId.c_str(), "parent device instance id")
    );

    auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parentDeviceInstanceId);

    bool found { false };

    for (auto const& endpoint : m_activatedEndpointDefinitions)
    {
        if (internal::NormalizeDeviceInstanceIdWStringCopy(endpoint.second->ParentDeviceInstanceId) == cleanParentDeviceInstanceId)
        {
            endpointDefinitions.push_back(endpoint.second);
            found = true;
        }
    }


    if (found)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"One or more matching endpoints found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent device instance id")
        );

        return S_OK;
    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No matches found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent device instance id")
        );

        return E_NOTFOUND;
    }

}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindAllPendingEndpointDefinitionsForParentDevice(
    std::wstring parentDeviceInstanceId,
    std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>>& endpointDefinitions
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(parentDeviceInstanceId.c_str(), "parent device instance id")
    );

    auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parentDeviceInstanceId);

    bool found{ false };

    for (auto const& endpoint : m_pendingEndpointDefinitions)
    {
        if (internal::NormalizeDeviceInstanceIdWStringCopy(endpoint->ParentDeviceInstanceId) == cleanParentDeviceInstanceId)
        {
            endpointDefinitions.push_back(endpoint);
            found = true;
        }
    }


    if (found)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"One or more matching endpoints found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent device instance id")
        );

        return S_OK;
    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No matches found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent device instance id")
        );

        return E_NOTFOUND;
    }

}



_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindExistingParentDeviceDefinitionForEndpoint(
    std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition,
    std::shared_ptr<KsAggregateParentDeviceDefinition3>& parentDeviceDefinition
)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, endpointDefinition);

    auto cleanDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(endpointDefinition->ParentDeviceInstanceId);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Looking for matching parent", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanDeviceInstanceId.c_str(), "parent device instance id")
    );

    if (auto parent = m_allParentDeviceDefinitions.find(cleanDeviceInstanceId); parent != m_allParentDeviceDefinitions.end())
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Match found.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(cleanDeviceInstanceId.c_str(), "parent device instance id")
        );

        parentDeviceDefinition = parent->second;

        return S_OK;
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"No match found", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanDeviceInstanceId.c_str(), "parent device instance id")
    );

    return E_NOTFOUND;
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindOrCreateParentDeviceDefinitionForFilterDevice(
    DeviceInformation filterDevice,
    std::shared_ptr<KsAggregateParentDeviceDefinition3>& parentDeviceDefinition
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDevice.Id().c_str(), "filter device")
    );

    // we require that the System.Devices.DeviceInstanceId property was requested for the passed-in filter device
    auto deviceInstanceId = internal::SafeGetSwdPropertyFromDeviceInformation<winrt::hstring>(L"System.Devices.DeviceInstanceId", filterDevice, L"");
    RETURN_HR_IF(E_FAIL, deviceInstanceId.empty());

    auto additionalProperties = winrt::single_threaded_vector<winrt::hstring>();
    additionalProperties.Append(L"System.Devices.DeviceManufacturer");
    additionalProperties.Append(L"System.Devices.Manufacturer");
    additionalProperties.Append(L"System.Devices.Parent");

    auto parentDevice = DeviceInformation::CreateFromIdAsync(
        deviceInstanceId,
        additionalProperties, 
        winrt::Windows::Devices::Enumeration::DeviceInformationKind::Device).get();

    // Resolved before the lock below, because it can touch the USB hub and that must never happen
    // with the parent definition map held.
    KsaUsbStrings::UsbDeviceStrings usbStrings{ };

    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        usbStrings = ResolveUsbDeviceStrings(parentDevice);
    }

   
    auto lock = m_allParentDeviceDefinitionsLock.lock();    // we lock to avoid having one inserted while we're processing

    auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parentDevice.Id().c_str());

    if (auto it = m_allParentDeviceDefinitions.find(cleanParentDeviceInstanceId); it != m_allParentDeviceDefinitions.end())
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Found existing parent device.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent")
        );

        // we found a matching parent device. Return it.
        parentDeviceDefinition = it->second;

        return S_OK;
    }

    // We don't have one, create one and add, and get all the parent device information for it
    // we still have the map locked, so keep this code fast

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Parent device definition not already created. Creating now.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent")
    );

    auto newParentDeviceDefinition = std::make_shared<KsAggregateParentDeviceDefinition3>();
    RETURN_HR_IF_NULL(E_OUTOFMEMORY, newParentDeviceDefinition);

    newParentDeviceDefinition->DeviceName = parentDevice.Name();
    newParentDeviceDefinition->DeviceInstanceId = cleanParentDeviceInstanceId;

    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        // The node above is the driver's, so it is named for the driver. Walk up to the physical
        // device, where the USB iProduct string lands, and use the name the customer sees.
        std::wstring hardwareParentName{ };
        std::wstring hardwareParentInstanceId{ };

        if (internal::GetHardwareParentDeviceName(cleanParentDeviceInstanceId, hardwareParentName, hardwareParentInstanceId))
        {
            newParentDeviceDefinition->DeviceName = hardwareParentName;
            newParentDeviceDefinition->HardwareParentInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(hardwareParentInstanceId);
        }

        newParentDeviceDefinition->BaseDeviceName = newParentDeviceDefinition->DeviceName;
    }

    LOG_IF_FAILED(ParseParentIdIntoVidPidSerial(newParentDeviceDefinition->DeviceInstanceId, newParentDeviceDefinition));

    // only some vendor drivers provide an actual manufacturer
    // and all the in-box drivers just provide the Generic USB Audio string
    // TODO: Is "Generic USB Audio" a string that is localized? If so, this code will not have the intended effect outside of en-US
    auto manufacturer = internal::SafeGetSwdPropertyFromDeviceInformation<winrt::hstring>(L"System.Devices.DeviceManufacturer", parentDevice, L"");
    auto manufacturer2 = internal::SafeGetSwdPropertyFromDeviceInformation<winrt::hstring>(L"System.Devices.Manufacturer", parentDevice, L"");
    if (!manufacturer.empty() && manufacturer != L"(Generic USB Audio)" && manufacturer != L"Microsoft")
    {
        newParentDeviceDefinition->ManufacturerName = manufacturer;
    }
    else if (!manufacturer2.empty() && manufacturer2 != L"(Generic USB Audio)" && manufacturer2 != L"Microsoft")
    {
        newParentDeviceDefinition->ManufacturerName = manufacturer2;
    }

    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        // Only when the driver gave us nothing usable. The device's own iManufacturer is the
        // last resort, and an empty result here just leaves things as they were.
        if (newParentDeviceDefinition->ManufacturerName.empty() && !usbStrings.Manufacturer.empty())
        {
            newParentDeviceDefinition->ManufacturerName = usbStrings.Manufacturer;
        }

        // The parsed value is a guess: Windows synthesizes an id for a device which supplies no
        // serial, uppercases the real ones, and turns spaces into underscores. The device's own
        // string has none of those problems, so it wins whenever we managed to read one.
        if (!usbStrings.SerialNumber.empty())
        {
            newParentDeviceDefinition->SerialNumber = usbStrings.SerialNumber;
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"USB device strings resolved", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(newParentDeviceDefinition->ManufacturerName.c_str(), "manufacturer"),
            TraceLoggingWideString(newParentDeviceDefinition->SerialNumber.c_str(), "serial number"),
            TraceLoggingBool(!usbStrings.Manufacturer.empty(), "manufacturer came from the device"),
            TraceLoggingBool(!usbStrings.SerialNumber.empty(), "serial number came from the device")
        );
    }

    // Do we need to disambiguate this parent because another of the same device already exists?

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Checking for other parents with same name.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent")
    );

    uint32_t currentMaxIndex { 0 };
    bool otherParentsWithSameNameExist{ false };

    for (auto const& existingParent : m_allParentDeviceDefinitions)
    {
        if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
        {
            bool sameName{ false };

            // Compare the undisambiguated names. Comparing the published ones would let a third
            // device miss the second and be numbered "(2)" as well.
            sameName = existingParent.second->BaseDeviceName == newParentDeviceDefinition->BaseDeviceName;

            if (sameName)
            {
                // Now that the name comes from the physical device, every filter on a multi-interface
                // device matches by name. Those are one device, so numbering them apart would be wrong.
                if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                {
                    if (!newParentDeviceDefinition->HardwareParentInstanceId.empty() &&
                        existingParent.second->HardwareParentInstanceId == newParentDeviceDefinition->HardwareParentInstanceId)
                    {
                        continue;
                    }
                }
    
                currentMaxIndex = max(currentMaxIndex, existingParent.second->IndexOfDevicesWithThisSameName);
                otherParentsWithSameNameExist = true;
            }
        }
        else
        {
            if (existingParent.second->DeviceName == newParentDeviceDefinition->DeviceName)
            {
                currentMaxIndex = max(currentMaxIndex, existingParent.second->IndexOfDevicesWithThisSameName);
                otherParentsWithSameNameExist = true;
			}
        }
    }

    if (Feature_Servicing_MIDI2DuplicateDeviceNaming::IsEnabled())
    {
        // The service decides this now. It is the only place that sees every endpoint from every
        // transport, and it remembers which device holds which number across a disconnect.
        // Leaving the index at zero here means nothing downstream marks a name.
    }
    else
    {
        if (otherParentsWithSameNameExist)
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Found other parents with the same name.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent")
            );

            newParentDeviceDefinition->IndexOfDevicesWithThisSameName = currentMaxIndex + 1;

            if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
            {
                // Mark the endpoint name rather than the individual ports, so a port reads as belonging
                // to the second device instead of carrying an unexplained suffix.
                newParentDeviceDefinition->DeviceName = std::format(L"{0} ({1})",
                    newParentDeviceDefinition->BaseDeviceName,
                    newParentDeviceDefinition->IndexOfDevicesWithThisSameName + 1);
            }
        }
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Adding parent to device definitions list.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "parent"),
        TraceLoggingWideString(newParentDeviceDefinition->DeviceName.c_str(), "parent name")
    );

    m_allParentDeviceDefinitions[cleanParentDeviceInstanceId] = newParentDeviceDefinition;
    parentDeviceDefinition = newParentDeviceDefinition;

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Parent device definition added.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(cleanParentDeviceInstanceId.c_str(), "key (device instance id)")
    );

    return S_OK;
}


_Use_decl_annotations_
HRESULT 
CMidi2KSAggregateMidiEndpointManager3::FindUnusedEndpointIndexForParentDevice(
    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDeviceDefinition,
    uint32_t& unusedIndex)
{
    auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parentDeviceDefinition->DeviceInstanceId);

    // we'll use this to keep track of all the indexes already used
    std::vector<uint32_t> usedIndexes{ };

    // calling code will lock pending endpoint definitions
    for (auto const& ep : m_pendingEndpointDefinitions)
    {
        if (ep->ParentDeviceInstanceId == cleanParentDeviceInstanceId)
        {
            usedIndexes.push_back(ep->EndpointIndexForThisParentDevice);
        }
    }

    // calling code will lock activated endpoint definitions
    for (auto const& ep : m_activatedEndpointDefinitions)
    {
        if (ep.second->ParentDeviceInstanceId == cleanParentDeviceInstanceId)
        {
            usedIndexes.push_back(ep.second->EndpointIndexForThisParentDevice);
        }
    }

    // the majority of cases
    if (usedIndexes.size() == 0)
    {
        unusedIndex = 0;
        return S_OK;
    }

    // example: 0,1,2,3,5,6,7 because devices have been removed
    std::sort(usedIndexes.begin(), usedIndexes.end());
    for (uint32_t i = 0; i < static_cast<uint32_t>(usedIndexes.size()); i++)
    {
        if (i != usedIndexes[i])
        {
            // found an unused index return it.
            unusedIndex = i;
            return S_OK;
        }
    }

    // no empty spots, so return the next, which is the same as
    // the size of the vector, because 0-base
    unusedIndex = static_cast<uint32_t>(usedIndexes.size());

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::CreatePendingEndpointDefinitionForFilterDevice(
    DeviceInformation filterDevice,
    std::shared_ptr<KsAggregateEndpointDefinition3>& endpointDefinition

)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id")
    );

    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDeviceDefinition{ nullptr };

    RETURN_IF_FAILED(FindOrCreateParentDeviceDefinitionForFilterDevice(
        filterDevice,
        parentDeviceDefinition
        ));

    RETURN_HR_IF_NULL(E_POINTER, parentDeviceDefinition);

    // create a new endpoint
    auto newEndpointDefinition = std::make_shared<KsAggregateEndpointDefinition3>();
    RETURN_HR_IF_NULL(E_POINTER, newEndpointDefinition);

    // We need to ensure each endpoint has a unique id. They can't all use the ParentDeviceInstanceId as the
    // instance id because now some devices will have multiple endpoints. Instead, we need to add a suffix to 
    // that. We need this to be deterministic and not just a random GUID/number, so that device ids have a 
    // chance to match up when next enumerated after a restart or connect/disconnect.

    //auto parentLock = m_allParentDeviceDefinitionsLock.lock();
    //auto pendingEndpointsLock = m_pendingEndpointDefinitionsLock.lock();
    //auto activatedEndpointsLock = m_activatedEndpointDefinitionsLock.lock();


    uint32_t endpointIndexForThisParent{ 0 };

    RETURN_IF_FAILED(FindUnusedEndpointIndexForParentDevice(parentDeviceDefinition, endpointIndexForThisParent));

    newEndpointDefinition->EndpointIndexForThisParentDevice = endpointIndexForThisParent;
    newEndpointDefinition->ParentDeviceInstanceId = parentDeviceDefinition->DeviceInstanceId;

    // default hash is the device id.
    std::wstring hash;

    if (Feature_Servicing_MIDI2EndpointCustomizationEnhancements::IsEnabled())
    {
        hash = internal::StableWideStringHashString(parentDeviceDefinition->DeviceInstanceId);
    }
    else
    {
        std::hash<std::wstring> hasher;
        hash = std::to_wstring(hasher(parentDeviceDefinition->DeviceInstanceId));
    }

    if (endpointIndexForThisParent == 0)
    {
        newEndpointDefinition->EndpointName = parentDeviceDefinition->DeviceName;
        newEndpointDefinition->EndpointDeviceInstanceId = TRANSPORT_INSTANCE_ID_PREFIX + hash;
    }
    else
    {
        // pad the string with "0" characters to the left of the number, up to 3 places total.
        // we +1 so the second one is _002 and not _001
        newEndpointDefinition->EndpointDeviceInstanceId = std::format(L"{0}{1}_{2:0>3}", TRANSPORT_INSTANCE_ID_PREFIX, hash, endpointIndexForThisParent + 1);

        // add the name disambiguator to the endpoint. We +1 to the index for the same reasons as above. 
        newEndpointDefinition->EndpointName = std::format(L"{0} ({1})", parentDeviceDefinition->DeviceName, endpointIndexForThisParent + 1);
        //newEndpointDefinition->EndpointName = std::format(L"{1} - {0}", parentDeviceDefinition->DeviceName, endpointIndexForThisParent + 1);
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Adding pending aggregate UMP endpoint.", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    newEndpointDefinition->LastUpdatedTimestamp = internal::GetCurrentMidiTimestamp();
    m_pendingEndpointDefinitions.push_back(newEndpointDefinition);
    endpointDefinition = newEndpointDefinition;

    return S_OK;

}

//_Use_decl_annotations_
//HRESULT
//CMidi2KSAggregateMidiEndpointManager3::IncrementAndGetNextGroupIndex(
//    std::shared_ptr<KsAggregateEndpointDefinition3> definition,
//    MidiFlow dataFlowFromUserPerspective,
//    uint8_t& groupIndex)
//{
//    // the structure is initialized with -1 for the current group index in each direction
//
//    if (dataFlowFromUserPerspective == MidiFlow::MidiFlowIn)
//    {
//        definition->CurrentHighestMidiSourceGroupIndex++;
//        groupIndex = definition->CurrentHighestMidiSourceGroupIndex;
//    }
//    else
//    {
//        definition->CurrentHighestMidiDestinationGroupIndex++;
//        groupIndex = definition->CurrentHighestMidiDestinationGroupIndex;
//    }
//
//    // some error checking just in case.
//    if (groupIndex > 15)
//    {
//        return E_FAIL;
//    }
//    else
//    {
//        return S_OK;
//    }
//}

_Use_decl_annotations_
void CMidi2KSAggregateMidiEndpointManager3::EndpointCreationThreadWorker(
    std::stop_token token)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Worker: Enter.", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );


    while (!token.stop_requested())
    {
        DrainInterfaceChangeQueue(token);
        RestartWatcherIfAborted();

        if (m_pendingEndpointDefinitions.empty())
        {
            m_endpointCreationThreadWakeup.ResetEvent();

            // we sleep KSA_EMPTY_NEW_ENDPOINT_QUEUE_SLEEP_MS max at a time if initial enumeration 
            // has completed. The addition of a new endpoint will wake this up but endpoint
            // creation is something that happens a lot at start and then rarely afterwards, so 
            // we don't want to chew more CPU than necessary
            if (m_initialEndpointCreationCompleted && !token.stop_requested() && InterfaceChangeQueueIsEmpty())
            {
                TraceLoggingWrite(
                    MidiKSAggregateTransportTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_VERBOSE,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Worker: Initial endpoint creation completed. Taking a nap", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingBool(m_watcherStopped.is_signaled(), "watcher stopped"),
                    TraceLoggingUInt32(GetWatcherStatusValue(m_watcher), "watcher status"),
                    TraceLoggingUInt32(static_cast<uint32_t>(m_activatedEndpointDefinitions.size()), "activated endpoint count"),
                    TraceLoggingUInt32(static_cast<uint32_t>(InterfaceChangeQueueDepth()), "queue depth")
                );

                m_endpointCreationThreadWakeup.wait(KSA_EMPTY_PENDING_ENDPOINT_QUEUE_WAIT_MS);
            }
        }
        else  // queue is not empty
        {
            uint32_t countEndpointsCreated{ 0 };

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Worker: Processing queue", MIDI_TRACE_EVENT_MESSAGE_FIELD)
            );

            // the wakeup happens right after changes are made to
            // an endpoint. If we don't wait this long, nothing will be ready
            if (m_endpointCreationThreadWakeup.is_signaled() && !token.stop_requested())
            {
                Sleep(m_individualInterfaceEnumTimeoutMilliseconds);
                m_endpointCreationThreadWakeup.ResetEvent();

                // the debounce sleep above must not delay removals, and resetting the shared
                // wakeup can drop a queue signal, so re-drain before continuing
                DrainInterfaceChangeQueue(token);
            }


            // see if there are any endpoints that are ready to be created

            {
                auto epIterator = m_pendingEndpointDefinitions.begin();
                while (epIterator != m_pendingEndpointDefinitions.end() && !token.stop_requested())
                {
                    // create any endpoints which haven't been updated in the allowable window
                    // we use the MIDI timestamp as a convenient QPC stand-in here.
                    if (!(*epIterator)->LockedForUpdating && internal::GetCurrentMidiTimestamp() - (*epIterator)->LastUpdatedTimestamp >= m_individualInterfaceEnumTimeoutTicks)
                    {
                        TraceLoggingWrite(
                            MidiKSAggregateTransportTelemetryProvider::Provider(),
                            MIDI_TRACE_EVENT_VERBOSE,
                            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                            TraceLoggingPointer(this, "this"),
                            TraceLoggingWideString(L"Worker: Endpoint ready to be created. Acquiring lock", MIDI_TRACE_EVENT_MESSAGE_FIELD)
                        );

                        auto lock = m_pendingEndpointDefinitionsLock.lock();

                        // create the endpoint
                        LOG_IF_FAILED(DeviceCreateMidiUmpEndpoint(*epIterator));
                        countEndpointsCreated++;

                        epIterator = m_pendingEndpointDefinitions.erase(epIterator);

                        TraceLoggingWrite(
                            MidiKSAggregateTransportTelemetryProvider::Provider(),
                            MIDI_TRACE_EVENT_VERBOSE,
                            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                            TraceLoggingPointer(this, "this"),
                            TraceLoggingWideString(L"Worker: Endpoint created", MIDI_TRACE_EVENT_MESSAGE_FIELD)
                        );

                        // Endpoint activation takes seconds. Go back to the top of the outer loop so the
                        // interface change queue and watcher health get serviced between each one, and so
                        // we never hold an iterator into the pending list across a call that can append to it.
                        break;
                    }
                    else
                    {
                        ++epIterator;
                    }
                }

                if (countEndpointsCreated == 0)
                {
                    TraceLoggingWrite(
                        MidiKSAggregateTransportTelemetryProvider::Provider(),
                        MIDI_TRACE_EVENT_VERBOSE,
                        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                        TraceLoggingPointer(this, "this"),
                        TraceLoggingWideString(L"Worker: No endpoints created", MIDI_TRACE_EVENT_MESSAGE_FIELD)
                    );
                }

            }
        }

        // no pending endpoints. If initial enumeration has completed, 
        // signal that we're done as well
        if (m_EnumerationCompleted.is_signaled() && m_pendingEndpointDefinitions.empty())
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Worker: Initial enumeration and endpoint creation complete. Signaling end of initial endpoint creation.", MIDI_TRACE_EVENT_MESSAGE_FIELD)
            );

            m_initialEndpointCreationCompleted.SetEvent();
        }
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Worker: Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );


}

_Use_decl_annotations_
bool CMidi2KSAggregateMidiEndpointManager3::ActiveKSAEndpointForDeviceExists(
    _In_ std::wstring parentDeviceInstanceId)
{
    auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parentDeviceInstanceId.c_str());

    for (auto const& entry : m_activatedEndpointDefinitions) 
    {
        if (internal::NormalizeDeviceInstanceIdWStringCopy(entry.second->ParentDeviceInstanceId) == cleanParentDeviceInstanceId)
        {
            return true;
        }
    }

    return false;
}

_Use_decl_annotations_
bool CMidi2KSAggregateMidiEndpointManager3::ShouldSkipOpeningKsPin(KsHandleWrapper& deviceHandleWrapper, UINT pinIndex)
{
    std::unique_ptr<KSMULTIPLE_ITEM> dataRanges;
    ULONG dataRangesSize{ 0 };

    // skip this pin if for some reason data ranges aren't valid
    if (FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
        return RetrieveDataRanges(h, pinIndex, (PKSMULTIPLE_ITEM*)&dataRanges, &dataRangesSize);
        })))
    {
        return true;
    }

    // Skip this pin if it supports cyclic ump, or if it doesn't support bytestream
    if (SUCCEEDED(DataRangeSupportsTransport(dataRanges.get(), MidiTransport_CyclicUMP)) ||
        FAILED(DataRangeSupportsTransport(dataRanges.get(), MidiTransport_StandardByteStream)))
    {
        return true;
    }

    return false;
}



_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::GetMidi1FilterPins(
    DeviceInformation filterDevice,
    std::vector<std::shared_ptr<KsAggregateEndpointMidiPinDefinition3>>& pinListToAddTo,
    uint32_t& countMidiSourcePinsAdded,
    uint32_t& countMidiDestinationPinsAdded,
    KSCOMPONENTID& ksComponentId,
    DWORD& ksComponentIdSize
    )
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id")
    );

    // Wrapper opens the handle internally.
    KsHandleWrapper deviceHandleWrapper(filterDevice.Id().c_str());
    RETURN_IF_FAILED(deviceHandleWrapper.Open());

    countMidiSourcePinsAdded = 0;
    countMidiDestinationPinsAdded = 0;

    // Driver-supplied name. This is needed for WinMM backwards compatibility
    std::wstring driverSuppliedName{};

    // Using lamba function to prevent handle from dissapearing when being used. 
    // we don't log the HRESULT because this is not critical and will often fail,
    // adding unnecessary noise to the error logs
    deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
        return GetKSDriverSuppliedName(h, driverSuppliedName, ksComponentId, ksComponentIdSize);
        });

    // =============================================================================================
    // Go through all the enumerated pins, looking for a MIDI 1.0 pin

    // enumerate all the pins for this filter
    ULONG cPins{ 0 };

    RETURN_IF_FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
        return PinPropertySimple(h, 0, KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, &cPins, sizeof(cPins));
        }));

    ULONG midiInputPinIndexForThisFilter{ 0 };
    ULONG midiOutputPinIndexForThisFilter{ 0 };

    // process the pins for this filter. Not all will be MIDI pins
    for (UINT pinIndex = 0; pinIndex < cPins; pinIndex++)
    {
        // Check the communication capabilities of the pin so we can fail fast
        KSPIN_COMMUNICATION communication = (KSPIN_COMMUNICATION)0;

        RETURN_IF_FAILED(deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
            return PinPropertySimple(h, pinIndex, KSPROPSETID_Pin, KSPROPERTY_PIN_COMMUNICATION, &communication, sizeof(KSPIN_COMMUNICATION));
            }));

        // The external connector pin representing the physical connection
        // has KSPIN_COMMUNICATION_NONE. We can only create on software IO pins which
        // have a valid communication. Skip connector pins.
        if (communication == KSPIN_COMMUNICATION_NONE)
        {
            continue;
        }

        if (ShouldSkipOpeningKsPin(deviceHandleWrapper, pinIndex))
        {
            continue;
        }

        // Duplicate the handle to safely pass it to another component or store it.
        wil::unique_handle handleDupe(deviceHandleWrapper.GetHandle());
        RETURN_IF_NULL_ALLOC(handleDupe);

        KsHandleWrapper pinHandleWrapper(
            filterDevice.Id().c_str(), pinIndex, MidiTransport_StandardByteStream, handleDupe.get());

        if (SUCCEEDED(pinHandleWrapper.Open()))
        {
            auto pinDefinition = std::make_shared<KsAggregateEndpointMidiPinDefinition3>();
            RETURN_HR_IF_NULL(E_POINTER, pinDefinition);

            //pinDefinition.KSDriverSuppliedName = driverSuppliedName;
            pinDefinition->PinNumber = pinIndex;
            pinDefinition->FilterDeviceId = std::wstring{ filterDevice.Id() };
            pinDefinition->FilterName = std::wstring{ filterDevice.Name() };

            // find the name of the pin (supplied by iJack, and if not available, generated by the stack)
            std::wstring pinName{ };

            HRESULT pinNameHr = deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
                return GetPinName(h, pinIndex, pinName);
                });

            if (SUCCEEDED(pinNameHr))
            {
                pinDefinition->PinName = pinName;
            }

            // get the data flow so we know if this is a MIDI Input or a MIDI Output
            KSPIN_DATAFLOW dataFlow = (KSPIN_DATAFLOW)0;

            HRESULT dataFlowHr = deviceHandleWrapper.Execute([&](HANDLE h) -> HRESULT {
                return GetPinDataFlow(h, pinIndex, dataFlow);
                });



            pinDefinition->DriverSuppliedName = driverSuppliedName;


            if (SUCCEEDED(dataFlowHr))
            {
                if (dataFlow == KSPIN_DATAFLOW_IN)
                {
                    // MIDI Out (input to device)
                    pinDefinition->PinDataFlow = MidiFlow::MidiFlowIn;
                    pinDefinition->DataFlowFromUserPerspective = MidiFlow::MidiFlowOut;    // opposite
                    pinDefinition->PortIndexWithinThisFilterAndDirection = static_cast<uint8_t>(midiOutputPinIndexForThisFilter);

                    midiOutputPinIndexForThisFilter++;

                    countMidiDestinationPinsAdded++;
                }
                else if (dataFlow == KSPIN_DATAFLOW_OUT)
                {
                    // MIDI In (output from device)
                    pinDefinition->PinDataFlow = MidiFlow::MidiFlowOut;
                    pinDefinition->DataFlowFromUserPerspective = MidiFlow::MidiFlowIn;     // opposite
                    pinDefinition->PortIndexWithinThisFilterAndDirection = static_cast<uint8_t>(midiInputPinIndexForThisFilter);

                    midiInputPinIndexForThisFilter++;

                    countMidiSourcePinsAdded++;
                }

                pinListToAddTo.push_back(pinDefinition);
            }
            else
            {
                // this is a failure condition. Move on to next pin
                LOG_IF_FAILED(dataFlowHr);
                continue;
            }
        }
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Completed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
        TraceLoggingUInt32(countMidiDestinationPinsAdded, "count destination pins added"),
        TraceLoggingUInt32(countMidiSourcePinsAdded, "count source pins added"),
        TraceLoggingUInt32(static_cast<uint32_t>(pinListToAddTo.size()), "Total size of pin list including new pins.")
    );


    return S_OK;
}

#define MAX_GROUPS 16

_Use_decl_annotations_
HRESULT 
CMidi2KSAggregateMidiEndpointManager3::UpdateNewPinDefinitions(
    std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition,
    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDevice)
{
    RETURN_HR_IF_NULL(E_INVALIDARG, endpointDefinition);
    RETURN_HR_IF_NULL(E_INVALIDARG, parentDevice);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDefinition->EndpointDeviceInstanceId.c_str(), "device instance id"),
        TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "endpoint name"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointDefinition->MidiSourcePins.size()), "Count source pins"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointDefinition->MidiDestinationPins.size()), "Count destination pins")
    );

    bool sourceGroupsUsed[MAX_GROUPS];
    bool destinationGroupsUsed[MAX_GROUPS];

    std::fill_n(sourceGroupsUsed, ARRAYSIZE(sourceGroupsUsed), false);
    std::fill_n(destinationGroupsUsed, ARRAYSIZE(destinationGroupsUsed), false);

    // figure out what's already been used

    for (auto const& pin: endpointDefinition->MidiSourcePins)
    {
        if (!pin->NeedsGroupIndexAssigned)
        {
            RETURN_HR_IF(E_UNEXPECTED, pin->GroupIndex >= ARRAYSIZE(sourceGroupsUsed));
            sourceGroupsUsed[pin->GroupIndex] = true;
        }
    }

    for (auto const& pin : endpointDefinition->MidiDestinationPins)
    {
        if (!pin->NeedsGroupIndexAssigned)
        {
            RETURN_HR_IF(E_UNEXPECTED, pin->GroupIndex >= ARRAYSIZE(destinationGroupsUsed));
            destinationGroupsUsed[pin->GroupIndex] = true;
        }
    }

    // At this point, we need to have *all* the pins for the endpoint, not just this filter
    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        endpointDefinition->EndpointNameTable.ResetPortInputs();
    }

    for (auto& pinDefinition : endpointDefinition->GetAllPins())
    {
        if (pinDefinition->NeedsGroupIndexAssigned)
        {
            for (uint8_t groupIndex = 0; groupIndex < MAX_GROUPS; groupIndex++)
            {
                if (pinDefinition->DataFlowFromUserPerspective == MidiFlow::MidiFlowIn)
                {
                    if (!sourceGroupsUsed[groupIndex])
                    {
                        pinDefinition->GroupIndex = groupIndex;
                        pinDefinition->NeedsGroupIndexAssigned = false;

                        sourceGroupsUsed[groupIndex] = true;
                        break;
                    }
                }
                else
                {
                    if (!destinationGroupsUsed[groupIndex])
                    {
                        pinDefinition->GroupIndex = groupIndex;
                        pinDefinition->NeedsGroupIndexAssigned = false;

                        destinationGroupsUsed[groupIndex] = true;
                        break;
                    }
                }
            }

        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Assigned Group Index to pin", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt8(pinDefinition->GroupIndex, "group index"),
            TraceLoggingWideString(pinDefinition->DataFlowFromUserPerspective ==
                MidiFlow::MidiFlowOut ? L"MidiFlowOut" : L"MidiFlowIn", "data flow from user's perspective")
        );

        // guard against errors resulting in invalid group indexes
        RETURN_HR_IF(E_UNEXPECTED, !IS_VALID_GROUP_INDEX(pinDefinition->GroupIndex));


        std::wstring customName = L"";  // This is blank here. It gets folded in later during endpoint creation/update

        std::wstring pinName;
        std::wstring driverSuppliedName;
        std::wstring filterName;

        // we need to ensure we supply unique names for the MIDI 1.0 ports
        if (parentDevice->IndexOfDevicesWithThisSameName > 0)
        {
            // WinMM used "2- Name". The form with spaces around the hyphen was never what it
            // produced, so an app matching on a stored name did not recognize it.
            auto markName = [&](std::wstring const& name) -> std::wstring
                {
                    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                    {
                        return WindowsMidiServicesNamingLib::ApplyLegacyDuplicateDeviceMarker(
                            name, parentDevice->IndexOfDevicesWithThisSameName + 1);
                    }

                    return std::format(L"{1} - {0}", name, parentDevice->IndexOfDevicesWithThisSameName + 1);
                };

            if (!pinDefinition->DriverSuppliedName.empty())
            {
                if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                {
                    driverSuppliedName = markName(pinDefinition->DriverSuppliedName);
                }
                else
                {
                    driverSuppliedName = std::format(L"{1} - {0}", pinDefinition->DriverSuppliedName, parentDevice->IndexOfDevicesWithThisSameName + 1);
                }
            }

            if (!pinDefinition->FilterName.empty())
            {
                if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                {
                    filterName = markName(pinDefinition->FilterName);
                }
                else
                {
                    filterName = std::format(L"{1} - {0}", pinDefinition->FilterName, parentDevice->IndexOfDevicesWithThisSameName + 1);
                }
            }

            // feels dirty putting this logic in here, but have to be able to
            // differentiate these names, and changing the name table logic
            // right now would require a huge amount of work to comply with CFR
            if (!pinDefinition->PinName.empty() && pinDefinition->PinName != L"MIDI")
            {
                if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
                {
                    pinName = markName(pinDefinition->PinName);
                }
                else
                {
                    pinName = std::format(L"{1} - {0}", pinDefinition->PinName, parentDevice->IndexOfDevicesWithThisSameName + 1);
                }
            }
        }
        else
        {
            driverSuppliedName = pinDefinition->DriverSuppliedName;
            filterName = pinDefinition->FilterName;
            pinName = pinDefinition->PinName;
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Setting names", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt8(pinDefinition->GroupIndex, "group index"),
            TraceLoggingWideString(pinDefinition->DataFlowFromUserPerspective ==
                MidiFlow::MidiFlowOut ? L"MidiFlowOut" : L"MidiFlowIn", "data flow from user's perspective"),
            TraceLoggingWideString(driverSuppliedName.c_str(), "driver supplied name"),
            TraceLoggingWideString(filterName.c_str(), "filter name"),
            TraceLoggingWideString(pinName.c_str(), "pin name")
            );


        //if (endpointDefinition->EndpointIndexForThisParentDevice > 0)
        //{
        //    

        //    std::wstring nameWithEndpointIndex = ;
        //}

        // Build the name table entry for this individual pin
        endpointDefinition->EndpointNameTable.PopulateEntryForMidi1DeviceUsingMidi1Driver(
            pinDefinition->GroupIndex,
            pinDefinition->DataFlowFromUserPerspective,
            customName,
            driverSuppliedName,
            filterName,
            pinName,
            pinDefinition->PortIndexWithinThisFilterAndDirection
        );

        if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
        {
            // The names above may carry the legacy "2 - " duplicate marker, which the new style
            // puts on the endpoint name instead, so record what the device actually reported.
            endpointDefinition->EndpointNameTable.RecordPortInput(
                pinDefinition->GroupIndex,
                pinDefinition->DataFlowFromUserPerspective,
                pinDefinition->PinName,
                pinDefinition->DriverSuppliedName,
                pinDefinition->FilterName);
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Name table updated", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );
    }

    if (Feature_Servicing_MIDI2PortNamingRework::IsEnabled())
    {
        // MediaCategories is a per-model registry location, so its value only identifies a port
        // when the device gave its filters separate entries.
        std::vector<std::wstring> seenFilterIds{ };
        std::vector<std::wstring> registryNamesPerFilter{ };

        for (auto const& pinDefinition : endpointDefinition->GetAllPins())
        {
            if (pinDefinition == nullptr) continue;

            if (std::find(seenFilterIds.begin(), seenFilterIds.end(), pinDefinition->FilterDeviceId) == seenFilterIds.end())
            {
                seenFilterIds.push_back(pinDefinition->FilterDeviceId);
                registryNamesPerFilter.push_back(pinDefinition->DriverSuppliedName);
            }
        }

        bool const registryNamesVaryByFilter =
            !registryNamesPerFilter.empty() &&
            std::any_of(
                registryNamesPerFilter.begin(),
                registryNamesPerFilter.end(),
                [&registryNamesPerFilter](std::wstring const& name) { return name != registryNamesPerFilter.front(); });

        bool const driverRegistryNamesArePerFilter = seenFilterIds.size() > 1 && registryNamesVaryByFilter;

        // A driver which describes every one of its devices identically leaves the model name only
        // in the port names. Done before the rebuild, because the ports compose from this name.
        std::vector<WindowsMidiServicesNamingLib::Midi1PortNameInput> portInputs{ };

        for (auto const& pinDefinition : endpointDefinition->GetAllPins())
        {
            if (pinDefinition == nullptr) continue;

            WindowsMidiServicesNamingLib::Midi1PortNameInput input{ };
            input.GroupIndex = pinDefinition->GroupIndex;
            input.DataFlowFromUserPerspective = pinDefinition->DataFlowFromUserPerspective;
            input.PinName = pinDefinition->PinName;
            input.DriverRegistryName = pinDefinition->DriverSuppliedName;
            input.FilterName = pinDefinition->FilterName;

            portInputs.push_back(input);
        }

        auto const recoveredName = WindowsMidiServicesNamingLib::RecoverModelNameFromPortNames(
            endpointDefinition->EndpointName,
            driverRegistryNamesArePerFilter,
            portInputs);

        if (recoveredName != endpointDefinition->EndpointName)
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Recovered a model name from the port names", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "previous endpoint name"),
                TraceLoggingWideString(recoveredName.c_str(), "recovered endpoint name")
            );

            endpointDefinition->EndpointName = recoveredName;
        }

        LOG_IF_FAILED(endpointDefinition->EndpointNameTable.RebuildNewStyleNames(
            endpointDefinition->EndpointName,
            driverRegistryNamesArePerFilter));

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Rebuilt new style port names", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(endpointDefinition->EndpointName.c_str(), "endpoint name"),
            TraceLoggingUInt32(static_cast<uint32_t>(seenFilterIds.size()), "filter count"),
            TraceLoggingBool(driverRegistryNamesArePerFilter, "registry names are per filter"),
            TraceLoggingUInt32(endpointDefinition->EndpointNameTable.NameSourceFlags(), "name source flags")
        );
    }

    return S_OK;
}


// TODO: Potential problem with this code:
// Because it's just using pin counts, after some add/removes
// the group indexes could change. Is that ok? Seems not.
// need to see what impact that will have on enumerated MIDI ports

//bool EndpointHasRoomForMoreNewPins(
//    _In_ std::shared_ptr<KsAggregateEndpointDefinition3> endpoint,
//    _In_ uint32_t countNewSourcePins,
//    _In_ uint32_t countNewDestinationPins)
//{
//    if (endpoint == nullptr) return false;
//
//
//    uint32_t countFoundSourcePins{ 0 };
//    uint32_t countFoundDestinationPins{ 0 };
//
//    // count the source and destination pins
//
//    for (auto const& pin : endpoint->MidiPins)
//    {
//        if (pin->DataFlowFromUserPerspective == MidiFlow::MidiFlowIn)
//        {
//            countFoundSourcePins++;
//        }
//        else
//        {
//            countFoundDestinationPins++;
//        }
//    }
//
//    if ((countFoundSourcePins + countNewSourcePins <= 16) &&
//        (countFoundDestinationPins + countNewDestinationPins <= 16))
//    {
//        return true;
//    }
//
//    return false;
//
//}

_Use_decl_annotations_
bool CMidi2KSAggregateMidiEndpointManager3::AddPinToEndpoint(
    std::shared_ptr<KsAggregateEndpointDefinition3> endpoint,
    std::shared_ptr<KsAggregateEndpointMidiPinDefinition3> pin
)
{
    if (endpoint == nullptr) return false;
    if (pin == nullptr) return false;

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpoint->EndpointDeviceId.c_str(), "endpoint device id")
    );

    // a replayed interface arrival must not append a pin the endpoint already has
    auto const alreadyPresent = [&pin](auto const& existing)
        {
            return existing->PinNumber == pin->PinNumber &&
                internal::NormalizeDeviceInstanceIdWStringCopy(existing->FilterDeviceId) ==
                internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId);
        };

    if (pin->DataFlowFromUserPerspective == MidiFlow::MidiFlowOut)
    {
        if (std::any_of(endpoint->MidiDestinationPins.begin(), endpoint->MidiDestinationPins.end(), alreadyPresent))
        {
            return false;
        }

        if (endpoint->MidiDestinationPins.size() < 16)
        {
            endpoint->MidiDestinationPins.push_back(pin);
            return true;
        }
        else
        {
            return false;
        }
    }

    if (pin->DataFlowFromUserPerspective == MidiFlow::MidiFlowIn)
    {
        if (std::any_of(endpoint->MidiSourcePins.begin(), endpoint->MidiSourcePins.end(), alreadyPresent))
        {
            return false;
        }

        if (endpoint->MidiSourcePins.size() < 16)
        {
            endpoint->MidiSourcePins.push_back(pin);
            return true;
        }
        else
        {
            return false;
        }
    }

    return false;
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::OnFilterDeviceInterfaceAdded(
    DeviceWatcher /* watcher */,
    DeviceInformation filterDevice
)
{
    QueueInterfaceChange({ KsaInterfaceChangeType3::Added, filterDevice, nullptr });
    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::ProcessFilterDeviceInterfaceAdded(
    DeviceInformation filterDevice
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDevice.Id().c_str(), "added interface")
    );

    std::wstring transportCode(TRANSPORT_CODE);

    // Wrapper opens the handle internally.
    KsHandleWrapper deviceHandleWrapper(filterDevice.Id().c_str());
    RETURN_IF_FAILED(deviceHandleWrapper.Open());

    // get all the MIDI 1 pins. These are only partially processed because some things
    // like group index and naming require the full context of all filters/pins on the
    // parent device. We want to get these before we try creating parents or endpoints
    std::vector<std::shared_ptr<KsAggregateEndpointMidiPinDefinition3>> pinList{ };
    uint32_t countEnumeratedMidiSourcePins{ 0 };
    uint32_t countEnumeratedMidiDestinationPins{ 0 };
    KSCOMPONENTID ksComponentId {0};
    DWORD ksComponentIdSize {0};
    RETURN_IF_FAILED(GetMidi1FilterPins(filterDevice, pinList, countEnumeratedMidiSourcePins, countEnumeratedMidiDestinationPins, ksComponentId, ksComponentIdSize));

    if (pinList.empty())
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No MIDI 1.0 pins for this filter device", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id")
        );

        return S_OK;
    }

    // put the thread worker back to sleep
//    m_endpointCreationThreadWakeup.ResetEvent();

    // We have MIDI 1.0 pins to process, so we'll need to find or create a parent device
    // and also find or create an endpoint under that parent, which has sufficient room
    // for these pins.

    // ===================================================================
    // Find or create a parent device definition

    auto parentInstanceId = internal::SafeGetSwdPropertyFromDeviceInformation<winrt::hstring>(L"System.Devices.DeviceInstanceId", filterDevice, L"");
    RETURN_HR_IF(E_FAIL, parentInstanceId.empty());

    std::shared_ptr<KsAggregateParentDeviceDefinition3> parentDeviceDefinition{ nullptr };

    RETURN_IF_FAILED(FindOrCreateParentDeviceDefinitionForFilterDevice(
        filterDevice,
        parentDeviceDefinition
    ));

    bool newPendingEndpointsCreated{ false };
    bool existingPendingEndpointUpdated{ false };


    {
    // we lock up front to help ensure we're processing these serially
    auto pendingLock = m_pendingEndpointDefinitionsLock.lock();
    auto activatedLock = m_activatedEndpointDefinitionsLock.lock();

    // A single endpoint can have multiple filters
    // A single filter can be in multiple endpoints
    // You can open filters multiple times, but you cannot have a pin open in more than one place
    // KS devices cannot add new pins on an existing filter

    while (!pinList.empty())
    {
        bool foundExistingEndpoint{ false };

        std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>> foundEndpoints{};

        // do we already have one or more pending endpoints for this?
        if (SUCCEEDED(FindAllPendingEndpointDefinitionsForParentDevice(parentInstanceId.c_str(), foundEndpoints)))
        {
            std::shared_ptr<KsAggregateEndpointDefinition3> existingPendingEndpointDefinition{ nullptr };

            if (!foundEndpoints.empty())
            {
                // find an endpoint with room for another interface with pins.
                // We're going by the pin counts returned when we enumerated 
                // all pins for this interface

                // check the latest endpoint first
                for (auto r = foundEndpoints.rbegin(); r != foundEndpoints.rend() && !pinList.empty(); ++r)
                {
                    bool tryNextEndpoint{ false };

                    existingPendingEndpointDefinition = *r;

                    existingPendingEndpointDefinition->LockedForUpdating = true;

                    while (!pinList.empty() && !tryNextEndpoint)
                    {
                        auto pin = *pinList.begin();
                        bool pinAdded = AddPinToEndpoint(existingPendingEndpointDefinition, pin);

                        // we'll break on any pin add failure, even though this could
                        // mean that an imbalance in in/out pins

                        if (pinAdded)
                        {
                            existingPendingEndpointDefinition->LastUpdatedTimestamp = internal::GetCurrentMidiTimestamp();

                            TraceLoggingWrite(
                                MidiKSAggregateTransportTelemetryProvider::Provider(),
                                MIDI_TRACE_EVENT_INFO,
                                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                                TraceLoggingPointer(this, "this"),
                                TraceLoggingWideString(L"Added pin", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
                                TraceLoggingUInt32(pin->PinNumber, "pin number")
                            );

                            foundExistingEndpoint = true;

                            pinList.erase(pinList.begin());

                            existingPendingEndpointUpdated = true;
                        }
                        else
                        {
                            tryNextEndpoint = true;
                        }
                    }

                    existingPendingEndpointDefinition->LockedForUpdating = false;
                }
            }

        }
        else if (ActiveKSAEndpointForDeviceExists(parentInstanceId.c_str()))
        {
            std::shared_ptr<KsAggregateEndpointDefinition3> existingActivatedEndpointDefinition{ nullptr };

            foundEndpoints.clear();

            // A watcher restart replays Added for every interface already known to us. Without this
            // check those replays append duplicate pins and trigger a full SWD update per filter,
            // which takes seconds each and starves the queue.
            if (SUCCEEDED(FindAllActivatedEndpointDefinitionsForParentDevice(parentInstanceId.c_str(), foundEndpoints)))
            {
                for (auto const& endpoint : foundEndpoints)
                {
                    if (ActivatedEndpointContainsPinsForFilter(filterDevice.Id().c_str(), endpoint))
                    {
                        TraceLoggingWrite(
                            MidiKSAggregateTransportTelemetryProvider::Provider(),
                            MIDI_TRACE_EVENT_INFO,
                            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                            TraceLoggingPointer(this, "this"),
                            TraceLoggingWideString(L"Exit. Filter already present in an activated endpoint. Nothing to do.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                            TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
                            TraceLoggingWideString(endpoint->EndpointDeviceInstanceId.c_str(), "endpoint device instance id")
                        );

                        return S_OK;
                    }
                }
            }

            // check to see if we already have any activated endpoints for this device

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"KSA endpoint for this filter already activated. Updating it.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
                TraceLoggingWideString(parentInstanceId.c_str(), "parent instance id")
            );

            if (!foundEndpoints.empty())
            {
                // find an endpoint with room for another interface with pins.
                // We're going by the pin counts returned when we enumerated 
                // all pins for this interface

                // check the latest endpoint first
                for (auto r = foundEndpoints.rbegin(); r != foundEndpoints.rend() && !pinList.empty(); ++r)
                {
                    bool activatedEndpointUpdated{ false };
                    bool tryNextEndpoint{ false };

                    existingActivatedEndpointDefinition = *r;

                    while (!pinList.empty() && !tryNextEndpoint)
                    {

                        auto pin = *pinList.begin();
                        bool pinAdded = AddPinToEndpoint(existingActivatedEndpointDefinition, pin);

                        // we'll break on any pin add failure, even though this could
                        // mean that an imbalance in in/out pins

                        if (pinAdded)
                        {
                            TraceLoggingWrite(
                                MidiKSAggregateTransportTelemetryProvider::Provider(),
                                MIDI_TRACE_EVENT_INFO,
                                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                                TraceLoggingPointer(this, "this"),
                                TraceLoggingWideString(L"Added pin", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
                                TraceLoggingUInt32(pin->PinNumber, "pin number")
                            );

                            foundExistingEndpoint = true;

                            pinList.erase(pinList.begin());

                            activatedEndpointUpdated = true;
                        }
                        else
                        {
                            tryNextEndpoint = true;
                        }
                    }

                    if (activatedEndpointUpdated && existingActivatedEndpointDefinition != nullptr)
                    {
                        RETURN_IF_FAILED(UpdateNewPinDefinitions(existingActivatedEndpointDefinition, parentDeviceDefinition));
                        RETURN_IF_FAILED(DeviceUpdateExistingMidiUmpEndpointWithFilterChanges(existingActivatedEndpointDefinition));
                    }
                }
            }
        }
        else
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Endpoint for this device does not already exist. Proceed to creating new one.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
                TraceLoggingWideString(parentInstanceId.c_str(), "parent instance id")
            );
        }


        if (!foundExistingEndpoint)
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Creating new endpoint.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDevice.Id().c_str(), "filter device id"),
                TraceLoggingWideString(parentInstanceId.c_str(), "parent instance id")
            );

            // ===================================================================
            // Create new pending endpoint

            std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition{ nullptr };

            RETURN_IF_FAILED(CreatePendingEndpointDefinitionForFilterDevice(filterDevice, endpointDefinition));
            RETURN_HR_IF_NULL(E_POINTER, endpointDefinition);

            if (ksComponentIdSize > 0)
            {
                memcpy(&endpointDefinition->KsComponentId, &ksComponentId, ksComponentIdSize);
                endpointDefinition->KsComponentIdSize = ksComponentIdSize;
            }

            endpointDefinition->LockedForUpdating = true;

            // add our new pins
            bool endpointFull{ false };
            while (!pinList.empty() && !endpointFull)
            {
                auto pin = *pinList.begin();
                bool pinAdded = AddPinToEndpoint(endpointDefinition, pin);

                // we'll break on any pin add failure, even though this could
                // mean that an imbalance in in/out pins

                if (pinAdded)
                {
                    endpointDefinition->LastUpdatedTimestamp = internal::GetCurrentMidiTimestamp();

                    pinList.erase(pinList.begin());
                }
                else
                {
                    endpointFull = true;
                }
            }

            endpointDefinition->LockedForUpdating = false;

    //        RETURN_IF_FAILED(UpdateNewPinDefinitions(filterDevice.Id().c_str(), endpointDefinition, parentDeviceDefinition));

            newPendingEndpointsCreated = true;
        }
    }
    }   // release the locks

    if (newPendingEndpointsCreated || existingPendingEndpointUpdated)
    {
        // we have endpoint definitions
        m_endpointCreationThreadWakeup.SetEvent();
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDevice.Id().c_str(), "added interface"),
        TraceLoggingBool(newPendingEndpointsCreated, "new pending endpoints created"),
        TraceLoggingBool(existingPendingEndpointUpdated, "existing pending endpoint updated"),
        TraceLoggingUInt32(static_cast<uint32_t>(m_pendingEndpointDefinitions.size()), "pending endpoint count")
    );

    return S_OK;
}


_Use_decl_annotations_
bool
CMidi2KSAggregateMidiEndpointManager3::ActivatedEndpointContainsPinsForFilter(
    std::wstring filterDeviceId,
    std::shared_ptr<KsAggregateEndpointDefinition3> endpoint
)
{
    auto cleanedFilterDeviceId = internal::NormalizeDeviceInstanceIdWStringCopy(filterDeviceId);

    auto sourcesIt = std::find_if(endpoint->MidiSourcePins.begin(), endpoint->MidiSourcePins.end(), [&cleanedFilterDeviceId](auto const pin){ return internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId) == cleanedFilterDeviceId; });
    if (sourcesIt != endpoint->MidiSourcePins.end()) return true;

    auto destinationsIt = std::find_if(endpoint->MidiDestinationPins.begin(), endpoint->MidiDestinationPins.end(), [&cleanedFilterDeviceId](auto const pin) { return internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId) == cleanedFilterDeviceId; });
    if (destinationsIt != endpoint->MidiDestinationPins.end()) return true;

    return false;
}



_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::FindParentDeviceForActivatedFilter(
    std::wstring filterDeviceId,
    std::shared_ptr<KsAggregateParentDeviceDefinition3>& parent
)
{
    for (auto& epIt : m_activatedEndpointDefinitions)
    {
        auto endpoint = epIt.second;

        if (ActivatedEndpointContainsPinsForFilter(filterDeviceId, endpoint))
        {
            auto parentIterator = m_allParentDeviceDefinitions.find(endpoint->ParentDeviceInstanceId);

            if (parentIterator != m_allParentDeviceDefinitions.end())
            {
                parent = parentIterator->second;
                return S_OK;
            }
            else
            {
                return E_NOTFOUND;
            }
        }
    }

    return E_NOTFOUND;
}




_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::OnFilterDeviceInterfaceRemoved(
    DeviceWatcher watcher,
    DeviceInformationUpdate deviceInterfaceUpdate
)
{
    UNREFERENCED_PARAMETER(watcher);

    QueueInterfaceChange({ KsaInterfaceChangeType3::Removed, nullptr, deviceInterfaceUpdate });
    return S_OK;
}

// BEGIN removal of Feature_Servicing_MIDI2SystemPowerEvents
_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::ProcessFilterDeviceInterfaceRemoved(
    DeviceInformationUpdate deviceInterfaceUpdate
)
{
    // TODO: This only handles a single endpoint with the filter
    // Logic needs to be rewritten to remove pins from potentially multiple endpoints


    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceInterfaceUpdate.Id().c_str(), "removed interface")
    );

    std::wstring removedFilterDeviceId{ internal::NormalizeDeviceInstanceIdWStringCopy(deviceInterfaceUpdate.Id().c_str()) };

    auto activatedLock = m_activatedEndpointDefinitionsLock.lock();

    // remove all pins for this filter

    // get the parent device and see if it's still present. If not, then skip all the filter work and just remove the device

    std::shared_ptr<KsAggregateParentDeviceDefinition3> parent;
    if (SUCCEEDED(FindParentDeviceForActivatedFilter(deviceInterfaceUpdate.Id().c_str(), parent)))
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Found parent device in internal collection", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(deviceInterfaceUpdate.Id().c_str(), "removed interface")
        );

        const winrt::hstring devicePresentProperty = L"System.Devices.Present";

        auto additionalProperties = winrt::single_threaded_vector<winrt::hstring>();
        additionalProperties.Append(devicePresentProperty);

        // look up the parent device and see if it's still present. If not, remove all endpoints and pins for this parent
        // this prevents MIDI 1 port churn when removing interfaces one at a time.
        auto parentDevice = DeviceInformation::CreateFromIdAsync(
            parent->DeviceInstanceId.c_str(), 
            additionalProperties,
            DeviceInformationKind::Device
        ).get();

        if (parentDevice == nullptr || !internal::SafeGetSwdPropertyFromDeviceInformation<bool>(devicePresentProperty, parentDevice, false))
        {
            // device does not appear to be present. Remove all instances
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Parent device does not appear to be present. Removing parent.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(deviceInterfaceUpdate.Id().c_str(), "removed interface")
            );

            // remove the parent device
            {
                auto parentLock = m_allParentDeviceDefinitionsLock.lock();
                m_allParentDeviceDefinitions.erase(parent->DeviceInstanceId);
            }

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Parent device does not appear to be present. Removing and deactivating all endpoints.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(deviceInterfaceUpdate.Id().c_str(), "removed interface")
            );


            // lock endpoints
            // get all endpoints for the parent id
            // deactivate the endpoints via device manager
            // remove endpoints from list
            // unlock endpoints

            auto const removalStartTicks = internal::GetCurrentMidiTimestamp();
            uint32_t countRemoved{ 0 };
            size_t remainingActivatedCount{ 0 };

            {
                auto endpointsLock = m_activatedEndpointDefinitionsLock.lock();

                auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parent->DeviceInstanceId);

                auto iter = m_activatedEndpointDefinitions.begin();
                while (iter != m_activatedEndpointDefinitions.end())
                {
                    auto ep = iter->second;

                    if (internal::NormalizeDeviceInstanceIdWStringCopy(ep->ParentDeviceInstanceId) == cleanParentDeviceInstanceId)
                    {
                        // if this causes the lock to be held for too long, we'll want to build a removal
                        // list, unlock when it's built, and then call this
                        auto hr = m_midiDeviceManager->RemoveEndpoint(ep->EndpointDeviceInstanceId.c_str());

                        if (SUCCEEDED(hr))
                        {
                            iter = m_activatedEndpointDefinitions.erase(iter);
                            countRemoved++;
                        }
                        else
                        {
                            LOG_IF_FAILED(hr);
                            TraceLoggingWrite(
                                MidiKSAggregateTransportTelemetryProvider::Provider(),
                                MIDI_TRACE_EVENT_ERROR,
                                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                                TraceLoggingPointer(this, "this"),
                                TraceLoggingWideString(L"Unable to remove endpoint (using parent disconnect detection).", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint"),
                                TraceLoggingHResult(hr, "hresult")
                            );

                            ++iter;
                        }
                    }
                    else
                    {
                        ++iter;
                    }
                }

                remainingActivatedCount = m_activatedEndpointDefinitions.size();
            }

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Exit. Removed all endpoints for absent parent.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(removedFilterDeviceId.c_str(), "removed interface"),
                TraceLoggingUInt32(countRemoved, "endpoints removed"),
                TraceLoggingUInt32(ElapsedMillisecondsSince(removalStartTicks), "duration ms"),
                TraceLoggingUInt32(static_cast<uint32_t>(remainingActivatedCount), "activated endpoint count")
            );

            return S_OK;
        }
    }
    else
    {
        // the filter was never part of an activated endpoint, so the pin removal below is a no-op.
        // logged because silence here is otherwise indistinguishable from a hung callback.
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No parent device in internal collection for this filter.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(removedFilterDeviceId.c_str(), "removed interface")
        );
    }

    // if we get to this point, then the parent device was not actually deactivated/removed, and we're removing individual filters.
    // this requires that by the time the filter removal notification comes in, the device is already considered "not present".

    std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>> endpointsToUpdate;
    std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>> endpointsToRemove;

    // TODO: This should also remove from pending endpoints if someone adds and removes immediately


    std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition{ nullptr };

    for (auto& endpointListIterator : m_activatedEndpointDefinitions)
    {
        auto ep = endpointListIterator.second;

        size_t sourcePinOriginalCount{ ep->MidiSourcePins.size() };
        size_t destinationPinOriginalCount{ ep->MidiDestinationPins.size() };

        ep->MidiSourcePins.erase(std::remove_if(
            ep->MidiSourcePins.begin(), 
            ep->MidiSourcePins.end(), 
            [removedFilterDeviceId](const auto& pin) { return internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId) == removedFilterDeviceId; }
        ), ep->MidiSourcePins.end());


        ep->MidiDestinationPins.erase(std::remove_if(
            ep->MidiDestinationPins.begin(),
            ep->MidiDestinationPins.end(),
            [removedFilterDeviceId](const auto& pin) { return internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId) == removedFilterDeviceId; }
        ), ep->MidiDestinationPins.end());


        // Add to update or removal list based on how many pins are left
        if (ep->MidiSourcePins.empty() && ep->MidiDestinationPins.empty())
        {
            endpointsToRemove.push_back(ep);
        }
        else if (ep->MidiSourcePins.size() != sourcePinOriginalCount ||
            ep->MidiDestinationPins.size() != destinationPinOriginalCount)
        {
            endpointsToUpdate.push_back(ep);
        }
    }

    // remove endpoints which no longer have any pins
    for (auto const& ep : endpointsToRemove)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Removing endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint device instance id")
        );

        auto hr = m_midiDeviceManager->DeactivateEndpoint(ep->EndpointDeviceInstanceId.c_str());

        if (SUCCEEDED(hr))
        {
            // must match the normalized form used when inserting, or this silently does nothing
            m_activatedEndpointDefinitions.erase(internal::NormalizeDeviceInstanceIdWStringCopy(ep->EndpointDeviceInstanceId));
        }
        else
        {
            LOG_IF_FAILED(hr);

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Unable to remove endpoint (using list processing).", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint"),
                TraceLoggingHResult(hr, "hresult")
            );
        }

    }

    // update existing definitions
    for (auto const& ep : endpointsToUpdate)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Updating endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint device instance id")
        );

        LOG_IF_FAILED(DeviceUpdateExistingMidiUmpEndpointWithFilterChanges(ep));
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Exit. Removed filter from individual endpoints.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(removedFilterDeviceId.c_str(), "removed interface"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointsToRemove.size()), "endpoints removed"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointsToUpdate.size()), "endpoints updated"),
        TraceLoggingUInt32(static_cast<uint32_t>(m_activatedEndpointDefinitions.size()), "activated endpoint count")
    );

    return S_OK;
}
// END removal of Feature_Servicing_MIDI2SystemPowerEvents



_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::RemoveFilterDeviceInterface(
    std::wstring const& filterDeviceId
)
{
    // TODO: This only handles a single endpoint with the filter
    // Logic needs to be rewritten to remove pins from potentially multiple endpoints


    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(filterDeviceId.c_str(), "removed interface")
    );

    std::wstring removedFilterDeviceId{ internal::NormalizeDeviceInstanceIdWStringCopy(filterDeviceId.c_str()) };

    auto activatedLock = m_activatedEndpointDefinitionsLock.lock();

    // remove all pins for this filter

    // get the parent device and see if it's still present. If not, then skip all the filter work and just remove the device

    std::shared_ptr<KsAggregateParentDeviceDefinition3> parent;
    if (SUCCEEDED(FindParentDeviceForActivatedFilter(filterDeviceId.c_str(), parent)))
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Found parent device in internal collection", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(filterDeviceId.c_str(), "removed interface")
        );

        const winrt::hstring devicePresentProperty = L"System.Devices.Present";

        auto additionalProperties = winrt::single_threaded_vector<winrt::hstring>();
        additionalProperties.Append(devicePresentProperty);

        // look up the parent device and see if it's still present. If not, remove all endpoints and pins for this parent
        // this prevents MIDI 1 port churn when removing interfaces one at a time.
        auto parentDevice = DeviceInformation::CreateFromIdAsync(
            parent->DeviceInstanceId.c_str(), 
            additionalProperties,
            DeviceInformationKind::Device
        ).get();

        if (parentDevice == nullptr || !internal::SafeGetSwdPropertyFromDeviceInformation<bool>(devicePresentProperty, parentDevice, false))
        {
            // device does not appear to be present. Remove all instances
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Parent device does not appear to be present. Removing parent.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDeviceId.c_str(), "removed interface")
            );

            // remove the parent device
            {
                auto parentLock = m_allParentDeviceDefinitionsLock.lock();
                m_allParentDeviceDefinitions.erase(parent->DeviceInstanceId);
            }

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Parent device does not appear to be present. Removing and deactivating all endpoints.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDeviceId.c_str(), "removed interface")
            );


            // lock endpoints
            // get all endpoints for the parent id
            // deactivate the endpoints via device manager
            // remove endpoints from list
            // unlock endpoints

            auto const removalStartTicks = internal::GetCurrentMidiTimestamp();
            uint32_t countRemoved{ 0 };
            size_t remainingActivatedCount{ 0 };

            {
                auto endpointsLock = m_activatedEndpointDefinitionsLock.lock();

                auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdWStringCopy(parent->DeviceInstanceId);

                auto iter = m_activatedEndpointDefinitions.begin();
                while (iter != m_activatedEndpointDefinitions.end())
                {
                    auto ep = iter->second;

                    if (internal::NormalizeDeviceInstanceIdWStringCopy(ep->ParentDeviceInstanceId) == cleanParentDeviceInstanceId)
                    {
                        // if this causes the lock to be held for too long, we'll want to build a removal
                        // list, unlock when it's built, and then call this
                        auto hr = m_midiDeviceManager->RemoveEndpoint(ep->EndpointDeviceInstanceId.c_str());

                        if (SUCCEEDED(hr))
                        {
                            iter = m_activatedEndpointDefinitions.erase(iter);
                            countRemoved++;
                        }
                        else
                        {
                            LOG_IF_FAILED(hr);
                            TraceLoggingWrite(
                                MidiKSAggregateTransportTelemetryProvider::Provider(),
                                MIDI_TRACE_EVENT_ERROR,
                                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                                TraceLoggingPointer(this, "this"),
                                TraceLoggingWideString(L"Unable to remove endpoint (using parent disconnect detection).", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint"),
                                TraceLoggingHResult(hr, "hresult")
                            );

                            ++iter;
                        }
                    }
                    else
                    {
                        ++iter;
                    }
                }

                remainingActivatedCount = m_activatedEndpointDefinitions.size();
            }

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Exit. Removed all endpoints for absent parent.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(removedFilterDeviceId.c_str(), "removed interface"),
                TraceLoggingUInt32(countRemoved, "endpoints removed"),
                TraceLoggingUInt32(ElapsedMillisecondsSince(removalStartTicks), "duration ms"),
                TraceLoggingUInt32(static_cast<uint32_t>(remainingActivatedCount), "activated endpoint count")
            );

            return S_OK;
        }
    }
    else
    {
        // the filter was never part of an activated endpoint, so the pin removal below is a no-op.
        // logged because silence here is otherwise indistinguishable from a hung callback.
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"No parent device in internal collection for this filter.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(removedFilterDeviceId.c_str(), "removed interface")
        );
    }

    // if we get to this point, then the parent device was not actually deactivated/removed, and we're removing individual filters.
    // this requires that by the time the filter removal notification comes in, the device is already considered "not present".

    std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>> endpointsToUpdate;
    std::vector<std::shared_ptr<KsAggregateEndpointDefinition3>> endpointsToRemove;

    // TODO: This should also remove from pending endpoints if someone adds and removes immediately


    std::shared_ptr<KsAggregateEndpointDefinition3> endpointDefinition{ nullptr };

    for (auto& endpointListIterator : m_activatedEndpointDefinitions)
    {
        auto ep = endpointListIterator.second;

        size_t sourcePinOriginalCount{ ep->MidiSourcePins.size() };
        size_t destinationPinOriginalCount{ ep->MidiDestinationPins.size() };

        ep->MidiSourcePins.erase(std::remove_if(
            ep->MidiSourcePins.begin(), 
            ep->MidiSourcePins.end(), 
            [removedFilterDeviceId](const auto& pin) { return internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId) == removedFilterDeviceId; }
        ), ep->MidiSourcePins.end());


        ep->MidiDestinationPins.erase(std::remove_if(
            ep->MidiDestinationPins.begin(),
            ep->MidiDestinationPins.end(),
            [removedFilterDeviceId](const auto& pin) { return internal::NormalizeDeviceInstanceIdWStringCopy(pin->FilterDeviceId) == removedFilterDeviceId; }
        ), ep->MidiDestinationPins.end());


        // Add to update or removal list based on how many pins are left
        if (ep->MidiSourcePins.empty() && ep->MidiDestinationPins.empty())
        {
            endpointsToRemove.push_back(ep);
        }
        else if (ep->MidiSourcePins.size() != sourcePinOriginalCount ||
            ep->MidiDestinationPins.size() != destinationPinOriginalCount)
        {
            endpointsToUpdate.push_back(ep);
        }
    }

    // remove endpoints which no longer have any pins
    for (auto const& ep : endpointsToRemove)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Removing endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint device instance id")
        );

        auto hr = m_midiDeviceManager->DeactivateEndpoint(ep->EndpointDeviceInstanceId.c_str());

        if (SUCCEEDED(hr))
        {
            // must match the normalized form used when inserting, or this silently does nothing
            m_activatedEndpointDefinitions.erase(internal::NormalizeDeviceInstanceIdWStringCopy(ep->EndpointDeviceInstanceId));
        }
        else
        {
            LOG_IF_FAILED(hr);

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Unable to remove endpoint (using list processing).", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint"),
                TraceLoggingHResult(hr, "hresult")
            );
        }

    }

    // update existing definitions
    for (auto const& ep : endpointsToUpdate)
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Updating endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(ep->EndpointDeviceInstanceId.c_str(), "endpoint device instance id")
        );

        LOG_IF_FAILED(DeviceUpdateExistingMidiUmpEndpointWithFilterChanges(ep));
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Exit. Removed filter from individual endpoints.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(removedFilterDeviceId.c_str(), "removed interface"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointsToRemove.size()), "endpoints removed"),
        TraceLoggingUInt32(static_cast<uint32_t>(endpointsToUpdate.size()), "endpoints updated"),
        TraceLoggingUInt32(static_cast<uint32_t>(m_activatedEndpointDefinitions.size()), "activated endpoint count")
    );

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::OnFilterDeviceInterfaceUpdated(
    DeviceWatcher watcher,
    DeviceInformationUpdate deviceInterfaceUpdate
)
{
    UNREFERENCED_PARAMETER(watcher);

    QueueInterfaceChange({ KsaInterfaceChangeType3::Updated, nullptr, deviceInterfaceUpdate });
    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::ProcessFilterDeviceInterfaceUpdated(
    DeviceInformationUpdate deviceInterfaceUpdate
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Interface update received. Not currently acted upon.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(deviceInterfaceUpdate.Id().c_str(), "updated interface")
    );

    //for (auto const& prop : deviceInterfaceUpdate.Properties())
    //{
    //    TraceLoggingWrite(
    //        MidiKSAggregateTransportTelemetryProvider::Provider(),
    //        MIDI_TRACE_EVENT_INFO,
    //        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
    //        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
    //        TraceLoggingPointer(this, "this"),
    //        TraceLoggingWideString(prop.Key().c_str(), "property key")
    //    );
    //}


    // Flow for interface UPDATED
    // - Check for any name changes
    // - If any relevant changes recalculate GTBs and Name table as above and update properties
    // 



    return S_OK;
}




_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::OnDeviceWatcherStopped(DeviceWatcher watcher, winrt::Windows::Foundation::IInspectable)
{
    // Both Stopped and Aborted arrive here, and neither delivers anything further.
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_WARNING,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Device watcher stopped. No further interface notifications will be delivered.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(GetWatcherStatusValue(watcher), "watcher status")
    );

    m_watcherStopped.SetEvent();

    if (!m_shuttingDown.load())
    {
        m_watcherRestartRequested.store(true);
        m_endpointCreationThreadWakeup.SetEvent();
    }

    m_EnumerationCompleted.SetEvent();
    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::OnEnumerationCompleted(DeviceWatcher watcher, winrt::Windows::Foundation::IInspectable)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Device watcher initial enumeration completed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(GetWatcherStatusValue(watcher), "watcher status")
    );

    // a clean enumeration means the previous restart worked, so drop any pending backoff
    m_watcherRestartCount.store(0);
    m_watcherRestartDelayCycles.store(0);

    m_EnumerationCompleted.SetEvent();
    return S_OK;
}


HRESULT
CMidi2KSAggregateMidiEndpointManager3::CreateAndStartWatcher()
{
    winrt::hstring deviceInterfaceSelector(
        L"System.Devices.InterfaceClassGuid:=\"{6994AD04-93EF-11D0-A3CC-00A0C9223196}\" AND " \
        L"System.Devices.InterfaceEnabled:=System.StructuredQueryType.Boolean#True");

    try
    {
        // requested up-front so the handlers can read them from the watcher's own snapshot
        // instead of issuing a second DevQuery per interface
        auto additionalProperties = winrt::single_threaded_vector<winrt::hstring>();
        additionalProperties.Append(L"System.Devices.DeviceInstanceId");
        additionalProperties.Append(L"System.Devices.Parent");
        additionalProperties.Append(L"System.Devices.InterfaceEnabled");
        additionalProperties.Append(L"System.Devices.Present");

        m_watcher = DeviceInformation::CreateWatcher(
            deviceInterfaceSelector,
            additionalProperties,
            DeviceInformationKind::DeviceInterface);
    }
    CATCH_RETURN();

    RETURN_HR_IF(E_FAIL, !m_watcher);

    auto deviceAddedHandler = TypedEventHandler<DeviceWatcher, DeviceInformation>(this, &CMidi2KSAggregateMidiEndpointManager3::OnFilterDeviceInterfaceAdded);
    auto deviceRemovedHandler = TypedEventHandler<DeviceWatcher, DeviceInformationUpdate>(this, &CMidi2KSAggregateMidiEndpointManager3::OnFilterDeviceInterfaceRemoved);
    auto deviceUpdatedHandler = TypedEventHandler<DeviceWatcher, DeviceInformationUpdate>(this, &CMidi2KSAggregateMidiEndpointManager3::OnFilterDeviceInterfaceUpdated);

    auto deviceStoppedHandler = TypedEventHandler<DeviceWatcher, winrt::Windows::Foundation::IInspectable>(this, &CMidi2KSAggregateMidiEndpointManager3::OnDeviceWatcherStopped);
    auto deviceEnumerationCompletedHandler = TypedEventHandler<DeviceWatcher, winrt::Windows::Foundation::IInspectable>(this, &CMidi2KSAggregateMidiEndpointManager3::OnEnumerationCompleted);

    m_DeviceAdded = m_watcher.Added(winrt::auto_revoke, deviceAddedHandler);
    m_DeviceRemoved = m_watcher.Removed(winrt::auto_revoke, deviceRemovedHandler);
    m_DeviceUpdated = m_watcher.Updated(winrt::auto_revoke, deviceUpdatedHandler);
    m_DeviceStopped = m_watcher.Stopped(winrt::auto_revoke, deviceStoppedHandler);
    m_DeviceEnumerationCompleted = m_watcher.EnumerationCompleted(winrt::auto_revoke, deviceEnumerationCompletedHandler);

    try
    {
        m_watcher.Start();
    }
    CATCH_RETURN();

    return S_OK;
}


void
CMidi2KSAggregateMidiEndpointManager3::RestartWatcherIfAborted()
{
    if (m_shuttingDown.load()) return;
    if (!m_watcherRestartRequested.load()) return;

    if (m_watcherRestartDelayCycles.load() > 0)
    {
        --m_watcherRestartDelayCycles;
        return;
    }

    m_watcherRestartRequested.store(false);

    auto const attempt = m_watcherRestartCount.fetch_add(1) + 1;
    m_watcherRestartDelayCycles.store(min(attempt, (uint32_t)KSA_WATCHER_RESTART_MAX_DELAY_CYCLES));

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_WARNING,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Recreating aborted device watcher", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(attempt, "attempt")
    );

    m_DeviceAdded.revoke();
    m_DeviceRemoved.revoke();
    m_DeviceUpdated.revoke();
    m_DeviceStopped.revoke();
    m_DeviceEnumerationCompleted.revoke();

    m_watcher = nullptr;
    m_watcherStopped.ResetEvent();

    if (FAILED(CreateAndStartWatcher()))
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_ERROR,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Failed to recreate device watcher. Will retry.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(attempt, "attempt")
        );

        m_watcherRestartRequested.store(true);
    }
    else
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Device watcher recreated and started", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(attempt, "attempt"),
            TraceLoggingUInt32(GetWatcherStatusValue(m_watcher), "watcher status")
        );
    }
}


_Use_decl_annotations_
void
CMidi2KSAggregateMidiEndpointManager3::QueueInterfaceChange(KsaInterfaceChange3&& change)
{
    size_t depth{ 0 };

    {
        auto lock = m_interfaceChangeQueueLock.lock();
        m_interfaceChangeQueue.push_back(std::move(change));
        depth = m_interfaceChangeQueue.size();
    }

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_VERBOSE,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Interface change queued", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt32(static_cast<uint32_t>(depth), "queue depth")
    );

    m_interfaceChangeQueued.SetEvent();
    m_endpointCreationThreadWakeup.SetEvent();
}

bool
CMidi2KSAggregateMidiEndpointManager3::InterfaceChangeQueueIsEmpty()
{
    auto lock = m_interfaceChangeQueueLock.lock();
    return m_interfaceChangeQueue.empty();
}


size_t
CMidi2KSAggregateMidiEndpointManager3::InterfaceChangeQueueDepth()
{
    auto lock = m_interfaceChangeQueueLock.lock();
    return m_interfaceChangeQueue.size();
}


_Use_decl_annotations_
void
CMidi2KSAggregateMidiEndpointManager3::DrainInterfaceChangeQueue(std::stop_token const& token)
{
    while (!token.stop_requested())
    {
        KsaInterfaceChange3 change{};
        size_t remaining{ 0 };

        {
            auto lock = m_interfaceChangeQueueLock.lock();

            if (m_interfaceChangeQueue.empty())
            {
                m_interfaceChangeQueued.ResetEvent();
                return;
            }

            change = std::move(m_interfaceChangeQueue.front());
            m_interfaceChangeQueue.pop_front();
            remaining = m_interfaceChangeQueue.size();
        }

        auto const startTicks = internal::GetCurrentMidiTimestamp();

        switch (change.ChangeType)
        {
        case KsaInterfaceChangeType3::Added:
            if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
            {
                LOG_IF_FAILED(ProcessTrackedFilterDeviceInterfaceAdded(change.FilterDevice));
            }
            else
            {
                LOG_IF_FAILED(ProcessFilterDeviceInterfaceAdded(change.FilterDevice));
            }
            break;

        case KsaInterfaceChangeType3::Removed:
            if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
            {
                LOG_IF_FAILED(ProcessTrackedFilterDeviceInterfaceRemoved(change.InterfaceUpdate));
            }
            else
            {
                LOG_IF_FAILED(ProcessFilterDeviceInterfaceRemoved(change.InterfaceUpdate));
            }
            break;

        case KsaInterfaceChangeType3::Updated:
            LOG_IF_FAILED(ProcessFilterDeviceInterfaceUpdated(change.InterfaceUpdate));
            break;

        case KsaInterfaceChangeType3::Reconcile:
            if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
            {
                ReconcileFilterDeviceInterfaces(token);
            }
            else
            {
                // nothing queues a reconcile
            }
            break;
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Interface change processed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(change.ChangeType), "change type"),
            TraceLoggingUInt32(ElapsedMillisecondsSince(startTicks), "duration ms"),
            TraceLoggingUInt32(static_cast<uint32_t>(remaining), "queue depth remaining")
        );
    }
}


_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::ProcessTrackedFilterDeviceInterfaceAdded(
    DeviceInformation filterDevice
)
{
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, filterDevice);

        std::wstring filterDeviceId{ filterDevice.Id().c_str() };

        if (m_knownFilterInterfaceIds.find(filterDeviceId) != m_knownFilterInterfaceIds.end())
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_VERBOSE,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Interface already processed. Nothing to do.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(filterDeviceId.c_str(), "added interface")
            );

            return S_OK;
        }

        // a failure is not recorded, so the next reconcile tries this interface again
        RETURN_IF_FAILED(ProcessFilterDeviceInterfaceAdded(filterDevice));

        m_knownFilterInterfaceIds.insert(filterDeviceId);

        return S_OK;
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::ProcessTrackedFilterDeviceInterfaceRemoved(
    DeviceInformationUpdate deviceInterfaceUpdate
)
{
    try
    {
        RETURN_HR_IF_NULL(E_INVALIDARG, deviceInterfaceUpdate);

        std::wstring filterDeviceId{ deviceInterfaceUpdate.Id().c_str() };

        m_knownFilterInterfaceIds.erase(filterDeviceId);

        return RemoveFilterDeviceInterface(filterDeviceId);
    }
    CATCH_RETURN();
}

_Use_decl_annotations_
void
CMidi2KSAggregateMidiEndpointManager3::ReconcileFilterDeviceInterfaces(
    std::stop_token const& token
) noexcept
{
    // cleared before the snapshot, so a power event that arrives during this pass queues another
    m_reconcileQueued.store(false);

    if (m_shuttingDown.load() || token.stop_requested()) return;

    auto const startTicks = internal::GetCurrentMidiTimestamp();

    try
    {
        // a watcher that stopped or aborted while the PC was asleep delivers nothing further
        auto const watcherStatus = GetWatcherStatusValue(m_watcher);
        if (watcherStatus == static_cast<uint32_t>(DeviceWatcherStatus::Stopped) ||
            watcherStatus == static_cast<uint32_t>(DeviceWatcherStatus::Aborted) ||
            watcherStatus == 0xFFFFFFFF)
        {
            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Device watcher is not running. Restarting it now.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingUInt32(watcherStatus, "watcher status")
            );

            m_watcherRestartDelayCycles.store(0);
            m_watcherRestartRequested.store(true);
            RestartWatcherIfAborted();
        }

        // must match the selector and properties in CreateAndStartWatcher, so arrivals found
        // here look the same to the add path as the ones the watcher delivers
        winrt::hstring deviceInterfaceSelector(
            L"System.Devices.InterfaceClassGuid:=\"{6994AD04-93EF-11D0-A3CC-00A0C9223196}\" AND " \
            L"System.Devices.InterfaceEnabled:=System.StructuredQueryType.Boolean#True");

        auto additionalProperties = winrt::single_threaded_vector<winrt::hstring>();
        additionalProperties.Append(L"System.Devices.DeviceInstanceId");
        additionalProperties.Append(L"System.Devices.Parent");
        additionalProperties.Append(L"System.Devices.InterfaceEnabled");
        additionalProperties.Append(L"System.Devices.Present");

        // this is the worker thread, not a watcher callback, so waiting here holds up nothing else
        auto presentInterfaces = DeviceInformation::FindAllAsync(
            deviceInterfaceSelector,
            additionalProperties,
            DeviceInformationKind::DeviceInterface).get();

        if (token.stop_requested() || m_shuttingDown.load()) return;

        KsInterfaceReconcile::InterfaceIdSet presentIds{ };
        std::map<std::wstring, DeviceInformation, KsInterfaceReconcile::InterfaceIdLess> presentDevices{ };

        for (auto const& device : presentInterfaces)
        {
            std::wstring id{ device.Id().c_str() };

            presentIds.insert(id);
            presentDevices.insert_or_assign(id, device);
        }

        // everything the worker has processed, plus every filter an activated endpoint uses
        KsInterfaceReconcile::InterfaceIdSet trackedIds{ m_knownFilterInterfaceIds };

        {
            auto activatedLock = m_activatedEndpointDefinitionsLock.lock();

            for (auto const& endpoint : m_activatedEndpointDefinitions)
            {
                for (auto const& pin : endpoint.second->GetAllPins())
                {
                    trackedIds.insert(pin->FilterDeviceId);
                }
            }
        }

        auto const plan = KsInterfaceReconcile::BuildPlan(trackedIds, presentIds);

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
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
            if (token.stop_requested() || m_shuttingDown.load()) return;

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Tracked interface is no longer present. Removing it.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(id.c_str(), "removed interface")
            );

            m_knownFilterInterfaceIds.erase(id);

            try
            {
                LOG_IF_FAILED(RemoveFilterDeviceInterface(id));
            }
            CATCH_LOG();
        }

        for (auto const& id : plan.InterfacesToAdd)
        {
            if (token.stop_requested() || m_shuttingDown.load()) return;

            auto const device = presentDevices.find(id);
            if (device == presentDevices.end()) continue;

            TraceLoggingWrite(
                MidiKSAggregateTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Present interface is not tracked. Adding it.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(id.c_str(), "added interface")
            );

            LOG_IF_FAILED(ProcessTrackedFilterDeviceInterfaceAdded(device->second));
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Interface reconcile complete", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(ElapsedMillisecondsSince(startTicks), "duration ms")
        );
    }
    CATCH_LOG();
}

_Use_decl_annotations_
HRESULT
CMidi2KSAggregateMidiEndpointManager3::OnSystemPowerEvent(
    MidiSystemPowerEvent powerEvent,
    MidiSystemPowerEventFlags flags,
    UINT64 sequence,
    UINT64 sleepDurationTicks,
    UINT32 deadlineMilliseconds
)
{
    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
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

    try
    {
        switch (powerEvent)
        {
        case MidiSystemPowerEvent_Resumed:
        case MidiSystemPowerEvent_ResumeSettled:
            // the worker does the work, in order with any changes the watcher has queued
            if (!m_reconcileQueued.exchange(true))
            {
                try
                {
                    QueueInterfaceChange({ KsaInterfaceChangeType3::Reconcile, nullptr, nullptr });
                }
                catch (...)
                {
                    m_reconcileQueued.store(false);
                    throw;
                }
            }
            break;

        case MidiSystemPowerEvent_Suspending:
        default:
            // pins stay open through sleep, so apps keep their connections
            break;
        }
    }
    CATCH_RETURN();

    return S_OK;
}


_Use_decl_annotations_
winrt::hstring CMidi2KSAggregateMidiEndpointManager3::FindMatchingInstantiatedEndpoint(
    WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria& criteria)
{
    criteria.Normalize();

    // called from the configuration manager on a different thread than the worker which mutates these
    auto activatedLock = m_activatedEndpointDefinitionsLock.lock();
    auto parentLock = m_allParentDeviceDefinitionsLock.lock();

    for (auto const& def : m_activatedEndpointDefinitions)
    {
        WindowsMidiServicesPluginConfigurationLib::MidiEndpointMatchCriteria available{};

        available.DeviceInstanceId = def.second->EndpointDeviceInstanceId;
        available.EndpointDeviceId = def.second->EndpointDeviceId;
        available.TransportSuppliedEndpointName = def.second->EndpointName;

        std::shared_ptr<KsAggregateParentDeviceDefinition3> parent { nullptr };

        if (SUCCEEDED(FindExistingParentDeviceDefinitionForEndpoint(def.second, parent)))
        {
            available.UsbVendorId = parent->VID;
            available.UsbProductId = parent->PID;
            available.UsbSerialNumber = parent->SerialNumber;
            available.DeviceManufacturerName = parent->ManufacturerName;
        }


        if (available.Matches(criteria))
        {
            return available.EndpointDeviceId;
        }
    }

    return L"";
}

HRESULT
CMidi2KSAggregateMidiEndpointManager3::Shutdown()
{
    m_shuttingDown.store(true);
    m_watcherRestartRequested.store(false);

    TraceLoggingWrite(
        MidiKSAggregateTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this")
        );

    m_DeviceAdded.revoke();
    m_DeviceRemoved.revoke();
    m_DeviceUpdated.revoke();
    m_DeviceStopped.revoke();
    m_DeviceEnumerationCompleted.revoke();

    if (m_watcher)
    {
        try
        {
            m_watcher.Stop();
        }
        catch (...) {}
    }

    if (Feature_Servicing_MIDI2KSAShutdownCrash::IsEnabled())
    {
        // an aborted watcher never reports Stopped, so don't wait out the full timeout on it
        uint8_t tries{ 0 };
        while (m_watcher &&
               m_watcher.Status() != DeviceWatcherStatus::Stopped &&
               m_watcher.Status() != DeviceWatcherStatus::Aborted &&
               tries < 50)
        {
            Sleep(100);
            tries++;
        }
    }

    // wake and join the worker before touching any of the collections it uses,
    // otherwise the jthread member would join during destruction instead
    m_endpointCreationThread.request_stop();
    m_EnumerationCompleted.SetEvent();
    m_initialEndpointCreationCompleted.SetEvent();
    m_interfaceChangeQueued.SetEvent();
    m_endpointCreationThreadWakeup.SetEvent();

    if (m_endpointCreationThread.joinable())
    {
        m_endpointCreationThread.join();
    }

    {
        auto lock = m_interfaceChangeQueueLock.lock();
        m_interfaceChangeQueue.clear();
    }

    {
        auto lock = m_pendingEndpointDefinitionsLock.lock();
        m_pendingEndpointDefinitions.clear();
    }

    {
        auto lock = m_activatedEndpointDefinitionsLock.lock();
        m_activatedEndpointDefinitions.clear();
    }

    {
        auto lock = m_allParentDeviceDefinitionsLock.lock();
        m_allParentDeviceDefinitions.clear();
    }

    if (!Feature_Servicing_MIDI2KSAShutdownCrash::IsEnabled())
    {
        // an aborted watcher never reports Stopped, so don't wait out the full timeout on it
        uint8_t tries{ 0 };
        while (m_watcher &&
               m_watcher.Status() != DeviceWatcherStatus::Stopped &&
               m_watcher.Status() != DeviceWatcherStatus::Aborted &&
               tries < 50)
        {
            Sleep(100);
            tries++;
        }

        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(GetWatcherStatusValue(m_watcher), "watcher status"),
            TraceLoggingUInt32(tries, "watcher stop poll iterations")
        );

    }
    else   
    {
        TraceLoggingWrite(
            MidiKSAggregateTransportTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Exit", MIDI_TRACE_EVENT_MESSAGE_FIELD)
        );

    }

    m_midiDeviceManager.reset();
    m_midiProtocolManager.reset();

    return S_OK;
}