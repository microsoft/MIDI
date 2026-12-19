// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================



#pragma once
#include "Transports.Virtual.MidiVirtualDevice.g.h"

#include "MidiDeclaredEndpointInfo.h"
#include "MidiDeclaredDeviceIdentity.h"
#include "MidiCapabilityInquiryDeviceResponder.h"

namespace winrt::Windows::Devices::Midi2::Transports::Virtual::implementation
{
    struct MidiVirtualDevice : MidiVirtualDeviceT<MidiVirtualDevice>
    {
        MidiVirtualDevice() = default;

        midi2::IMidiEndpointConnectionSource GetEndpointConnectionSource() noexcept { return m_endpointConnection == nullptr ? nullptr : m_endpointConnection.as<IMidiEndpointConnectionSource>(); }

        // plugin Id
        winrt::guid PluginId() const noexcept { return m_id; }

        // plugin name
        winrt::hstring PluginName() const noexcept { return m_name; }
        void PluginName(_In_ winrt::hstring const& value) noexcept { m_name = internal::TrimmedHStringCopy(value); }

        // plugin isEnabled
        bool IsEnabled() const noexcept { return m_enabled; }
        void IsEnabled(_In_ bool const& value) noexcept { m_enabled = value; }

        // plugin tag
        foundation::IInspectable PluginTag() const noexcept { return m_tag; }
        void PluginTag(_In_ foundation::IInspectable const& value) { m_tag = value; }

        winrt::event_token StreamConfigRequestReceived(_In_ foundation::TypedEventHandler<virt::MidiVirtualDevice, virt::MidiStreamConfigRequestReceivedEventArgs> const& handler)
        {
            return m_streamConfigurationRequestReceivedEvent.add(handler);
        }

        void StreamConfigRequestReceived(_In_ winrt::event_token const& token) noexcept
        {
            if (m_streamConfigurationRequestReceivedEvent) m_streamConfigurationRequestReceivedEvent.remove(token);
        }

        winrt::event_token ClientEndpointInUseChanged(_In_ foundation::TypedEventHandler<virt::MidiVirtualDevice, virt::MidiVirtualDeviceClientEndpointInUseChangedEventArgs> const& handler)
        {
            return m_clientEndpointInUseChangedEvent.add(handler);
        }

        void ClientEndpointInUseChanged(_In_ winrt::event_token const& token) noexcept
        {
            if (m_clientEndpointInUseChangedEvent) m_clientEndpointInUseChangedEvent.remove(token);
        }

        bool IsClientEndpointInUse() const noexcept { return m_isClientEndpointInUse; }

        ci::MidiCapabilityInquiryDeviceResponder CapabilityInquiry() const noexcept { return m_capabilityInquiry; }


        bool SuppressHandledMessages() { return m_suppressHandledMessages; }
        void SuppressHandledMessages(_In_ bool const value) { m_suppressHandledMessages = value; }

        // TODO: This should be the calcualted final name
        winrt::hstring EndpointName() const noexcept { return m_declaredEndpointInfo.Name(); }
        winrt::hstring EndpointProductInstanceId() const noexcept { return m_declaredEndpointInfo.ProductInstanceId(); }

        bool AreFunctionBlocksStatic() { return m_declaredEndpointInfo.HasStaticFunctionBlocks(); }
        collections::IMapView<uint8_t, midi2enum::MidiFunctionBlock> FunctionBlocks() noexcept { return m_functionBlocks.GetView(); }

        bool UpdateFunctionBlock(_In_ midi2enum::MidiFunctionBlock const& updatedBlock) noexcept;
        bool UpdateEndpointName(_In_ winrt::hstring const& name) noexcept;

        winrt::guid AssociationId() const noexcept { return m_associationId; }


        winrt::hstring DeviceEndpointDeviceId() const noexcept{ return m_deviceEndpointDeviceId; }
        //winrt::hstring ClientEndpointDeviceId() const noexcept{ return m_clientEndpointDeviceId; }


        void Initialize(_In_ midi2::IMidiEndpointConnectionSource const& endpointConnection) noexcept;
        void OnEndpointConnectionOpened()  noexcept;
        void Cleanup()  noexcept;

