// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "stdafx.h"
#include "ump_iterator.h"
#include "Feature_Servicing_MIDI2ProtocolNegotiationDeadlock.h"
#include "Feature_Servicing_MIDI2StreamTextUtf8.h"
#include "Feature_Servicing_MIDI2ComponentSignatureCache.h"
#include "Feature_Servicing_MIDI2StreamConfigurationFromEndpoint.h"
#include "Feature_Servicing_MIDI2BluetoothMidiConformance.h"

namespace
{
    // Midi2BluetoothMidiTransport.idl. The transport can be installed separately from the service.
    constexpr GUID BluetoothMidiTransportId{ 0x5dc87270, 0xf318, 0x4838, { 0xa4, 0xf9, 0x6a, 0xad, 0xc6, 0x3e, 0x92, 0x5f } };
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::Initialize(
    GUID sessionId,
    GUID transportId,
    LPCWSTR endpointDeviceInterfaceId,
    std::shared_ptr<CMidiClientManager>& clientManager,
    std::shared_ptr<CMidiDeviceManager>& deviceManager,
    std::shared_ptr<CMidiSessionTracker>& sessionTracker
)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDeviceInterfaceId, MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );


    DWORD discoveryTimeoutMS{ MIDI_DISCOVERY_TIMEOUT_DEFAULT_VALUE };
    if (SUCCEEDED(wil::reg::get_value_dword_nothrow(HKEY_LOCAL_MACHINE, MIDI_ROOT_REG_KEY, MIDI_DISCOVERY_TIMEOUT_REG_VALUE, &discoveryTimeoutMS)))
    {
        discoveryTimeoutMS = max(discoveryTimeoutMS, MIDI_DISCOVERY_TIMEOUT_MINIMUM_VALUE);
        discoveryTimeoutMS = min(discoveryTimeoutMS, MIDI_DISCOVERY_TIMEOUT_MAXIMUM_VALUE);

        m_discoveryTimeoutMS = discoveryTimeoutMS;
    }
    else
    {
        // default discovery to enabled if the reg key is inaccessible in some way
        m_discoveryTimeoutMS = MIDI_DISCOVERY_TIMEOUT_DEFAULT_VALUE;
    }


    m_transportId = transportId;
    m_sessionId = sessionId;
    m_endpointDeviceInterfaceId = internal::NormalizeEndpointInterfaceIdWStringCopy(endpointDeviceInterfaceId);

    m_clientManager = clientManager;
    m_deviceManager = deviceManager;
    m_sessionTracker = sessionTracker;

    m_clientProcessId = GetCurrentProcessId();

    RETURN_IF_FAILED(m_endProcessing.create(wil::EventOptions::ManualReset));

    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Initialize complete", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(endpointDeviceInterfaceId, MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    return S_OK;
}




_Use_decl_annotations_
DEVPROPKEY
CMidiEndpointProtocolWorker::FunctionBlockPropertyKeyFromNumber(
    uint8_t functionBlockNumber
)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    DEVPROPKEY key{};
    GUID propertyId{};

    if (functionBlockNumber < MIDI_MAX_FUNCTION_BLOCKS)
    {
        if (SUCCEEDED(::CLSIDFromString(MIDI_STRING_PKEY_GUID, &propertyId)))
        {
            key.fmtid = propertyId;
            key.pid = MIDI_FUNCTION_BLOCK_PROPERTY_INDEX_START + functionBlockNumber;
        }
        else
        {
            TraceLoggingWrite(
                MidiSrvTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"CLSIDFromString failed for Function Block Property Key", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
            );
        }
    }

    return key;
}

_Use_decl_annotations_
DEVPROPKEY
CMidiEndpointProtocolWorker::FunctionBlockNamePropertyKeyFromNumber(
    uint8_t functionBlockNumber
)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    DEVPROPKEY key{};
    GUID propertyId{};

    if (functionBlockNumber < MIDI_MAX_FUNCTION_BLOCKS)
    {
        if (SUCCEEDED(::CLSIDFromString(MIDI_STRING_PKEY_GUID, &propertyId)))
        {
            key.fmtid = propertyId;
            key.pid = MIDI_FUNCTION_BLOCK_NAME_PROPERTY_INDEX_START + functionBlockNumber;
        }
    }

    return key;
}




