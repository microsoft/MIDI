// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "pch.h"

#include "MidiServiceTransportPluginConfigManager.h"
#include "ServiceConfig.MidiServiceTransportPluginConfigManager.g.cpp"

#include "MidiServiceConfigResponse.h"

#include "MidiServiceConfigSaveResponse.h"
#include "MidiServiceEndpointCustomization.h"
#include "MidiReporting.h"
#include "MidiConfigFile.h"

#include "MidiLoopbackManager.h"
#include "MidiBasicLoopbackManager.h"
#include "MidiVirtualDeviceManager.h"
#include "Feature_Servicing_MIDI2ApiBugFixes.h"

#include <winrt/Windows.Devices.Midi2.Transports.Network.h>
#include <winrt/Windows.Devices.Midi2.Transports.Rtp.h>

#include "..\..\..\Transport\UdpNetworkMidi2Transport\network_json_defs.h"
#include "..\..\..\Transport\RtpMidiTransport\rtp_json_defs.h"


namespace winrt::Windows::Devices::Midi2::ServiceConfig::implementation
{
    namespace
    {
        svc::MidiServiceConfigResponse ResponseFromLoopbackUpdate(
            _In_ bool const success,
            _In_ uint32_t const errorCode,
            _In_ winrt::hstring const& errorMessage) noexcept
        {
            try
            {
                auto response = winrt::make_self<MidiServiceConfigResponse>();

                if (success)
                {
                    response->InternalSetServiceSuccess(json::JsonObject{});
                }
                else
                {
                    response->InternalSetServiceError(errorCode, errorMessage, json::JsonObject{});
                }

                return *response;
            }
            catch (...)
            {
                return nullptr;
            }
        }
    }

