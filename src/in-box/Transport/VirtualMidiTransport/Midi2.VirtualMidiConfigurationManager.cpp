// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "json_transport_command_helper.h"


_Use_decl_annotations_
HRESULT
CMidi2VirtualMidiConfigurationManager::Initialize(
    GUID transportId, 
    IMidiDeviceManager* midiDeviceManager,
    IMidiServiceConfigurationManager* midiServiceConfigurationManagerInterface
)
{
    UNREFERENCED_PARAMETER(midiServiceConfigurationManagerInterface);


    TraceLoggingWrite(
        MidiVirtualMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this")
    );

    RETURN_HR_IF_NULL(E_INVALIDARG, midiDeviceManager);
    RETURN_IF_FAILED(midiDeviceManager->QueryInterface(__uuidof(IMidiDeviceManager), (void**)&m_MidiDeviceManager));

    m_TransportId = transportId;

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidi2VirtualMidiConfigurationManager::UpdateConfiguration(
    LPCWSTR configurationJsonSection, 
    LPWSTR* response
)
{
    TraceLoggingWrite(
        MidiVirtualMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(configurationJsonSection, "json")
    );

    json::JsonObject jsonObject;
    json::JsonObject responseObject;
    json::JsonArray createdDevicesResponseArray;

    auto jsonFalse = json::JsonValue::CreateBooleanValue(false);
    auto jsonTrue = json::JsonValue::CreateBooleanValue(true);

    // Assume failure
    responseObject.SetNamedValue(
        MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_SUCCESS_PROPERTY_KEY,
        jsonFalse);



    if (configurationJsonSection == nullptr)
    {
        internal::JsonStringifyObjectToOutParam(responseObject, response);

        RETURN_IF_FAILED(E_INVALIDARG);
    }
    else
    {
        if (!json::JsonObject::TryParse(winrt::to_hstring(configurationJsonSection), jsonObject))
        {
            TraceLoggingWrite(
                MidiVirtualMidiTransportTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Failed to parse Configuration JSON", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(configurationJsonSection, "json")
            );

            internal::JsonStringifyObjectToOutParam(responseObject, response);

            RETURN_IF_FAILED(E_INVALIDARG);
        }

        // command. If there's a command in the payload, we ignore anything else
        if (Feature_Servicing_MIDI2VirtualDeviceClientEndpointInUse::IsEnabled())
        {
            if (internal::MidiTransportCommandHelper::TransportObjectContainsCommand(jsonObject))
            {
                auto hr = ProcessCommand(jsonObject, responseObject);

                internal::JsonStringifyObjectToOutParam(responseObject, response);

                return hr;
            }
        }

        auto createArray = jsonObject.GetNamedArray(MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY, nullptr);

        if (createArray == nullptr || createArray.Size() == 0)
        {
            // nothing in the array. Maybe we're looking at update or delete 

            // TODO: Set the response to something meaningful here

            internal::JsonStringifyObjectToOutParam(responseObject, response);

            return S_OK;
        }


        // iterate through all the work we need to do. Just 
        // "create" instructions, in this case.
        for (uint32_t i = 0; i < createArray.Size(); i++)
        {
            auto jsonEntry = (createArray.GetObjectAt(i));

            if (jsonEntry)
            {
                MidiVirtualDeviceEndpointEntry deviceEntry;

                deviceEntry.VirtualEndpointAssociationId = jsonEntry.GetNamedString(MIDI_CONFIG_JSON_ENDPOINT_VIRTUAL_DEVICE_ASSOCIATION_ID_PROPERTY_KEY, L"");
                deviceEntry.ShortUniqueId = jsonEntry.GetNamedString(MIDI_CONFIG_JSON_ENDPOINT_COMMON_UNIQUE_ID_PROPERTY, L"");
                deviceEntry.BaseEndpointName = jsonEntry.GetNamedString(MIDI_CONFIG_JSON_ENDPOINT_COMMON_NAME_PROPERTY, L"");
                deviceEntry.Description = jsonEntry.GetNamedString(MIDI_CONFIG_JSON_ENDPOINT_COMMON_DESCRIPTION_PROPERTY, L"");
                deviceEntry.Manufacturer = jsonEntry.GetNamedString(MIDI_CONFIG_JSON_ENDPOINT_COMMON_MANUFACTURER_PROPERTY, L"");
                deviceEntry.UMPOnly = jsonEntry.GetNamedBoolean(MIDI_CONFIG_JSON_ENDPOINT_COMMON_UMP_ONLY_PROPERTY, false);

                // If no association id generate one
                if (deviceEntry.VirtualEndpointAssociationId.empty())
                {
                    deviceEntry.VirtualEndpointAssociationId = internal::GuidToString(winrt::Windows::Foundation::GuidHelper::CreateNewGuid());
                }

                if (deviceEntry.BaseEndpointName.empty())
                {
                    deviceEntry.BaseEndpointName = L"Unnamed Virtual";
                }

                if (deviceEntry.ShortUniqueId.empty())
                {
                    // get a guid and strip all non-alphanumeric characters
                    auto guidString = internal::GuidToString(winrt::Windows::Foundation::GuidHelper::CreateNewGuid());

                    if (Feature_Servicing_MIDI2EndpointUniqueIdValidation::IsEnabled())
                    {
                        guidString = internal::RemoveInvalidSWDUniqueIdCharacters(guidString);
                    }
                    else
                    {
                        guidString.erase(
                            std::remove_if(
                                guidString.begin(),
                                guidString.end(),
                                [](wchar_t c) { return !std::isalnum(c); })
                        );
                    }

                    deviceEntry.ShortUniqueId = internal::ToLowerTrimmedWStringCopy(guidString);
                }
                else
                {
                    // The SDK sends the product instance id as declared. Check the whole value
                    // before deriving the software device id, even if only a prefix will be used.
                    if (Feature_Servicing_MIDI2EndpointUniqueIdValidation::IsEnabled())
                    {
                        if (internal::RemoveInvalidSWDUniqueIdCharacters(deviceEntry.ShortUniqueId) != deviceEntry.ShortUniqueId)
                        {
                            if (Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId::IsEnabled())
                            {
                                // The product instance id comes from the device and is reported to
                                // apps unchanged, so it can hold characters a device instance id
                                // can't. Use a hash of the whole id instead, made from digits only.
                                // It's lowercased first because ids are compared without case.
                                TraceLoggingWrite(
                                    MidiVirtualMidiTransportTelemetryProvider::Provider(),
                                    MIDI_TRACE_EVENT_INFO,
                                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                                    TraceLoggingPointer(this, "this"),
                                    TraceLoggingWideString(L"Unique identifier contains invalid characters. Using a hash of it.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                    TraceLoggingWideString(deviceEntry.ShortUniqueId.c_str(), "identifier")
                                );

                                deviceEntry.ShortUniqueId = internal::StableWideStringHashString(internal::ToLowerWStringCopy(deviceEntry.ShortUniqueId));
                            }
                            else
                            {
                                TraceLoggingWrite(
                                    MidiVirtualMidiTransportTelemetryProvider::Provider(),
                                    MIDI_TRACE_EVENT_ERROR,
                                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                                    TraceLoggingPointer(this, "this"),
                                    TraceLoggingWideString(L"Unique identifier contains invalid characters", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                    TraceLoggingWideString(deviceEntry.ShortUniqueId.c_str(), "identifier")
                                );

                                internal::JsonStringifyObjectToOutParam(responseObject, response);

                                if (Feature_Servicing_MIDI2VirtualDeviceRejectDuplicateUniqueId::IsEnabled())
                                {
                                    return internal::ConfigurationRejectionResult(E_INVALIDARG);
                                }
                                else
                                {
                                    return E_INVALIDARG;
                                }
                            }
                        }
                    }

                    // If a unique id and it's larger than the max length, truncate it
                    deviceEntry.ShortUniqueId = deviceEntry.ShortUniqueId.substr(0, MIDI_CONFIG_JSON_ENDPOINT_VIRTUAL_DEVICE_UNIQUE_ID_MAX_LEN);

                    // normalize it
                    deviceEntry.ShortUniqueId = internal::ToLowerTrimmedWStringCopy(deviceEntry.ShortUniqueId);

                    // Check to see if the id is already in use

                    if (TransportState::Current().GetEndpointTable()->IsUniqueIdInUse(deviceEntry.ShortUniqueId))
                    {
                        // A second device with this id cannot be created, so stop here
                        if (Feature_Servicing_MIDI2VirtualDeviceRejectDuplicateUniqueId::IsEnabled())
                        {
                            TraceLoggingWrite(
                                MidiVirtualMidiTransportTelemetryProvider::Provider(),
                                MIDI_TRACE_EVENT_ERROR,
                                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                                TraceLoggingPointer(this, "this"),
                                TraceLoggingWideString(L"Unique identifier is already in use", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                                TraceLoggingWideString(deviceEntry.ShortUniqueId.c_str(), "identifier")
                            );

                            if (Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId::IsEnabled())
                            {
                                internal::SetConfigurationResponseObjectFailWithErrorCode(
                                    responseObject,
                                    VIRTUAL_DEVICE_ERROR_CODE_DUPLICATE_UNIQUE_ID,
                                    internal::ResourceGetWString(IDS_ERROR_DUPLICATE_UNIQUE_ID));
                            }
                            else
                            {
                                responseObject.SetNamedValue(
                                    MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_SUCCESS_PROPERTY_KEY,
                                    jsonFalse);
                            }

                            internal::JsonStringifyObjectToOutParam(responseObject, response);

                            return internal::ConfigurationRejectionResult(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS));
                        }
                        else
                        {
                            responseObject.SetNamedValue(
                                MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_SUCCESS_PROPERTY_KEY,
                                jsonFalse);
                        }
                    }


                }

                if (Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId::IsEnabled())
                {
                    // create the device-side endpoint. This is a critical step
                    auto const createResult = TransportState::Current().GetEndpointManager()->CreateDeviceSideEndpoint(deviceEntry);

                    if (FAILED(createResult))
                    {
                        TraceLoggingWrite(
                            MidiVirtualMidiTransportTelemetryProvider::Provider(),
                            MIDI_TRACE_EVENT_ERROR,
                            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                            TraceLoggingPointer(this, "this"),
                            TraceLoggingWideString(L"Unable to create device-side endpoint", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                            TraceLoggingHResult(createResult, MIDI_TRACE_EVENT_HRESULT_FIELD),
                            TraceLoggingWideString(deviceEntry.ShortUniqueId.c_str(), "identifier")
                        );

                        // another device can take the id between the check above and creation
                        if (createResult == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
                        {
                            internal::SetConfigurationResponseObjectFailWithErrorCode(
                                responseObject,
                                VIRTUAL_DEVICE_ERROR_CODE_DUPLICATE_UNIQUE_ID,
                                internal::ResourceGetWString(IDS_ERROR_DUPLICATE_UNIQUE_ID));
                        }
                        else
                        {
                            internal::SetConfigurationResponseObjectFailWithErrorCode(
                                responseObject,
                                VIRTUAL_DEVICE_ERROR_CODE_DEVICE_CREATION_FAILED,
                                internal::ResourceGetWString(IDS_ERROR_DEVICE_CREATION_FAILED));
                        }

                        internal::JsonStringifyObjectToOutParam(responseObject, response);

                        return internal::ConfigurationRejectionResult(createResult);
                    }
                }
                else
                {
                    internal::JsonStringifyObjectToOutParam(responseObject, response);

                    // create the device-side endpoint. This is a critical step
                    RETURN_IF_FAILED(TransportState::Current().GetEndpointManager()->CreateDeviceSideEndpoint(deviceEntry));
                }

                // mark success
                responseObject.SetNamedValue(
                    MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_SUCCESS_PROPERTY_KEY,
                    jsonTrue);

                // TODO: This should have the association Id or something in it for the client to make sense of it
                auto singleResponse = internal::JsonCreateSingleWStringPropertyObject(
                    MIDI_CONFIG_JSON_ENDPOINT_VIRTUAL_DEVICE_RESPONSE_CREATED_ID_PROPERTY_KEY,
                    deviceEntry.CreatedDeviceEndpointId);

                createdDevicesResponseArray.Append(singleResponse);
            }
        }

        responseObject.SetNamedValue(
            MIDI_CONFIG_JSON_ENDPOINT_VIRTUAL_DEVICE_RESPONSE_CREATED_DEVICES_ARRAY_KEY,
            createdDevicesResponseArray);

        // TODO: Process all "update" and "remove" instructions

    }


    TraceLoggingWrite(
        MidiVirtualMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(responseObject.Stringify().c_str())
    );

    // return the json with the information the client will need
    internal::JsonStringifyObjectToOutParam(responseObject, response);

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidi2VirtualMidiConfigurationManager::ProcessCommand(
    json::JsonObject const& transportObject,
    json::JsonObject& responseObject)
{
    auto commandHelper = internal::MidiTransportCommandHelper::ParseCommand(transportObject);

    if (commandHelper.Command().empty())
    {
        internal::SetConfigurationResponseObjectFail(responseObject, L"Missing command.");

        // S_OK because the response object is valid and should be read
    }
    else if (commandHelper.Command() == MIDI_CONFIG_JSON_TRANSPORT_COMMAND_QUERY_CAPABILITIES)
    {
        std::map<std::wstring, bool> capabilities{};

        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CUSTOMIZE_ENDPOINT, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CUSTOMIZE_PORTS, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_RESTART_ENDPOINT, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_DISCONNECT_ENDPOINT, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_RECONNECT_ENDPOINT, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_MUTE_ENDPOINT, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_LIST_ENTRIES, false);
        capabilities.emplace(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CLIENT_ENDPOINT_IN_USE_NOTIFICATION, true);

        internal::SetConfigurationResponseObjectSuccess(responseObject);
        internal::SetConfigurationCommandResponseQueryCapabilities(responseObject, capabilities);
    }
    else
    {
        internal::SetConfigurationResponseObjectFail(responseObject, L"Unrecognized command.");
    }

    return S_OK;
}


HRESULT
CMidi2VirtualMidiConfigurationManager::Shutdown()
{
    TraceLoggingWrite(
        MidiVirtualMidiTransportTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this")
    );

    TransportState::Current().Shutdown();

    m_MidiDeviceManager.reset();

    return S_OK;
}