_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::Start(
    ENDPOINTPROTOCOLNEGOTIATIONPARAMS negotiationParams
)
{
    auto lock = m_lock.lock();

    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    if (m_endProcessing.is_signaled())
    {
        return S_OK;
    }

    m_inInitialFunctionBlockDiscovery = true;

    // these are defaults, but discovery will tell us what we can really do here.
    m_preferToSendJRTimestampsToEndpoint = negotiationParams.PreferToSendJitterReductionTimestampsToEndpoint;
    m_preferToReceiveJRTimestampsFromEndpoint = negotiationParams.PreferToReceiveJitterReductionTimestampsFromEndpoint;
    m_preferredMidiProtocol = negotiationParams.PreferredMidiProtocol;

    // We continue listening for and updating metadata even after we return.
    // We don't raise any changed events here. Instead, anyone interested in getting
    // changes after the initial negotiation can use a device watcher on that device
    // and react to our stored property changes. This also helps prevent any races.

    try
    {
        // we do this here instead of in initialize so this is created on the worker thread
        if (!m_midiBidiDevice)
        {
            wil::com_ptr_nothrow<IMidiTransport> serviceTransport{ nullptr };

            // we only support UMP data format for protocol negotiation
            TRANSPORTCREATIONPARAMS transportCreationParams{ };
            transportCreationParams.MessageOptions = MessageOptionFlags_None;
            transportCreationParams.DataFormat = MidiDataFormats::MidiDataFormats_UMP;
            transportCreationParams.CallingComponent = MIDISRV_APIID;

            DWORD mmcssTaskId{ 0 };
            LONGLONG context{ 0 };

            // this is not a good idea, but we don't have a reference to the COM lib here
            GUID midi2MidiSrvTransportIID = internal::StringToGuid(L"{2BA15E4E-5417-4A66-85B8-2B2260EFBC84}");

            if (Feature_Servicing_MIDI2ComponentSignatureCache::IsEnabled())
            {
                RETURN_IF_FAILED(internal::IsComponentPermittedWithCaching(midi2MidiSrvTransportIID));
            }
            else
            {
                // componentFileLock pins the verified DLL across the CoCreateInstance below.
                wil::unique_hfile componentFileLock;
                RETURN_IF_FAILED(internal::IsComponentPermitted(midi2MidiSrvTransportIID, componentFileLock));
            }
            RETURN_IF_FAILED(CoCreateInstance((IID)midi2MidiSrvTransportIID, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&serviceTransport)));
            RETURN_IF_NULL_ALLOC(serviceTransport);

            // create the bidi device
            RETURN_IF_FAILED(serviceTransport->Activate(__uuidof(IMidiBidirectional), (void**)&m_midiBidiDevice));
            RETURN_IF_NULL_ALLOC(m_midiBidiDevice);

            RETURN_IF_FAILED(m_midiBidiDevice->Initialize(
                (LPCWSTR)(m_endpointDeviceInterfaceId.c_str()),
                &transportCreationParams,
                &mmcssTaskId,
                (IMidiCallback*)(this),
                context,
                m_sessionId
            ));

            TraceLoggingWrite(
                MidiSrvTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Protocol negotiation connection created", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
            );
        }

        // add this connection to the session tracker. The manager already logged the overall session
        //LOG_IF_FAILED(m_sessionTracker->AddClientEndpointConnection(
        //    m_sessionId,
        //    m_deviceInterfaceId.c_str(),
        //    (MidiClientHandle)nullptr));

        if (!m_allInitialDiscoveryAndNegotiationMessagesReceived.is_valid())
        {
            RETURN_IF_FAILED(m_allInitialDiscoveryAndNegotiationMessagesReceived.create(wil::EventOptions::ManualReset));
        }


        m_declaredFunctionBlockCount = 0;

        m_functionBlocks.clear();
        m_functionBlockNames.clear();
        m_endpointName.clear();
        m_productInstanceId.clear();

        m_alreadyTriedToNegotiationOnce = false;

        if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
        {
            if (m_transportId == BluetoothMidiTransportId)
            {
                m_taskEndpointInfoReceived = false;
                m_pendingBluetoothConfiguration.reset();
            }
        }
        else
        {
            // No pending configuration.
        }

        // The transport callback thread now also acquires m_lock to safely
        // update the function block maps. Holding m_lock across the discovery
        // and end-processing waits below would deadlock with that callback
        // thread, so release it here now that the protected init/reset is done.
        lock.reset();
            
        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Requesting discovery information", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        // start initial negotiation. Return when timed out or when we have all the requested info.
        LOG_IF_FAILED(RequestAllEndpointDiscoveryInformation());

        if (Feature_Servicing_MIDI2ProtocolNegotiationDeadlock::IsEnabled())
        {
            if (!Feature_Servicing_MIDI2ComponentSignatureCache::IsEnabled())
            {
                // Everything from here on blocks, and none of it mutates state Shutdown() touches,
                // so the lock is dropped rather than held for the life of the worker.
                lock.reset();
            }

            // Waking on m_endProcessing as well is the point. Shutdown() signals it before it
            // takes m_lock, but the old code was parked on the discovery event alone, so a
            // teardown arriving mid-discovery had to wait out the entire timeout first.
            HANDLE waits[]{ m_allInitialDiscoveryAndNegotiationMessagesReceived.get(), m_endProcessing.get() };

            WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, m_discoveryTimeoutMS);

            if (m_endProcessing.is_signaled())
            {
                return S_OK;
            }
        }
        else
        {
            // hang out until all info comes in or we time out
            m_allInitialDiscoveryAndNegotiationMessagesReceived.wait(m_discoveryTimeoutMS);
        }

        RETURN_IF_FAILED(UpdateAllFunctionBlockPropertiesIfComplete());

        // after timing out, or receiving everything, we set the Discovery Complete property
        {
            if (Feature_Servicing_MIDI2ComponentSignatureCache::IsEnabled())
            {
                // m_inInitialFunctionBlockDiscovery is read on the transport callback thread,
                // so publish this transition under m_lock (the broad lock was already released above).
                auto reLock = m_lock.lock();
                m_inInitialFunctionBlockDiscovery = false;
            }
            else
            {
                // m_inInitialFunctionBlockDiscovery is read on the transport callback thread,
                // so publish this transition under m_lock (the broad lock was already released above).
                auto reLock = m_lock.lock();
                m_inInitialFunctionBlockDiscovery = false;
            }
        }

        RETURN_IF_FAILED(SetDiscoveryCompleteProperty());



        // we just hang out until endProcessing is set.
        m_endProcessing.wait();

        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"EndProcessing fired. Ending worker thread.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        return S_OK;
           
    }
    CATCH_RETURN();
}


HRESULT 
CMidiEndpointProtocolWorker::SetDiscoveryCompleteProperty()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    // this function is called when discovery has completed or timed out
    
    DEVPROP_BOOLEAN devPropTrue = DEVPROP_TRUE;

    DEVPROPERTY props[] =
    {
        {{ PKEY_MIDI_EndpointDiscoveryProcessComplete, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_BOOLEAN, static_cast<DEVPROP_BOOLEAN>(sizeof(DEVPROP_BOOLEAN)), (PVOID)(&devPropTrue) },
    };

    RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

    return S_OK;
}

HRESULT
CMidiEndpointProtocolWorker::CheckIfDiscoveryComplete()
{
    if (m_taskEndpointInfoReceived &&
        m_taskEndpointNameReceived &&
/*      m_taskEndpointProductInstanceIdReceived && */
/*      m_taskDeviceIdentityReceived && */
        m_functionBlocks.size() == m_declaredFunctionBlockCount &&
        m_functionBlockNames.size() == m_declaredFunctionBlockCount)
    {
        if (!m_allInitialDiscoveryAndNegotiationMessagesReceived.is_signaled())
        {
            m_allInitialDiscoveryAndNegotiationMessagesReceived.SetEvent();
        }
    }

    return S_OK;
}