    _Use_decl_annotations_
    json::JsonObject MidiServiceTransportPluginConfigManager::InternalEnsureTransportWrapper(
        winrt::guid const& transportId,
        json::JsonObject const& configObject) noexcept
    {
        try
        {
            if (configObject == nullptr)
            {
                return nullptr;
            }

            if (configObject.HasKey(MIDI_CONFIG_JSON_TRANSPORT_PLUGIN_SETTINGS_OBJECT))
            {
                return configObject;
            }

            auto const transportKey = winrt::hstring{ internal::GuidToString(transportId) };

            // Re-parsing rather than reusing the object keeps the caller's copy untouched. Adding
            // the original to a new parent would otherwise share the same underlying node.
            json::JsonObject section{ nullptr };

            if (!json::JsonObject::TryParse(configObject.Stringify(), section) || section == nullptr)
            {
                return nullptr;
            }

            json::JsonObject pluginSettings{};

            // a caller may already have keyed by transport id but left off the outer wrapper
            if (section.HasKey(transportKey))
            {
                pluginSettings = section;
            }
            else
            {
                pluginSettings.SetNamedValue(transportKey, section);
            }

            json::JsonObject wrapper{};
            wrapper.SetNamedValue(MIDI_CONFIG_JSON_TRANSPORT_PLUGIN_SETTINGS_OBJECT, pluginSettings);

            return wrapper;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    _Use_decl_annotations_
    json::JsonObject MidiServiceTransportPluginConfigManager::InternalGetTransportSection(
        winrt::guid const& transportId,
        json::JsonObject const& configObject) noexcept
    {
        try
        {
            auto const wrapped = InternalEnsureTransportWrapper(transportId, configObject);

            if (wrapped == nullptr || !wrapped.HasKey(MIDI_CONFIG_JSON_TRANSPORT_PLUGIN_SETTINGS_OBJECT))
            {
                return nullptr;
            }

            auto const pluginSettingsValue = wrapped.GetNamedValue(MIDI_CONFIG_JSON_TRANSPORT_PLUGIN_SETTINGS_OBJECT);

            if (pluginSettingsValue == nullptr || pluginSettingsValue.ValueType() != json::JsonValueType::Object)
            {
                return nullptr;
            }

            auto const pluginSettings = pluginSettingsValue.GetObject();
            auto const wanted = internal::ToUpperTrimmedWStringCopy(internal::GuidToString(transportId));

            for (auto const& pair : pluginSettings)
            {
                if (internal::ToUpperTrimmedWStringCopy(std::wstring{ pair.Key() }) == wanted)
                {
                    auto const value = pair.Value();

                    if (value != nullptr && value.ValueType() == json::JsonValueType::Object)
                    {
                        return value.GetObject();
                    }
                }
            }

            return nullptr;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    _Use_decl_annotations_
    svc::MidiServiceConfigSaveResponse MidiServiceTransportPluginConfigManager::SaveUpdate(
        winrt::guid const& transportId,
        json::JsonObject const& fullConfigObject) noexcept
    {
        return InternalSaveUpdate(transportId, fullConfigObject, {});
    }

    _Use_decl_annotations_
    svc::MidiServiceConfigSaveResponse MidiServiceTransportPluginConfigManager::InternalSaveUpdate(
        winrt::guid const& transportId,
        json::JsonObject const& fullConfigObject,
        std::vector<std::vector<std::wstring>> const& requiredEntryPaths) noexcept
    {
        auto response = winrt::make_self<MidiServiceConfigSaveResponse>();

        if (response == nullptr)
        {
            return nullptr;
        }

        try
        {
            if (fullConfigObject == nullptr)
            {
                response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorConfigJsonNullOrEmpty);
                return *response;
            }

            auto const section = InternalGetTransportSection(transportId, fullConfigObject);

            if (section == nullptr || section.Size() == 0)
            {
                response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorProcessingConfigJson);
                return *response;
            }

            if (Feature_Servicing_MIDI2ApiBugFixes::IsEnabled())
            {
                // A virtual device needs its owning app. Only creation is transient;
                // endpoint customizations for the same transport can still be saved.
                if (section.HasKey(MIDI_CONFIG_JSON_TRANSPORT_COMMON_COMMAND_KEY) ||
                    (transportId == virt::implementation::MidiVirtualDeviceManager::TransportId() &&
                        section.HasKey(MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY)))
                {
                    response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorNotPersistable);
                    return *response;
                }
            }
            else
            {
                // A command tells the service to do something now. There is nothing in it to store,
                // and storing it would run it again on every service start.
                if (section.HasKey(MIDI_CONFIG_JSON_TRANSPORT_COMMON_COMMAND_KEY))
                {
                    response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorNotPersistable);
                    return *response;
                }
            }

            if (!section.HasKey(MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY) &&
                !section.HasKey(MIDI_CONFIG_JSON_ENDPOINT_COMMON_UPDATE_KEY) &&
                !section.HasKey(MIDI_CONFIG_JSON_ENDPOINT_COMMON_REMOVE_KEY))
            {
                // Transport-level settings, such as the Bluetooth device list, are stored as-is.
                // Anything else with no recognized shape is refused rather than guessed at.
                bool const looksLikeTransportSettings = section.Size() > 0;

                if (!looksLikeTransportSettings)
                {
                    response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorNotPersistable);
                    return *response;
                }
            }

            auto const outcome = MidiConfigFile::SaveTransportSection(transportId, section, requiredEntryPaths);

            response->InternalSetResult(outcome.Result);
            response->InternalSetConfigFilePath(outcome.ConfigFilePath);
            response->InternalSetBackupFilePath(outcome.BackupFilePath);

            if (outcome.Result != svc::MidiServiceConfigSaveResult::Success)
            {
                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Failed to save transport configuration", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingUInt32(static_cast<uint32_t>(outcome.Result), "save result"),
                    TraceLoggingWideString(outcome.ConfigFilePath.c_str(), "config file"),
                    TraceLoggingGuid(transportId, "transport id")
                );
            }

            return *response;
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error saving transport configuration.");