        void ProcessIncomingMessage(
            _In_ midi2::MidiMessageReceivedEventArgs const& args,
            _Out_ bool& skipFurtherListeners,
            _Out_ bool& skipMainMessageReceivedEvent)  noexcept;



        void InternalInitialize(
            _In_ winrt::hstring const& deviceEndpointDeviceId, 
            _In_ virt::MidiVirtualDeviceCreationConfig const& config
            ) noexcept;

    private:
        //virt::IMidiVirtualDeviceCreationConfiguration m_virtualDeviceConfiguration{ nullptr };

        midi2enum::MidiDeclaredEndpointInfo m_declaredEndpointInfo{};
        midi2enum::MidiDeclaredDeviceIdentity m_declaredDeviceIdentity{};

        bool SendFunctionBlockInfoNotificationMessage(_In_ midi2enum::MidiFunctionBlock const& fb) noexcept;
        bool SendFunctionBlockNameNotificationMessages(_In_ midi2enum::MidiFunctionBlock const& fb) noexcept;
        bool SendEndpointNameNotificationMessages(_In_ winrt::hstring const& name) noexcept;

        void StartClientEndpointInUseWatcher() noexcept;

        // Tells the capability inquiry responder which blocks it answers for.
        void PushFunctionBlocksToResponder() noexcept;
        void StopClientEndpointInUseWatcher() noexcept;
        void HandleClientEndpointInUseProperty(_In_ enumeration::DeviceInformationUpdate const& update) noexcept;

        //void MidiVirtualEndpointDevice::QueueWorker();

        //void EnqueueOutgoingMessage(_In_ internal::PackedUmp128 const& message);

        //std::atomic<bool> m_continueProcessing{ true };
        //wil::slim_event_manual_reset m_messageProcessorWakeup;
        //std::queue<internal::PackedUmp128> m_outgoingMessageQueue;
        //std::mutex m_queueMutex;
        //std::thread m_queueWorkerThread;


        winrt::guid m_id{ foundation::GuidHelper::CreateNewGuid() };                         // plugin id
        winrt::hstring m_name{};                    // plugin name, not the endpointdevice name
        bool m_enabled{ true };                     // plugin enabled, not the endpointdevice enabled
        foundation::IInspectable m_tag{ nullptr };  // plugin tag, not the endpointdevice tag

        midi2::MidiEndpointConnection m_endpointConnection{ nullptr };

        winrt::guid m_associationId{};
        winrt::hstring m_deviceEndpointDeviceId{};
        //winrt::hstring m_clientEndpointDeviceId{};

        bool m_isMidiCIDevice{ false };
        //winrt::hstring m_endpointName{};
        //winrt::hstring m_endpointProductInstanceId{};

        //bool m_areFunctionBlocksStatic{ false };

        bool m_suppressHandledMessages{ true };

        collections::IMap<uint8_t, midi2enum::MidiFunctionBlock> m_functionBlocks { winrt::single_threaded_map<uint8_t, midi2enum::MidiFunctionBlock>() };

        // Always present, and does nothing until an application enables it. A device that answers
        // Discovery is declaring that it implements capability inquiry.
        ci::MidiCapabilityInquiryDeviceResponder m_capabilityInquiry
            { winrt::make<ci::implementation::MidiCapabilityInquiryDeviceResponder>() };

        winrt::event<foundation::TypedEventHandler<virt::MidiVirtualDevice, virt::MidiStreamConfigRequestReceivedEventArgs>> m_streamConfigurationRequestReceivedEvent;
        winrt::event<foundation::TypedEventHandler<virt::MidiVirtualDevice, virt::MidiVirtualDeviceClientEndpointInUseChangedEventArgs>> m_clientEndpointInUseChangedEvent;

        // Watches only the device-side endpoint, and only the one property. The device-side
        // endpoint can be removed while this is running, so every handler has to tolerate the
        // object already being on its way out.
        enumeration::DeviceWatcher m_clientEndpointInUseWatcher{ nullptr };
        winrt::event_token m_watcherAddedToken{};
        winrt::event_token m_watcherUpdatedToken{};
        winrt::event_token m_watcherRemovedToken{};

        std::atomic<bool> m_isClientEndpointInUse{ false };
        std::atomic<bool> m_watcherShuttingDown{ false };
    };
}