_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::Callback(
    MessageOptionFlags,
    PVOID data,
    UINT size,
    LONGLONG position,
    LONGLONG context)
{
    
    //TraceLoggingWrite(
    //    MidiSrvTelemetryProvider::Provider(),
    //    MIDI_TRACE_EVENT_WARNING,
    //    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
    //    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
    //    TraceLoggingPointer(this, "this"),
    //    TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
    //    TraceLoggingWideString(m_deviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    //);


    if (m_endProcessing.is_signaled()) return S_OK;

    UNREFERENCED_PARAMETER(position);
    UNREFERENCED_PARAMETER(context);

    RETURN_HR_IF_NULL(E_INVALIDARG, data);

    auto lock = m_lock.lock();

    internal::UmpBufferIterator bufferIterator(
        static_cast<uint32_t*>(data), 
        size / sizeof(uint32_t)
        );

    for (auto it = bufferIterator.begin(); it < bufferIterator.end(); ++it)
    {
        if (it.CurrentMessageWordCount() == 4 && it.CurrentMessageType() == MIDI_STREAM_MESSAGE_UMP_MESSAGE_TYPE)
        {
            internal::PackedUmp128 ump;

            TraceLoggingWrite(
                MidiSrvTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_INFO,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingPointer(this, "this"),
                TraceLoggingWideString(L"Stream message received.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
            );

            if (internal::FillPackedUmp128FromBytePointer(
                (uint8_t*)it.get(),
                it.CurrentMessageWordCount() * sizeof(uint32_t),
                ump
            ))

            {
                auto messageStatus = internal::GetStatusFromStreamMessageFirstWord(ump.word0);

                switch (messageStatus)
                {
                case MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_INFO_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessEndpointInfoNotificationMessage(ump));
                    break;

                case MIDI_STREAM_MESSAGE_STATUS_DEVICE_IDENTITY_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessDeviceIdentityNotificationMessage(ump));
                    break;

                case MIDI_STREAM_MESSAGE_STATUS_STREAM_CONFIGURATION_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessStreamConfigurationRequest(ump));
                    break;

                case MIDI_STREAM_MESSAGE_STATUS_FUNCTION_BLOCK_INFO_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessFunctionBlockInfoNotificationMessage(ump));
                    break;

                case MIDI_STREAM_MESSAGE_STATUS_FUNCTION_BLOCK_NAME_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessFunctionBlockNameNotificationMessage(ump));
                    break;

                case MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_PRODUCT_INSTANCE_ID_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessProductInstanceIdNotificationMessage(ump));
                    break;

                case MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_NAME_NOTIFICATION:
                    RETURN_IF_FAILED(ProcessEndpointNameNotificationMessage(ump));
                    break;

                default:
                    // some other type F we don't understand. Just ignore
                    break;

                }

                LOG_IF_FAILED(CheckIfDiscoveryComplete());
            }
            else
            {
                TraceLoggingWrite(
                    MidiSrvTelemetryProvider::Provider(),
                    MIDI_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingPointer(this, "this"),
                    TraceLoggingWideString(L"Failed to parse stream message into UMP128.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                    TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
                );
            }
        }
    }

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessEndpointInfoNotificationMessage(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Received Endpoint Info Notification", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    // check protocol
    auto supportsMidi2 = internal::GetEndpointInfoNotificationMidi2ProtocolCapabilityFromSecondWord(ump.word1);
    auto supportsMidi1 = internal::GetEndpointInfoNotificationMidi1ProtocolCapabilityFromSecondWord(ump.word1);

    auto endpointTransmitsJR = internal::GetEndpointInfoNotificationTransmitJRTimestampCapabilityFromSecondWord(ump.word1);
    auto endpointReceivesJR = internal::GetEndpointInfoNotificationReceiveJRTimestampCapabilityFromSecondWord(ump.word1);

    bool functionBlocksAreStatic = internal::GetEndpointInfoNotificationStaticFunctionBlocksFlagFromSecondWord(ump.word1);
    uint8_t functionBlocksDeclaredCount = internal::GetEndpointInfoNotificationNumberOfFunctionBlocksFromSecondWord(ump.word1);

    if (!supportsMidi1 && m_preferredMidiProtocol == MIDI_PROP_CONFIGURED_PROTOCOL_MIDI1)
    {
        // endpoint doesn't support MIDI 1 protocol, so we will only negotiate MIDI 2
        m_preferredMidiProtocol = MIDI_PROP_CONFIGURED_PROTOCOL_MIDI2;
    }

    // this check is second so we fall back to MIDI 1 protocol if MIDI 2 isn't supported
    if (!supportsMidi2 && m_preferredMidiProtocol == MIDI_PROP_CONFIGURED_PROTOCOL_MIDI2)
    {
        // endpoint doesn't support MIDI 2 protocol, so we will only negotiate MIDI 1
        m_preferredMidiProtocol = MIDI_PROP_CONFIGURED_PROTOCOL_MIDI1;
    }

    // JR timestamp preferences
    if (!endpointTransmitsJR && m_preferToReceiveJRTimestampsFromEndpoint)
    {
        // endpoint doesn't transmit JR, so we won't request it
        m_preferToReceiveJRTimestampsFromEndpoint = false;
    }

    if (!endpointReceivesJR && m_preferToSendJRTimestampsToEndpoint)
    {
        // endpoint doesn't receive JR, so we won't request it
        m_preferToSendJRTimestampsToEndpoint = false;
    }


    if (m_inInitialFunctionBlockDiscovery)
    {
        // per-spec, these values are not allowed to change after initial discovery
        m_functionBlocksAreStatic = functionBlocksAreStatic;
        m_declaredFunctionBlockCount = functionBlocksDeclaredCount;
    }

    if (!m_inInitialFunctionBlockDiscovery && (m_declaredFunctionBlockCount != functionBlocksDeclaredCount))
    {
        // illegal to change count of function blocks after initial discovery

        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Illegal attempt to change function block count after initial discovery", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        return S_OK;
    }

    if (!m_inInitialFunctionBlockDiscovery && (m_functionBlocksAreStatic != functionBlocksAreStatic))
    {
        // illegal to change static/not-static property after initial discovery

        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Illegal attempt to change the static function block declaration after initial discovery", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );


        return S_OK;
    }

    RETURN_IF_FAILED(UpdateEndpointInfoProperties(ump));

    m_taskEndpointInfoReceived = true;

    if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
    {
        if (m_pendingBluetoothConfiguration)
        {
            auto configuration = *m_pendingBluetoothConfiguration;
            m_pendingBluetoothConfiguration.reset();
            RETURN_IF_FAILED(ProcessStreamConfigurationRequest(configuration));
        }
    }
    else
    {
        // Notifications are processed in arrival order.
    }

    // when we get the info notification during initial discovery, we request function blocks, too
    if (m_inInitialFunctionBlockDiscovery)
    {
        RETURN_IF_FAILED(RequestAllFunctionBlocks());
    }

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessDeviceIdentityNotificationMessage(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Received Device Identity Notification", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    LOG_IF_FAILED(UpdateDeviceIdentityProperty(ump));

    m_taskDeviceIdentityReceived = true;

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessFunctionBlockInfoNotificationMessage(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Received Function Block Info Notification", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    auto blockNumber = internal::GetFunctionBlockNumberFromInfoNotificationFirstWord(ump.word0);

    // after initial discovery, the function block count can't change, no matter
    // if static or not. Numbers must be 0 to CountFunctionBlocksDeclared-1

    if (!m_inInitialFunctionBlockDiscovery && m_functionBlocksAreStatic)
    {
        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Endpoint illegally tried change static function blocks", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        return S_OK;
    }

    if (m_inInitialFunctionBlockDiscovery && blockNumber < m_declaredFunctionBlockCount)
    {
        MidiFunctionBlockProperty prop = BuildFunctionBlockPropertyFromInfoNotificationMessage(ump);

        m_functionBlocks.insert_or_assign(prop.BlockNumber, prop);
    }
    else if (!m_inInitialFunctionBlockDiscovery && blockNumber < m_declaredFunctionBlockCount)
    {
        // normal update after initial discovery
        RETURN_IF_FAILED(UpdateFunctionBlockProperty(ump));
    }
    else if (!m_inInitialFunctionBlockDiscovery && blockNumber >= m_declaredFunctionBlockCount)
    {
        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Endpoint illegally tried to add more function blocks after initial discovery", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );
    }

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessFunctionBlockNameNotificationMessage(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Received Function Block Name Notification", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    //if (!m_inInitialFunctionBlockDiscovery && m_functionBlocksAreStatic)
    //{
    //    // we reject this function block because the initial ones were declared static,
    //    // meaning no changes are allowed
    //    return S_OK;
    //}

    uint8_t functionBlockNumber = MIDIWORDBYTE3(ump.word0);

    switch (internal::GetFormFromStreamMessageFirstWord(ump.word0))
    {
    case MIDI_STREAM_MESSAGE_MULTI_FORM_COMPLETE: // complete name in single message. Just update property
    {
        MidiFunctionBlockName name{ };

        if (Feature_Servicing_MIDI2StreamTextUtf8::IsEnabled())
        {
            name.Name = internal::TrimmedWStringCopy(DecodeAccumulatedStreamText(ParseStreamTextMessage(ump)));
        }
        else
        {
            name.Name = internal::TrimmedWStringCopy(ParseStreamTextMessage(ump));
        }

        name.IsComplete = true;

        m_functionBlockNames.insert_or_assign(functionBlockNumber, name);

        RETURN_IF_FAILED(UpdateFunctionBlockNameProperty(functionBlockNumber, name.Name));
    }
    break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_START: // start of multi-part name message. Overwrite any other name in the map
    {
        MidiFunctionBlockName name{ };

        //name.Name = internal::TrimmedWStringCopy(ParseStreamTextMessage(ump));
        name.Name = ParseStreamTextMessage(ump);
        name.IsComplete = false;

        m_functionBlockNames.insert_or_assign(functionBlockNumber, name);
    }
    break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_CONTINUE: //continuation of multi-part name message. Append to name in map
        if (m_functionBlockNames.find(functionBlockNumber) != m_functionBlockNames.end())
        {
            auto& name = m_functionBlockNames.find(functionBlockNumber)->second;
            name.Name += ParseStreamTextMessage(ump);

            m_functionBlockNames.insert_or_assign(functionBlockNumber, name);
        }
        else
        {
            // name isn't already in the map, so a start message was skipped. Don't append anything at all.
        }
        break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_END: // end of multi-part name message. Finish name and update property
        if (m_functionBlockNames.find(functionBlockNumber) != m_functionBlockNames.end())
        {
            auto& name = m_functionBlockNames.find(functionBlockNumber)->second;
            if (Feature_Servicing_MIDI2StreamTextUtf8::IsEnabled())
            {
                name.Name = internal::TrimmedWStringCopy(DecodeAccumulatedStreamText(name.Name + ParseStreamTextMessage(ump)));
            }
            else
            {
                name.Name = internal::TrimmedWStringCopy(name.Name + ParseStreamTextMessage(ump));
            }

            name.IsComplete = true;

            RETURN_IF_FAILED(UpdateFunctionBlockNameProperty(functionBlockNumber, name.Name));
        }
        else
        {
            // name isn't already in the map, so at least start message was skipped. Don't append anything at all.
        }
        break;

    default:
        // won't actually happen because the Form field is only 2 bits
        break;
    }

    return S_OK;
}



_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessProductInstanceIdNotificationMessage(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Received Product Instance Id Notification", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    switch (internal::GetFormFromStreamMessageFirstWord(ump.word0))
    {
    case MIDI_STREAM_MESSAGE_MULTI_FORM_COMPLETE: // complete name in single message. Just update property
        if (Feature_Servicing_MIDI2StreamTextUtf8::IsEnabled())
        {
            m_productInstanceId = internal::TrimmedWStringCopy(DecodeAccumulatedStreamText(ParseStreamTextMessage(ump)));
        }
        else
        {
            m_productInstanceId = internal::TrimmedWStringCopy(ParseStreamTextMessage(ump));
        }

        RETURN_IF_FAILED(UpdateEndpointProductInstanceIdProperty());

        m_taskEndpointProductInstanceIdReceived = true;
        break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_START: // start of multi-part name message. Overwrite any other name in the map
    {
        m_productInstanceId = ParseStreamTextMessage(ump);
    }
    break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_CONTINUE: //continuation of multi-part name message. Append to name in map
        if (!m_productInstanceId.empty())
        {
            m_productInstanceId += ParseStreamTextMessage(ump);
        }
        else
        {
            // name isn't already started, so a start message was skipped. Don't append anything at all.
        }
        break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_END: // end of multi-part name message. Finish name and update property
        if (!m_productInstanceId.empty())
        {
            if (Feature_Servicing_MIDI2StreamTextUtf8::IsEnabled())
            {
                m_productInstanceId = internal::TrimmedWStringCopy(DecodeAccumulatedStreamText(m_productInstanceId + ParseStreamTextMessage(ump)));
            }
            else
            {
                m_productInstanceId = internal::TrimmedWStringCopy(m_productInstanceId + ParseStreamTextMessage(ump));
            }

            RETURN_IF_FAILED(UpdateEndpointProductInstanceIdProperty());
            m_taskEndpointProductInstanceIdReceived = true;
        }
        else
        {
            // name isn't already started, so a start message was skipped. Don't append anything at all.
        }

        break;

    default:
        // won't actually happen because the Form field is only 2 bits
        break;
    }

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessEndpointNameNotificationMessage(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Received Endpoint Name Notification", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    switch (internal::GetFormFromStreamMessageFirstWord(ump.word0))
    {
    case MIDI_STREAM_MESSAGE_MULTI_FORM_COMPLETE: // complete name in single message. Just update property
        if (Feature_Servicing_MIDI2StreamTextUtf8::IsEnabled())
        {
            m_endpointName = internal::TrimmedWStringCopy(DecodeAccumulatedStreamText(ParseStreamTextMessage(ump)));
        }
        else
        {
            m_endpointName = internal::TrimmedWStringCopy(ParseStreamTextMessage(ump));
        }

        RETURN_IF_FAILED(UpdateEndpointNameProperty());
        m_taskEndpointNameReceived = true;
        break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_START: // start of multi-part name message. Overwrite any other name in the map
    {
        m_endpointName = ParseStreamTextMessage(ump);
    }
    break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_CONTINUE: //continuation of multi-part name message. Append to name in map
        if (!m_endpointName.empty())
        {
            m_endpointName += ParseStreamTextMessage(ump);
        }
        else
        {
            // name isn't already started, so a start message was skipped. Don't append anything at all.
        }
        break;

    case MIDI_STREAM_MESSAGE_MULTI_FORM_END: // end of multi-part name message. Finish name and update property
        if (!m_endpointName.empty())
        {
            if (Feature_Servicing_MIDI2StreamTextUtf8::IsEnabled())
            {
                m_endpointName = internal::TrimmedWStringCopy(DecodeAccumulatedStreamText(m_endpointName + ParseStreamTextMessage(ump)));
            }
            else
            {
                m_endpointName = internal::TrimmedWStringCopy(m_endpointName + ParseStreamTextMessage(ump));
            }

            RETURN_IF_FAILED(UpdateEndpointNameProperty());
            m_taskEndpointNameReceived = true;
        }
        else
        {
            // name isn't already started, so a start message was skipped. Don't append anything at all.
        }

        break;

    default:
        // won't actually happen because the Form field is only 2 bits
        break;
    }

    return S_OK;
}







_Use_decl_annotations_
std::wstring
CMidiEndpointProtocolWorker::DecodeAccumulatedStreamText(std::wstring const& accumulated)
{
    if (accumulated.empty())
    {
        return accumulated;
    }

    std::string bytes;
    bytes.reserve(accumulated.length());

    for (auto const c : accumulated)
    {
        bytes.push_back(static_cast<char>(c & 0xFF));
    }

    auto requiredLength = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.length()), nullptr, 0);

    if (requiredLength <= 0)
    {
        // Not valid UTF-8. The device is out of spec, but keeping the raw text is more useful to
        // a user than discarding the name.
        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Stream text is not valid UTF-8. Keeping it undecoded.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
        );

        return accumulated;
    }

    std::wstring decoded;
    decoded.resize(requiredLength);

    if (MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.length()),
            decoded.data(), requiredLength) <= 0)
    {
        return accumulated;
    }

    return decoded;
}