            response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorUnexpected);
            return *response;
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception saving transport configuration.");

            response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorUnexpected);
            return *response;
        }
    }

    _Use_decl_annotations_
    svc::MidiServiceConfigSaveResponse MidiServiceTransportPluginConfigManager::SaveUpdate(
        svc::IMidiServiceTransportPluginConfig const& configUpdate) noexcept
    {
        if (configUpdate == nullptr)
        {
            auto response = winrt::make_self<MidiServiceConfigSaveResponse>();

            if (response == nullptr)
            {
                return nullptr;
            }

            response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorConfigJsonNullOrEmpty);
            return *response;
        }

        std::vector<std::vector<std::wstring>> requiredEntryPaths{};

        try
        {
            // These change an entry rather than describe one. Saved for an entry which is not
            // saved, they would leave a fragment in the file which the service cannot use.
            if (auto const loopbackUpdate = configUpdate.try_as<loop::MidiLoopbackUpdateConfig>())
            {
                requiredEntryPaths.push_back({
                    MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY,
                    internal::GuidToString(loopbackUpdate.AssociationId()) });
            }
            else if (auto const basicLoopbackUpdate = configUpdate.try_as<bloop::MidiBasicLoopbackUpdateConfig>())
            {
                requiredEntryPaths.push_back({
                    MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY,
                    internal::GuidToString(basicLoopbackUpdate.AssociationId()),
                    MIDI_CONFIG_JSON_ENDPOINT_BASIC_LOOPBACK_DEVICE_ENDPOINT_KEY });
            }
            else if (auto const networkKnownClients = configUpdate.try_as<network::MidiNetworkHostKnownClientsConfig>())
            {
                requiredEntryPaths.push_back({
                    MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY,
                    MIDI_CONFIG_JSON_NETWORK_MIDI_HOSTS_KEY,
                    internal::GuidToString(networkKnownClients.HostId()) });
            }
            else if (auto const rtpKnownClients = configUpdate.try_as<rtp::MidiRtpHostKnownClientsConfig>())
            {
                // saved beside the host rather than inside it, and only used while it is saved
                requiredEntryPaths.push_back({
                    MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY,
                    MIDI_CONFIG_JSON_RTP_MIDI_HOSTS_KEY,
                    internal::GuidToString(rtpKnownClients.HostId()) });
            }
            else if (auto const networkRemoteClientSettings = configUpdate.try_as<network::MidiNetworkHostRemoteClientSettingsConfig>())
            {
                requiredEntryPaths.push_back({
                    MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY,
                    MIDI_CONFIG_JSON_NETWORK_MIDI_HOSTS_KEY,
                    internal::GuidToString(networkRemoteClientSettings.HostId()) });
            }
            else if (auto const rtpRemoteClientSettings = configUpdate.try_as<rtp::MidiRtpHostRemoteClientSettingsConfig>())
            {
                requiredEntryPaths.push_back({
                    MIDI_CONFIG_JSON_ENDPOINT_COMMON_CREATE_KEY,
                    MIDI_CONFIG_JSON_RTP_MIDI_HOSTS_KEY,
                    internal::GuidToString(rtpRemoteClientSettings.HostId()) });
            }

            return InternalSaveUpdate(configUpdate.TransportId(), configUpdate.ConfigJson(), requiredEntryPaths);
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception saving transport configuration.");

            auto response = winrt::make_self<MidiServiceConfigSaveResponse>();

            if (response == nullptr)
            {
                return nullptr;
            }

            response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorUnexpected);
            return *response;
        }
    }

#ifdef _DEBUG
    winrt::hstring MidiServiceTransportPluginConfigManager::ConfigFilePathOverride() noexcept
    {
        return winrt::hstring{ MidiConfigFile::GetPathOverride() };
    }

    _Use_decl_annotations_
    void MidiServiceTransportPluginConfigManager::ConfigFilePathOverride(winrt::hstring const& value) noexcept
    {
        MidiConfigFile::SetPathOverride(std::wstring{ value });
    }