HRESULT
CMidiEndpointProtocolWorker::RequestAllFunctionBlocks()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    RETURN_HR_IF_NULL(E_POINTER, m_midiBidiDevice);

    // if we're not in initial discovery and the function blocks are static, we don't issue another request
    if (!m_inInitialFunctionBlockDiscovery && m_functionBlocksAreStatic)
    {
        return S_OK;
    }

    internal::PackedUmp128 ump{};

    // first word
    ump.word0 = internal::BuildFunctionBlockDiscoveryRequestFirstWord(
        MIDI_STREAM_MESSAGE_FUNCTION_BLOCK_REQUEST_ALL_FUNCTION_BLOCKS,
        MIDI_STREAM_MESSAGE_FUNCTION_BLOCK_REQUEST_MESSAGE_ALL_FILTER_FLAGS);

    // send it immediately
    RETURN_IF_FAILED(m_midiBidiDevice->SendMidiMessage(MessageOptionFlags_None, (byte*)&ump, (UINT)sizeof(ump), 0));

    return S_OK;
}

HRESULT
CMidiEndpointProtocolWorker::RequestAllEndpointDiscoveryInformation()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    if (Feature_Servicing_MIDI2ComponentSignatureCache::IsEnabled())
    {
        RETURN_HR_IF_NULL(E_POINTER, m_midiBidiDevice);
    }

    internal::PackedUmp128 ump{};

    // first word
    ump.word0 = internal::BuildEndpointDiscoveryRequestFirstWord(MIDI_PREFERRED_UMP_VERSION_MAJOR, MIDI_PREFERRED_UMP_VERSION_MINOR);

    // second word
    uint8_t filterBitmap = MIDI_ENDPOINT_DISCOVERY_MESSAGE_ALL_FILTER_FLAGS;
    internal::SetMidiWordMostSignificantByte4(ump.word1, filterBitmap);

    // This runs on the worker thread (from Start) after the broad lock has been
    // released, so m_midiBidiDevice can be reset concurrently by Shutdown(). Snapshot
    // it under m_lock and send through the local copy so the device can't be freed out
    // from under us. We deliberately do not hold m_lock across SendMidiMessage to avoid
    // deadlocking with the transport callback thread.
    wil::com_ptr_nothrow<IMidiBidirectional> midiBidiDevice;
    {
        auto lock = m_lock.lock();
        midiBidiDevice = m_midiBidiDevice;
    }

    RETURN_HR_IF_NULL(E_POINTER, midiBidiDevice);

    // send it immediately
    RETURN_IF_FAILED(midiBidiDevice->SendMidiMessage(MessageOptionFlags_None, (byte*)&ump, (UINT)sizeof(ump), 0));

    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Exit success", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::ProcessStreamConfigurationRequest(internal::PackedUmp128& ump)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    RETURN_HR_IF_NULL(E_POINTER, m_midiBidiDevice);

    if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
    {
        // Endpoint Info determines which JR directions we can request, even when the
        // Stream Configuration Notification arrives first.
        if (m_transportId == BluetoothMidiTransportId && !m_taskEndpointInfoReceived)
        {
            m_pendingBluetoothConfiguration = ump;
            return S_OK;
        }
    }
    else
    {
        // Negotiate immediately.
    }

    // see if all is what we want. If not, we'll send a request to change configuration.

    auto protocol = internal::GetStreamConfigurationNotificationProtocolFromFirstWord(ump.word0);
    auto endpointRxJR = internal::GetStreamConfigurationNotificationReceiveJRFromFirstWord(ump.word0);
    auto endpointTxJR = internal::GetStreamConfigurationNotificationTransmitJRFromFirstWord(ump.word0);

    // TODO: See bugs GH 279/280. We should only negotiate protocol if the device supports both m1 and m2.
    // if it only supports m1, we should stick with that. If only m2, we should stick with that.
    // but JR timestamps can still be negotiated

    if (protocol != m_preferredMidiProtocol ||
        endpointRxJR != m_preferToSendJRTimestampsToEndpoint ||
        endpointTxJR != m_preferToReceiveJRTimestampsFromEndpoint)
    {
        if (!m_alreadyTriedToNegotiationOnce)
        {
            internal::PackedUmp128 configurationRequestUmp{};

            configurationRequestUmp.word0 = internal::BuildStreamConfigurationRequestFirstWord(
                m_preferredMidiProtocol,
                m_preferToSendJRTimestampsToEndpoint,
                m_preferToReceiveJRTimestampsFromEndpoint);

            m_alreadyTriedToNegotiationOnce = true;

            // send it immediately
            RETURN_IF_FAILED(m_midiBidiDevice->SendMidiMessage(
                MessageOptionFlags_None, 
                (byte*)&configurationRequestUmp, 
                (UINT)sizeof(configurationRequestUmp), 
                0));

            return S_OK;
        }
        else
        {
            if (Feature_Servicing_MIDI2StreamConfigurationFromEndpoint::IsEnabled())
            {
                // The endpoint has answered the one request and still differs, so it declined at
                // least part of it. Its reply is final (UMP section 7.1.6), and its configuration
                // is the one in effect.
                LOG_IF_FAILED(UpdateStreamConfigurationProperties(ump));

                return S_OK;
            }
            else
            {
                //// we've already tried negotiating once. Don't do it again
                //m_taskFinalStreamNegotiationResponseReceived = true;

                internal::PackedUmp128 configurationNotificationUmp{};

                configurationNotificationUmp.word0 = internal::BuildStreamConfigurationNotificationFirstWord(
                    m_preferredMidiProtocol,
                    m_preferToReceiveJRTimestampsFromEndpoint,  // reversed from the request message. See spec
                    m_preferToSendJRTimestampsToEndpoint        // reversed from the request message. See spec
                );

                LOG_IF_FAILED(UpdateStreamConfigurationProperties(configurationNotificationUmp));

                RETURN_IF_FAILED(m_midiBidiDevice->SendMidiMessage(
                    MessageOptionFlags_None, 
                    (byte*)&configurationNotificationUmp, 
                    (UINT)sizeof(configurationNotificationUmp), 
                    0));
                
                return S_OK;
            }
        }
    }
    else
    {
        internal::PackedUmp128 configurationNotificationUmp{};

        configurationNotificationUmp.word0 = internal::BuildStreamConfigurationNotificationFirstWord(
            m_preferredMidiProtocol,
            m_preferToReceiveJRTimestampsFromEndpoint,  // reversed from the request message. See spec
            m_preferToSendJRTimestampsToEndpoint        // reversed from the request message. See spec
            );

        if (Feature_Servicing_MIDI2StreamConfigurationFromEndpoint::IsEnabled())
        {
            // The endpoint's own notification, so the JR flags are recorded from its side of the link.
            LOG_IF_FAILED(UpdateStreamConfigurationProperties(ump));
        }
        else
        {
            LOG_IF_FAILED(UpdateStreamConfigurationProperties(configurationNotificationUmp));
        }

        if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
        {
            // A BLE Central requests JR once even when the device already has the desired
            // settings. Record the matching configuration above in case the reply never comes.
            if (m_transportId == BluetoothMidiTransportId && !m_alreadyTriedToNegotiationOnce &&
                (m_preferToSendJRTimestampsToEndpoint || m_preferToReceiveJRTimestampsFromEndpoint))
            {
                internal::PackedUmp128 request{};
                request.word0 = internal::BuildStreamConfigurationRequestFirstWord(
                    m_preferredMidiProtocol,
                    m_preferToSendJRTimestampsToEndpoint,
                    m_preferToReceiveJRTimestampsFromEndpoint);

                m_alreadyTriedToNegotiationOnce = true;
                RETURN_IF_FAILED(m_midiBidiDevice->SendMidiMessage(
                    MessageOptionFlags_None, (byte*)&request, (UINT)sizeof(request), 0));
                return S_OK;
            }
        }
        else
        {
            // A matching configuration gets only a notification.
        }

        RETURN_IF_FAILED(m_midiBidiDevice->SendMidiMessage(
            MessageOptionFlags_None, 
            (byte*)&configurationNotificationUmp, 
            (UINT)sizeof(configurationNotificationUmp), 
            0));

        return S_OK;
    }
}


HRESULT
CMidiEndpointProtocolWorker::Shutdown()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    // signal to stop worker thread
    EndProcessing();

    // Capture the device under m_lock, then release the lock BEFORE calling
    // Shutdown() on it. The transport's Shutdown() drains in-flight callbacks,
    // and those callbacks (CMidiEndpointProtocolWorker::Callback) acquire m_lock.
    // Holding m_lock across Shutdown() would deadlock against a callback that has
    // already passed the m_endProcessing check and is blocked acquiring m_lock.
    wil::com_ptr_nothrow<IMidiBidirectional> midiBidiDevice;
    {
        auto lock = m_lock.lock();
        midiBidiDevice = std::move(m_midiBidiDevice);
    }

    if (midiBidiDevice)
    {
        LOG_IF_FAILED(midiBidiDevice->Shutdown());
    }

    //if (m_sessionTracker)
    //{
    //    LOG_IF_FAILED(m_sessionTracker->RemoveClientEndpointConnection(m_sessionId, m_clientProcessId, m_deviceInterfaceId.c_str(), (MidiClientHandle)nullptr));
    //}

    return S_OK;
}




// TODO: An optimization that will help prevent so many update notifications (which trigger device manager
// refresh, as well as client-side events) would be to build a complete update list when in the middle of
// initial discovery/negotiation and committing them only after that completes or times out.