#endif

    winrt::hstring MidiServiceTransportPluginConfigManager::ConfigFilePath() noexcept
    {
        return winrt::hstring{ MidiConfigFile::ResolvePath() };
    }

    svc::MidiServiceConfigSaveResponse MidiServiceTransportPluginConfigManager::EnsureConfigurationFile() noexcept
    {
        auto response = winrt::make_self<MidiServiceConfigSaveResponse>();

        if (response == nullptr)
        {
            return nullptr;
        }

        try
        {
            auto const outcome = MidiConfigFile::EnsureExists();

            response->InternalSetResult(outcome.Result);
            response->InternalSetConfigFilePath(outcome.ConfigFilePath);

            if (outcome.Result != svc::MidiServiceConfigSaveResult::Success)
            {
                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Could not register a configuration file for this PC", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingUInt32(static_cast<uint32_t>(outcome.Result), "save result")
                );
            }

            return *response;
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception ensuring the configuration file.");

            response->InternalSetResult(svc::MidiServiceConfigSaveResult::ErrorUnexpected);
            return *response;
        }
    }
}


namespace winrt::Windows::Devices::Midi2::ServiceConfig::implementation
{
    _Use_decl_annotations_
    json::JsonObject MidiServiceTransportPluginConfigManager::InternalSendConfigJsonAndGetResponse(
        winrt::guid const& transportId, 
        json::JsonObject const& configObject
    ) noexcept
    {
        // default to failed
        auto response = internal::BuildConfigurationResponseObject(false);

        try
        {

            auto iid = __uuidof(IMidiTransportConfigurationManager);
            winrt::com_ptr<IMidiTransportConfigurationManager> configManager;

            auto serviceTransport = winrt::create_instance<IMidiTransport>(__uuidof(Midi2MidiSrvTransport), CLSCTX_ALL);

            if (serviceTransport)
            {
                auto activateConfigManagerResult = serviceTransport->Activate(iid, (void**)&configManager);

                if (FAILED(activateConfigManagerResult) || configManager == nullptr)
                {
                    LOG_IF_FAILED(activateConfigManagerResult);   // this also generates a fallback error with file and line number info

                    TraceLoggingWrite(
                        Midi2SdkTelemetryProvider::Provider(),
                        MIDI_SDK_TRACE_EVENT_ERROR,
                        TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                        TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                        TraceLoggingWideString(L"Config manager activation failed with hresult or null config manager", MIDI_SDK_TRACE_MESSAGE_FIELD),
                        TraceLoggingHResult(activateConfigManagerResult, MIDI_SDK_TRACE_HRESULT_FIELD)
                        );

                    return response;
                }

                auto initializeResult = configManager->Initialize(transportId, nullptr, nullptr);

                if (FAILED(initializeResult))
                {
                    LOG_IF_FAILED(initializeResult);   // this also generates a fallback error with file and line number info

                    TraceLoggingWrite(
                        Midi2SdkTelemetryProvider::Provider(),
                        MIDI_SDK_TRACE_EVENT_ERROR,
                        TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                        TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                        TraceLoggingWideString(L"Failed to initialize config manager", MIDI_SDK_TRACE_MESSAGE_FIELD),
                        TraceLoggingHResult(initializeResult, MIDI_SDK_TRACE_HRESULT_FIELD)
                    );

                    // return a fail result
                    return response;
                }

                auto jsonPayload = configObject.Stringify();

                LPWSTR rpcResponseString{ nullptr };

                // send up the payload
                auto callStatus = configManager->UpdateConfiguration(
                    jsonPayload.c_str(), 
                    &rpcResponseString
                );

                // the service allocated this with CoTaskMemAlloc. Owning it here covers every
                // exit path, including the one where the string is present but empty.
                wil::unique_cotaskmem_string const ownedRpcResponseString{ rpcResponseString };


                if (SUCCEEDED(callStatus) && rpcResponseString != nullptr && wcslen(rpcResponseString) > 0)
                {
                    winrt::hstring hstr{ rpcResponseString };

                    json::JsonObject responseObject = json::JsonObject::Parse(hstr);

                    if (responseObject != nullptr)
                    {
                        // returns the JSON we parsed from the service response
                        return responseObject;
                    }
                    else
                    {
                        // failed

                        LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

                        TraceLoggingWrite(
                            Midi2SdkTelemetryProvider::Provider(),
                            MIDI_SDK_TRACE_EVENT_ERROR,
                            TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                            TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                            TraceLoggingWideString(L"Unable to read response object from string", MIDI_SDK_TRACE_MESSAGE_FIELD)
                        );

                        return response;
                    }
                }
                else if (rpcResponseString != nullptr && wcslen(rpcResponseString) > 0)
                {
                    // the service calls return E_FAIL or other failure codes, and then still send 
                    // back the reason in the response. This is technically incorrect, but already 
                    // in production,so need to handle it here

                    winrt::hstring hstr{ rpcResponseString };

                    TraceLoggingWrite(
                        Midi2SdkTelemetryProvider::Provider(),
                        MIDI_SDK_TRACE_EVENT_INFO,
                        TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                        TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                        TraceLoggingWideString(L"Response received from transport", MIDI_SDK_TRACE_MESSAGE_FIELD),
                        TraceLoggingWideString(hstr.c_str(), "response string")
                    );

                    json::JsonObject responseObject = json::JsonObject::Parse(hstr);

                    if (responseObject != nullptr)
                    {
                        // returns the JSON we parsed from the service response
                        return responseObject;
                    }
                    else
                    {
                        // failed

                        LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

                        TraceLoggingWrite(
                            Midi2SdkTelemetryProvider::Provider(),
                            MIDI_SDK_TRACE_EVENT_ERROR,
                            TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                            TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                            TraceLoggingWideString(L"Unable to read response object from string", MIDI_SDK_TRACE_MESSAGE_FIELD),
                            TraceLoggingWideString(hstr.c_str(), "response string")
                        );

                        return response;
                    }

                }
                else
                {
                    // failed

                    LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

                    TraceLoggingWrite(
                        Midi2SdkTelemetryProvider::Provider(),
                        MIDI_SDK_TRACE_EVENT_ERROR,
                        TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                        TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                        TraceLoggingWideString(L"Service config call failed", MIDI_SDK_TRACE_MESSAGE_FIELD),
                        TraceLoggingHResult(callStatus, "hresult"),
                        TraceLoggingWideString(rpcResponseString, "service response string")
                    );

                    return response;
                }
            }
            else
            {
                // failed
                LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Failed to create service transport", MIDI_SDK_TRACE_MESSAGE_FIELD)
                );

                return response;
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error sending config json and getting response.");
            return response;
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception sending config json and getting response.");
            return response;
        }

    }