HRESULT
CMidiEndpointProtocolWorker::UpdateEndpointNameProperty()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    auto cleanedValue{ internal::TrimmedWStringCopy(m_endpointName) + L"\0" };

    if (!cleanedValue.empty())
    {
        FILETIME currentTime;
        GetSystemTimePreciseAsFileTime(&currentTime);

        DEVPROPERTY props[] =
        {
            {{ PKEY_MIDI_EndpointProvidedName, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_STRING, static_cast<ULONG>((cleanedValue.length() + 1) * sizeof(WCHAR)), (PVOID)(cleanedValue.c_str()) },
            {{ PKEY_MIDI_EndpointProvidedNameLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },
        };

        RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

        // clear out any old value that's in there
        //m_endpointName.clear();

        return S_OK;
    }
    else
    {
        // TODO: Need to remove the property

        return S_OK;
    }
}

HRESULT
CMidiEndpointProtocolWorker::UpdateEndpointProductInstanceIdProperty()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );


    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);


    std::wstring cleanedValue{ internal::TrimmedWStringCopy(m_productInstanceId) + L"\0" };

    if (!cleanedValue.empty())
    {
        DEVPROPERTY props[] =
        {
            {{ PKEY_MIDI_EndpointProvidedProductInstanceId, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_STRING, static_cast<ULONG>((cleanedValue.length() + 1) * sizeof(WCHAR)), (PVOID)(cleanedValue.c_str()) },
            {{ PKEY_MIDI_EndpointProvidedProductInstanceIdLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },
        };

        RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

        // clear out any old value that's in there
        //m_productInstanceId.clear();

        return S_OK;
    }
    else
    {
        // Need to remove the property
        DEVPROPERTY props[] =
        {
            {{ PKEY_MIDI_EndpointProvidedProductInstanceId, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_EMPTY, 0, nullptr },
            {{ PKEY_MIDI_EndpointProvidedProductInstanceIdLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },
        };

        RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

        return S_OK;
    }
}


_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::UpdateFunctionBlockNameProperty(uint8_t functionBlockNumber, std::wstring name)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);

    std::wstring cleanedValue{ internal::TrimmedWStringCopy(name) + L"\0" };

    if (!cleanedValue.empty())
    {
        DEVPROPERTY props[] =
        {
            {{ FunctionBlockNamePropertyKeyFromNumber(functionBlockNumber), DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_STRING, static_cast<ULONG>((cleanedValue.length() + 1) * sizeof(WCHAR)), (PVOID)(cleanedValue.c_str()) },
            {{ PKEY_MIDI_FunctionBlocksLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },
        };

        RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));
    }
    else
    {
        // Need to remove the property
        DEVPROPERTY props[] =
        {
            {{ FunctionBlockNamePropertyKeyFromNumber(functionBlockNumber), DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_EMPTY, 0, nullptr },
            {{ PKEY_MIDI_FunctionBlocksLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },
        };

        RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));
    }

    return S_OK;
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::UpdateStreamConfigurationProperties(internal::PackedUmp128& endpointStreamConfigurationNotificationMessage)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);

    BYTE configuredProtocol = MIDIWORDBYTE3(endpointStreamConfigurationNotificationMessage.word0);

    DEVPROP_BOOLEAN configuredToSendJR = MIDIWORDBYTE4LOWBIT1(endpointStreamConfigurationNotificationMessage.word0) ? DEVPROP_TRUE : DEVPROP_FALSE;
    DEVPROP_BOOLEAN configuredToReceiveJR = MIDIWORDBYTE4LOWBIT2(endpointStreamConfigurationNotificationMessage.word0) ? DEVPROP_TRUE : DEVPROP_FALSE;

    DEVPROPERTY props[] =
    {
        {{ PKEY_MIDI_EndpointConfiguredToSendJRTimestamps, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(configuredToSendJR)), &configuredToSendJR },

        {{ PKEY_MIDI_EndpointConfiguredToReceiveJRTimestamps, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(configuredToReceiveJR)), &configuredToReceiveJR },

        {{ PKEY_MIDI_EndpointConfiguredProtocol, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BYTE, static_cast<ULONG>(sizeof(configuredProtocol)), &configuredProtocol },

        {{ PKEY_MIDI_EndpointConfigurationLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },

    };

    RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

    return S_OK;
}


// The device identity is a single message, so we don't keep a copy. Instead, we just do
// the parsing here and then update the property. We assume this has already been identified
// as a type=F, form=0, status=0x02 stream message
_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::UpdateDeviceIdentityProperty(internal::PackedUmp128& identityMessage)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    MidiDeviceIdentityProperty prop;

    prop.Reserved0 = MIDIWORDSHORT2(identityMessage.word0);

    prop.Reserved1 = internal::CleanupByte7(MIDIWORDBYTE1(identityMessage.word1));
    prop.ManufacturerSysExIdByte1 = internal::CleanupByte7(MIDIWORDBYTE2(identityMessage.word1));
    prop.ManufacturerSysExIdByte2 = internal::CleanupByte7(MIDIWORDBYTE3(identityMessage.word1));
    prop.ManufacturerSysExIdByte3 = internal::CleanupByte7(MIDIWORDBYTE4(identityMessage.word1));

    prop.DeviceFamilyLsb = internal::CleanupByte7(MIDIWORDBYTE1(identityMessage.word2));
    prop.DeviceFamilyMsb = internal::CleanupByte7(MIDIWORDBYTE2(identityMessage.word2));
    prop.DeviceFamilyModelNumberLsb = internal::CleanupByte7(MIDIWORDBYTE3(identityMessage.word2));
    prop.DeviceFamilyModelNumberMsb = internal::CleanupByte7(MIDIWORDBYTE4(identityMessage.word2));

    prop.SoftwareRevisionLevelByte1 = internal::CleanupByte7(MIDIWORDBYTE1(identityMessage.word3));
    prop.SoftwareRevisionLevelByte2 = internal::CleanupByte7(MIDIWORDBYTE2(identityMessage.word3));
    prop.SoftwareRevisionLevelByte3 = internal::CleanupByte7(MIDIWORDBYTE3(identityMessage.word3));
    prop.SoftwareRevisionLevelByte4 = internal::CleanupByte7(MIDIWORDBYTE4(identityMessage.word3));

    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);

    DEVPROPERTY props[] =
    {
        {{ PKEY_MIDI_DeviceIdentity, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BINARY, static_cast<ULONG>(sizeof(prop)), (PVOID)(&prop) },

        {{ PKEY_MIDI_DeviceIdentityLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },

    };

    RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

    return S_OK;
}


_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::UpdateEndpointInfoProperties(internal::PackedUmp128& endpointInfoNotificationMessage)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    BYTE umpVersionMajor = internal::GetEndpointInfoNotificationUmpVersionMajorFirstWord(endpointInfoNotificationMessage.word0);
    BYTE umpVersionMinor = internal::GetEndpointInfoNotificationUmpVersionMinorFirstWord(endpointInfoNotificationMessage.word0);
    BYTE functionBlockCount = internal::GetEndpointInfoNotificationNumberOfFunctionBlocksFromSecondWord(endpointInfoNotificationMessage.word1);

    DEVPROP_BOOLEAN functionBlocksAreStatic = internal::GetEndpointInfoNotificationStaticFunctionBlocksFlagFromSecondWord(endpointInfoNotificationMessage.word1) ? DEVPROP_TRUE : DEVPROP_FALSE;

    DEVPROP_BOOLEAN supportsMidi1Protocol = internal::GetEndpointInfoNotificationMidi1ProtocolCapabilityFromSecondWord(endpointInfoNotificationMessage.word1) ? DEVPROP_TRUE : DEVPROP_FALSE;
    DEVPROP_BOOLEAN supportsMidi2Protocol = internal::GetEndpointInfoNotificationMidi2ProtocolCapabilityFromSecondWord(endpointInfoNotificationMessage.word1) ? DEVPROP_TRUE : DEVPROP_FALSE;

    DEVPROP_BOOLEAN supportsSendingJR = internal::GetEndpointInfoNotificationTransmitJRTimestampCapabilityFromSecondWord(endpointInfoNotificationMessage.word1) ? DEVPROP_TRUE : DEVPROP_FALSE;
    DEVPROP_BOOLEAN supportsReceivingJR = internal::GetEndpointInfoNotificationReceiveJRTimestampCapabilityFromSecondWord(endpointInfoNotificationMessage.word1) ? DEVPROP_TRUE : DEVPROP_FALSE;

    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);


    DEVPROPERTY props[] =
    {
        {{ PKEY_MIDI_EndpointSupportsMidi2Protocol, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(supportsMidi2Protocol)), &supportsMidi2Protocol },

        {{ PKEY_MIDI_EndpointSupportsMidi1Protocol, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(supportsMidi1Protocol)), &supportsMidi1Protocol },

        {{ PKEY_MIDI_EndpointSupportsReceivingJRTimestamps, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(supportsReceivingJR)), &supportsReceivingJR },

        {{ PKEY_MIDI_EndpointSupportsSendingJRTimestamps, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(supportsSendingJR)), &supportsSendingJR },

        {{ PKEY_MIDI_EndpointUmpVersionMajor, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BYTE, static_cast<ULONG>(sizeof(umpVersionMajor)), &umpVersionMajor },

        {{ PKEY_MIDI_EndpointUmpVersionMinor, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BYTE, static_cast<ULONG>(sizeof(umpVersionMinor)), &umpVersionMinor },

        {{ PKEY_MIDI_FunctionBlockDeclaredCount, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BYTE, static_cast<ULONG>(sizeof(functionBlockCount)), &functionBlockCount },

        {{ PKEY_MIDI_FunctionBlocksAreStatic, DEVPROP_STORE_SYSTEM, nullptr },
            DEVPROP_TYPE_BOOLEAN, static_cast<ULONG>(sizeof(functionBlocksAreStatic)), &functionBlocksAreStatic },

        {{ PKEY_MIDI_EndpointInformationLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },

    };

    RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

    return S_OK;
}



HRESULT
CMidiEndpointProtocolWorker::UpdateAllFunctionBlockPropertiesIfComplete()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );

    // we only check blocks, not names, because names are optional
    // this may lead to a bit of a race, but it's the best we can do
    //if (m_functionBlocks.size() != m_declaredFunctionBlockCount)
    //{
    //    return S_OK;
    //}

    // this is for efficiency during initial discovery. This function is called when all 
    // function blocks have been received. It's possible not all names have been received
    // which is a bit of a pain, as that is an allowed outcome.

    std::vector<DEVPROPERTY> props{ };

    // Local, owned backing storage for the data referenced by 'props'. The DEVPROPERTY
    // entries hold raw pointers, so the data they point at must remain valid and stable
    // until UpdateEndpointProperties returns. We cannot point directly into m_functionBlocks
    // / m_functionBlockNames because those are mutated on the transport callback thread
    // (ProcessFunctionBlock*NotificationMessage), which would race with - and potentially
    // free out from under us (use-after-free) - the buffers referenced here. We reserve
    // up front so that push_back never reallocates and invalidates pointers already in 'props'.
    std::vector<MidiFunctionBlockProperty> functionBlockValues{ };
    std::vector<std::wstring> functionBlockNameValues{ };

    {
        // Hold the lock only while reading the shared maps and copying their contents
        // into local storage. We deliberately do not hold it across UpdateEndpointProperties.
        auto lock = m_lock.lock();

        functionBlockValues.reserve(m_functionBlocks.size());
        functionBlockNameValues.reserve(m_functionBlockNames.size());

        // add all function blocks
        for (auto const& fb : m_functionBlocks)
        {
            functionBlockValues.push_back(fb.second);
            auto const& storedBlock = functionBlockValues.back();

            DEVPROPKEY propKey = FunctionBlockPropertyKeyFromNumber(fb.first);

            props.push_back({{ propKey, DEVPROP_STORE_SYSTEM, nullptr},
                DEVPROP_TYPE_BINARY, static_cast<ULONG>(sizeof(storedBlock)), (PVOID)(&storedBlock) });
        }

        // add all function block names

        for (auto& fbname : m_functionBlockNames)
        {
            if (fbname.second.IsComplete)
            {
                fbname.second.Name = internal::TrimmedWStringCopy(fbname.second.Name) + L"\0" ;

                if (!fbname.second.Name.empty())
                {
                    functionBlockNameValues.push_back(fbname.second.Name);
                    auto const& storedName = functionBlockNameValues.back();

                    props.push_back({{ FunctionBlockNamePropertyKeyFromNumber(fbname.first), DEVPROP_STORE_SYSTEM, nullptr},
                        DEVPROP_TYPE_STRING, static_cast<ULONG>((storedName.length() + 1) * sizeof(WCHAR)), (PVOID)(storedName.c_str()) });
                }
                else
                {
                    props.push_back({{ FunctionBlockNamePropertyKeyFromNumber(fbname.first), DEVPROP_STORE_SYSTEM, nullptr},
                        DEVPROP_TYPE_EMPTY, 0, nullptr });
                }
            }
        }
    }

    // add the update timestamp

    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);

    props.push_back({ { PKEY_MIDI_FunctionBlocksLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) });


    // update all the properties. The data referenced by 'props' is backed by the local
    // functionBlockValues / functionBlockNameValues, which are stable for this call.
    RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), (ULONG)props.size(), (DEVPROPERTY*)props.data()));

    {
        // m_inInitialFunctionBlockDiscovery is read on the transport callback thread,
        // so publish this transition under m_lock.
        auto lock = m_lock.lock();
        m_inInitialFunctionBlockDiscovery = false;
    }

    return S_OK;
}