    _Use_decl_annotations_
    svc::MidiServiceConfigResponse MidiServiceTransportPluginConfigManager::SendUpdate(
        svc::IMidiServiceTransportPluginConfig const& configUpdate) noexcept
    {
        auto response = winrt::make_self<MidiServiceConfigResponse>();

        if (configUpdate == nullptr)
        {
            LOG_IF_FAILED(E_INVALIDARG);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Configuration object is null", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );

            response->InternalSetStatus(svc::MidiServiceConfigResponseStatus::ErrorConfigJsonNullOrEmpty);
            return *response;
        }

        try
        {
            // A loopback update changes a saved entry. Sent as it is, the running transport would
            // read it as a request to create the loopback, so the manager applies it instead.
            if (auto const loopbackUpdate = configUpdate.try_as<loop::MidiLoopbackUpdateConfig>())
            {
                auto const result = loop::implementation::MidiLoopbackManager::UpdateLoopback(loopbackUpdate);

                return ResponseFromLoopbackUpdate(
                    result != nullptr && result.Success(),
                    result == nullptr ? 0 : static_cast<uint32_t>(result.ErrorCode()),
                    result == nullptr ? winrt::hstring{} : result.ErrorMessage());
            }

            if (auto const basicLoopbackUpdate = configUpdate.try_as<bloop::MidiBasicLoopbackUpdateConfig>())
            {
                auto const result = bloop::implementation::MidiBasicLoopbackManager::UpdateLoopback(basicLoopbackUpdate);

                return ResponseFromLoopbackUpdate(
                    result != nullptr && result.Success(),
                    result == nullptr ? 0 : static_cast<uint32_t>(result.ErrorCode()),
                    result == nullptr ? winrt::hstring{} : result.ErrorMessage());
            }
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception applying a loopback update.");

            response->InternalSetStatus(svc::MidiServiceConfigResponseStatus::ErrorProcessingConfigJson);
            return *response;
        }

        return SendUpdate(configUpdate.TransportId(), configUpdate.ConfigJson());

    }