_Use_decl_annotations_
MidiFunctionBlockProperty 
CMidiEndpointProtocolWorker::BuildFunctionBlockPropertyFromInfoNotificationMessage(internal::PackedUmp128& ump)
{
    MidiFunctionBlockProperty prop{ };

    prop.IsActive = internal::GetFunctionBlockActiveFlagFromInfoNotificationFirstWord(ump.word0);
    prop.BlockNumber = internal::GetFunctionBlockNumberFromInfoNotificationFirstWord(ump.word0);
    prop.Reserved0 = MIDIWORDBYTE4LOWCRUMB4(ump.word0);
    prop.UIHint = internal::GetFunctionBlockUIHintFromInfoNotificationFirstWord(ump.word0);
    prop.Midi1 = internal::GetFunctionBlockMidi10FromInfoNotificationFirstWord(ump.word0);
    prop.Direction = internal::GetFunctionBlockDirectionFromInfoNotificationFirstWord(ump.word0);

    prop.FirstGroup = internal::GetFunctionBlockFirstGroupFromInfoNotificationSecondWord(ump.word1);
    prop.NumberOfGroupsSpanned = internal::GetFunctionBlockNumberOfGroupsFromInfoNotificationSecondWord(ump.word1);
    prop.MidiCIMessageVersionFormat = internal::GetFunctionBlockMidiCIVersionFromInfoNotificationSecondWord(ump.word1);
    prop.MaxSysEx8Streams = internal::GetFunctionBlockMaxSysex8StreamsFromInfoNotificationSecondWord(ump.word1);

    prop.Reserved1 = ump.word2;
    prop.Reserved2 = ump.word3;

    return prop;
}