    _Use_decl_annotations_
    svc::MidiServiceConfigResponse MidiServiceTransportPluginConfigManager::SendUpdate(
        winrt::guid const& transportId,
        json::JsonObject const& fullConfigObject) noexcept
    {
        TraceLoggingWrite(
            Midi2SdkTelemetryProvider::Provider(),
            MIDI_SDK_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
            TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
            TraceLoggingWideString(L"Enter", MIDI_SDK_TRACE_MESSAGE_FIELD),
            TraceLoggingGuid(transportId, "transport id")
        );

        auto response = winrt::make_self<MidiServiceConfigResponse>();

        if (response == nullptr)
        {
            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Unable to create response object", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingGuid(transportId, "transport id")
            );
            return nullptr;
        }

        try
        {
            if (fullConfigObject == nullptr)
            {
                LOG_IF_FAILED(E_INVALIDARG);   // this also generates a fallback error with file and line number info

                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Configuration object SettingsJson is null", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingGuid(transportId, "transport id")
                );

                response->InternalSetStatus(svc::MidiServiceConfigResponseStatus::ErrorProcessingConfigJson);
                return *response;
            }

            auto responseJsonObject = InternalSendConfigJsonAndGetResponse(
                transportId,
                InternalEnsureTransportWrapper(transportId, fullConfigObject)
            );

            if (responseJsonObject == nullptr)
            {
                response->InternalSetStatus(svc::MidiServiceConfigResponseStatus::ErrorProcessingConfigJson);

                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Failed to update transport. Error processing config json", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingGuid(transportId, "transport id")
                );

                return *response;
            }

            auto success = responseJsonObject.GetNamedBoolean(MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_SUCCESS_PROPERTY_KEY, false);


            if (success)
            {
                response->InternalSetServiceSuccess(responseJsonObject);

                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_INFO,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Succeeded", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingGuid(transportId, "transport id")
                );

                return *response;
            }
            else
            {
                response->InternalSetServiceError(
                    static_cast<uint32_t>(responseJsonObject.GetNamedNumber(MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_ERROR_CODE_PROPERTY_KEY, 0)),
                    responseJsonObject.GetNamedString(MIDI_CONFIG_JSON_CONFIGURATION_RESPONSE_MESSAGE_PROPERTY_KEY, L""),
                    responseJsonObject
                );

                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                    TraceLoggingPointer(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Failed to update transport. Error from service", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingUInt32(response->ServiceErrorCode(), "service error code"),
                    TraceLoggingWideString(response->ServiceErrorMessage().c_str(), "service message"),
                    TraceLoggingGuid(transportId, "transport id")
                );

                return *response;
            }
        }
        catch (winrt::hresult_error ex)
        {
            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Failed to update transport. hresult exception", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(ex.code(), "hresult"),
                TraceLoggingWideString(ex.message().c_str(), "error message"),
                TraceLoggingGuid(transportId, "transport id")
            );

            return *response;
        }
    }

    _Use_decl_annotations_
    svc::MidiServiceConfigResponse MidiServiceTransportPluginConfigManager::SendCommand(
        svc::MidiServiceTransportCommand const& command) noexcept
    {
        try
        {
            return SendUpdate(command.TransportId(), command.ConfigJson());
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error sending transport command.");
            return nullptr;
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception sending transport command.");
            return nullptr;
        }
    }


    _Use_decl_annotations_
    collections::IVectorView<svc::MidiServiceEndpointCustomization> MidiServiceTransportPluginConfigManager::GetEndpointCustomizations(
        winrt::guid const& transportId) noexcept
    {
        auto results = winrt::single_threaded_vector<svc::MidiServiceEndpointCustomization>();

        try
        {
            // The verb arrives up to 45 days after the tool which calls it, so the capability is
            // what decides, never a version check.
            if (!QueryCapability(transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_LIST_ENDPOINT_CUSTOMIZATIONS))
            {
                return results.GetView();
            }

            svc::MidiServiceTransportCommand command(transportId);
            command.Verb(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_LIST_ENDPOINT_CUSTOMIZATIONS);

            auto const response = SendCommand(command);

            if (response == nullptr ||
                response.Status() != svc::MidiServiceConfigResponseStatus::Success ||
                response.ResponseJson() == nullptr)
            {
                return results.GetView();
            }

            auto const entries = response.ResponseJson().GetNamedArray(
                MIDI_CONFIG_JSON_ENDPOINT_CUSTOMIZATIONS_RESPONSE_ARRAY_KEY, nullptr);

            if (entries == nullptr)
            {
                return results.GetView();
            }

            for (uint32_t i = 0; i < entries.Size(); i++)
            {
                auto const entry = entries.GetObjectAt(i);

                if (entry == nullptr)
                {
                    continue;
                }

                auto customization = winrt::make_self<implementation::MidiServiceEndpointCustomization>();

                customization->InternalInitializeFromJson(transportId, entry);

                results.Append(*customization);
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error listing endpoint customizations.");
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception listing endpoint customizations.");
        }

        return results.GetView();
    }


    collections::IVectorView<svc::MidiServiceEndpointCustomization> MidiServiceTransportPluginConfigManager::GetEndpointCustomizations() noexcept
    {
        auto results = winrt::single_threaded_vector<svc::MidiServiceEndpointCustomization>();

        try
        {
            for (auto const& transport : rpt::MidiReporting::GetInstalledTransportPlugins())
            {
                for (auto const& customization : GetEndpointCustomizations(transport.TransportId()))
                {
                    results.Append(customization);
                }
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error listing endpoint customizations for all transports.");
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception listing endpoint customizations for all transports.");
        }

        return results.GetView();
    }



    _Use_decl_annotations_
    bool MidiServiceTransportPluginConfigManager::QueryCapability(
        winrt::guid const& transportId,
        winrt::hstring const& capabilityQueryKey) noexcept
    {
        try
        {
            svc::MidiServiceTransportCommand cmd(transportId);
            cmd.Verb(svc::MidiServiceTransportCommonCommands::QueryCapabilities());

            auto serviceResponse = svc::MidiServiceTransportPluginConfigManager::SendCommand(cmd);

            if (serviceResponse.Status() == svc::MidiServiceConfigResponseStatus::Success)
            {
                auto capabilitiesJson = serviceResponse.ResponseJson().GetNamedObject(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_QUERY_CAPABILITIES);

                if (capabilitiesJson.HasKey(capabilityQueryKey))
                {
                    auto supportsCapability = capabilitiesJson.GetNamedBoolean(capabilityQueryKey);

                    return supportsCapability;
                }
            }
            else
            {
                // transport doesn't support command query. 
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error from QueryCapability.");
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception from QueryCapability.");
        }

        return false;
    }



    collections::IMapView<winrt::hstring, bool> MidiServiceTransportPluginConfigManager::QueryAllCapabilities(
        _In_ winrt::guid const& transportId)
    {
        auto capabilitiesMap = single_threaded_map<winrt::hstring, bool>();

        try
        {
            svc::MidiServiceTransportCommand cmd(transportId);
            cmd.Verb(svc::MidiServiceTransportCommonCommands::QueryCapabilities());

            auto serviceResponse = svc::MidiServiceTransportPluginConfigManager::SendCommand(cmd);

            if (serviceResponse.Status() == svc::MidiServiceConfigResponseStatus::Success)
            {
                auto capabilitiesJson = serviceResponse.ResponseJson().GetNamedObject(MIDI_CONFIG_JSON_TRANSPORT_COMMAND_QUERY_CAPABILITIES);

                for (auto const& capability : capabilitiesJson)
                {
                    auto key = capability.Key();
                    auto value = capability.Value().GetBoolean();

                    capabilitiesMap.Insert(key, value);
                }
            }
            else
            {
                // transport doesn't support command query. 
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(nullptr, ex, L"hresult error from QueryAllCapabilities.");
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(nullptr, L"General exception from QueryAllCapabilities.");
        }


        return capabilitiesMap.GetView();

    }




}