_Use_decl_annotations_
HRESULT
CMidiEndpointProtocolWorker::UpdateFunctionBlockProperty(internal::PackedUmp128& functionBlockInfoNotificationMessage)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD),
        TraceLoggingUInt32(functionBlockInfoNotificationMessage.word0, "word 0")
    );

    MidiFunctionBlockProperty prop = BuildFunctionBlockPropertyFromInfoNotificationMessage(functionBlockInfoNotificationMessage);

    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Built function block property", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD),
        TraceLoggingUInt16(prop.BlockNumber, "block number"),
        TraceLoggingBool(prop.IsActive, "is active")
    );


    FILETIME currentTime;
    GetSystemTimePreciseAsFileTime(&currentTime);

    DEVPROPKEY propKey = FunctionBlockPropertyKeyFromNumber(prop.BlockNumber);

    DEVPROPERTY props[] =
    {
        {{ propKey, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_BINARY, static_cast<ULONG>(sizeof(prop)), (PVOID)(&prop)},

        {{ PKEY_MIDI_FunctionBlocksLastUpdateTime, DEVPROP_STORE_SYSTEM, nullptr},
            DEVPROP_TYPE_FILETIME, static_cast<ULONG>(sizeof(FILETIME)), (PVOID)(&currentTime) },
    };

    RETURN_IF_FAILED(m_deviceManager->UpdateEndpointProperties(m_endpointDeviceInterfaceId.c_str(), ARRAYSIZE(props), props));

    m_functionBlocks.insert_or_assign(prop.BlockNumber, prop);

    return S_OK;
}




_Use_decl_annotations_
std::wstring 
CMidiEndpointProtocolWorker::ParseStreamTextMessage(internal::PackedUmp128& message)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingWideString(m_endpointDeviceInterfaceId.c_str(), MIDI_TRACE_EVENT_DEVICE_SWD_ID_FIELD)
    );


    // check the status to know which byte is first to be grabbed

    // preallocate a wstring to the maximum length for a single message to avoid reallocation. Fill with zero

    uint8_t maxCharsThisMessage{ };

    uint16_t messageStatus = internal::GetStatusFromStreamMessageFirstWord(message.word0);

    if (messageStatus == MIDI_STREAM_MESSAGE_STATUS_FUNCTION_BLOCK_NAME_NOTIFICATION)
    {
        // function block name messages have 13 character bytes instead of 14 due to having the FB number in the message
        maxCharsThisMessage = 13;
    }
    else if ((messageStatus == MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_NAME_NOTIFICATION) ||
             (messageStatus == MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_PRODUCT_INSTANCE_ID_NOTIFICATION))
    {
        maxCharsThisMessage = 14;
    }
    else
    {
        // we don't recognize this type of text message. Bail

        return std::wstring{};
    }

    std::wstring text;
    text.reserve(maxCharsThisMessage + 1);  // try to avoid reallocations


    if (maxCharsThisMessage == 14)
    {
        if (MIDIWORDBYTE3(message.word0) != 0) text.push_back((wchar_t)MIDIWORDBYTE3(message.word0));
    }

    // this unroll is easier than looping, honestly.
    // Also, the property set completely fails if there are any embedded nuls, so need to
    // ignore any in the source data
    if (MIDIWORDBYTE4(message.word0) != 0) text.push_back((wchar_t)MIDIWORDBYTE4(message.word0));

    if (MIDIWORDBYTE1(message.word1) != 0) text.push_back((wchar_t)MIDIWORDBYTE1(message.word1));
    if (MIDIWORDBYTE2(message.word1) != 0) text.push_back((wchar_t)MIDIWORDBYTE2(message.word1));
    if (MIDIWORDBYTE3(message.word1) != 0) text.push_back((wchar_t)MIDIWORDBYTE3(message.word1));
    if (MIDIWORDBYTE4(message.word1) != 0) text.push_back((wchar_t)MIDIWORDBYTE4(message.word1));

    if (MIDIWORDBYTE1(message.word2) != 0) text.push_back((wchar_t)MIDIWORDBYTE1(message.word2));
    if (MIDIWORDBYTE2(message.word2) != 0) text.push_back((wchar_t)MIDIWORDBYTE2(message.word2));
    if (MIDIWORDBYTE3(message.word2) != 0) text.push_back((wchar_t)MIDIWORDBYTE3(message.word2));
    if (MIDIWORDBYTE4(message.word2) != 0) text.push_back((wchar_t)MIDIWORDBYTE4(message.word2));

    if (MIDIWORDBYTE1(message.word3) != 0) text.push_back((wchar_t)MIDIWORDBYTE1(message.word3));
    if (MIDIWORDBYTE2(message.word3) != 0) text.push_back((wchar_t)MIDIWORDBYTE2(message.word3));
    if (MIDIWORDBYTE3(message.word3) != 0) text.push_back((wchar_t)MIDIWORDBYTE3(message.word3));
    if (MIDIWORDBYTE4(message.word3) != 0) text.push_back((wchar_t)MIDIWORDBYTE4(message.word3));

    text.shrink_to_fit();

    return text;
}




