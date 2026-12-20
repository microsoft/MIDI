// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiProxyHub.h"
#include "CiProxyRules.h"
#include "MidiCiProfileBuilder.h"
#include "OscVirtualDevice.h"
#include "StringResources.h"
#include "UmpMessageFacts.h"

#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Devices.Midi2.CapabilityInquiry.h>
#include <winrt/Windows.Devices.Midi2.Transports.Virtual.h>

#include <MidiDefs.h>

namespace midi2ci = ::winrt::Windows::Devices::Midi2::CapabilityInquiry;
namespace midi2virtual = ::winrt::Windows::Devices::Midi2::Transports::Virtual;

namespace midipatchbay
{
    namespace
    {
        // What one call hands the engine at most.
        constexpr UINT32 DeliveryWords = 256;

        // How often a device that couldn't be made is tried again.
        constexpr DWORD DeviceRetryMilliseconds = 5000;

        // The proxy's one function block, and the group apps use on it.
        constexpr uint8_t ProxyFunctionBlock = 0;
        constexpr uint8_t ProxyGroup = 0;

        // MIDI-CI version 1.2.
        constexpr uint8_t ProxyMidiCiVersion = 0x02;

        uint16_t CountWords(_In_ uint32_t firstWord) noexcept
        {
            return static_cast<uint16_t>(midiapp::UmpMessageFacts::WordCount(firstWord));
        }

        midi2enum::MidiDeclaredDeviceIdentity ProxyIdentity()
        {
            constexpr uint16_t model{ MIDI_DEVICE_FAMILY_MODEL_NUMBER_PATCHBAY_MIDI_CI_PROXY };

            return midi2enum::MidiDeclaredDeviceIdentity{
                MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1,
                MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2,
                MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3,
                static_cast<uint8_t>(MIDI_DEVICE_FAMILY_WINDOWS_11 & 0x7F),
                static_cast<uint8_t>((MIDI_DEVICE_FAMILY_WINDOWS_11 >> 7) & 0x7F),
                static_cast<uint8_t>(model & 0x7F),
                static_cast<uint8_t>((model >> 7) & 0x7F),
                1, 0, 0, 0 };
        }

        CiProxyPlan PlanOf(_In_ RouteCiProxy const& proxy) noexcept
        {
            CiProxyPlan plan{};
            plan.Profile = DocumentProfile(proxy.Settings.Description, proxy.Settings.Channel);
            plan.Channel = proxy.Settings.Channel;
            plan.Ready = proxy.Ready;
            plan.Wanted = proxy.Settings.Wanted;
            plan.PauseOnOtherPrograms = proxy.Settings.PauseOnOtherPrograms;
            return plan;
        }

        // What the device declares. A change makes a new device, so apps see it again from
        // Discovery on.
        std::wstring DeviceKeyOf(_In_ RouteCiProxy const& proxy, _In_ CiProxyPlan const& plan)
        {
            auto key = std::format(L"{}|{}|", proxy.Name, plan.Channel);

            if (plan.Profile.has_value())
            {
                for (auto const b : plan.Profile->Id)
                {
                    key += std::format(L"{:02X}", b);
                }
            }

            return key;
        }

        midi2ci::MidiProfileAddress ChannelAddress(_In_ uint8_t channel)
        {
            return midi2ci::MidiProfileAddress::CreateChannel(ProxyFunctionBlock, midi2::MidiGroup{ ProxyGroup }, midi2::MidiChannel{ channel });
        }

        midi2ci::MidiProfileId ProfileIdOf(_In_ std::array<uint8_t, 5> const& id)
        {
            return midi2ci::MidiProfileId{ id[0], id[1], id[2], id[3], id[4] };
        }

        std::array<uint8_t, 5> BytesOf(_In_ midi2ci::MidiProfileId const& id)
        {
            return { id.IdByte1(), id.IdByte2(), id.IdByte3(), id.IdByte4(), id.IdByte5() };
        }
    }

    _Use_decl_annotations_
    std::wstring CiProxyProductInstanceId(std::wstring_view deviceId)
    {
        // FNV-1a over the id without regard to case, as device ids are compared.
        uint32_t hash{ 2166136261u };

        for (auto const c : deviceId)
        {
            auto const lower = static_cast<uint32_t>(c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c);

            hash ^= lower & 0xFF;
            hash *= 16777619u;
            hash ^= lower >> 8;
            hash *= 16777619u;
        }

        return std::format(L"PATCHBAY-CIPROXY-{:08X}", hash);
    }

    class CiProxyHub::Proxy : public winrt::implements<CiProxyHub::Proxy, IMidiEndpointConnectionRaw>
    {
    public:
        Proxy(_In_ CiProxyHub& hub, _In_ RouteCiProxy const& planned) :
            m_hub{ hub },
            m_config{ planned }
        {
        }

        ~Proxy() noexcept
        {
            Stop();
        }

        bool Start() noexcept
        {
            try
            {
                m_shared->Wake.create(wil::EventOptions::None);
                m_thread = std::thread{ [this] { Run(); } };
                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        void Update(_In_ RouteCiProxy const& planned) noexcept
        {
            try
            {
                std::scoped_lock guard{ m_configLock };
                m_config = planned;
            }
            catch (...)
            {
            }

            Wake();
        }

        void Confirm() noexcept
        {
            if (auto const controller = m_shared->Controller.load(); controller != nullptr)
            {
                controller->Confirm();
            }

            Wake();
        }

        // Waits for the device to go.
        void Stop() noexcept
        {
            {
                std::scoped_lock guard{ m_configLock };
                m_stopping = true;
            }

            Wake();

            // The same-thread case never happens today: the hub's handlers post to the UI thread,
            // so the last reference is never released on this proxy's thread. Must stay that way.
            if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
            {
                m_thread.join();
            }
        }

        // IMidiEndpointConnectionRaw

        STDMETHOD_(UINT32, GetSupportedMaxMidiWordsPerTransmission)() override
        {
            return DeliveryWords;
        }

        STDMETHOD_(BOOL, ValidateBufferHasOnlyCompleteUmps)(_In_ UINT32 wordCount, _In_ UINT32 const* messages) override
        {
            if (messages == nullptr)
            {
                return FALSE;
            }

            UINT32 position{ 0 };

            while (position < wordCount)
            {
                auto const length = CountWords(messages[position]);

                if (length == 0)
                {
                    return FALSE;
                }

                position += length;
            }

            return position == wordCount ? TRUE : FALSE;
        }

        // What the engine sends the apps that use the proxy. The instrument's MIDI-CI stays
        // behind, so apps only see the proxy's.
        STDMETHOD(SendMidiMessagesRaw)(_In_ UINT64 timestamp, _In_ UINT32 wordCount, _In_ UINT32 const* messages) override
        {
            if (messages == nullptr || wordCount == 0)
            {
                return E_INVALIDARG;
            }

            auto const target = m_shared->Target.load();

            if (target == nullptr)
            {
                return S_OK;
            }

            try
            {
                std::vector<uint32_t> passing{};
                passing.reserve(wordCount);

                {
                    std::scoped_lock guard{ m_shared->SendLock };

                    UINT32 position{ 0 };

                    while (position < wordCount)
                    {
                        auto const length = CountWords(messages[position]);

                        if (length == 0 || position + length > wordCount)
                        {
                            break;
                        }

                        if (m_shared->FromInstrument.Pass(messages + position, static_cast<uint8_t>(length)))
                        {
                            passing.insert(passing.end(), messages + position, messages + position + length);
                        }

                        position += length;
                    }
                }

                size_t position{ 0 };

                while (position < passing.size())
                {
                    auto const length = CountWords(passing[position]);
                    auto const* const ump = passing.data() + position;

                    switch (length)
                    {
                    case 1: target->Connection.SendSingleMessageWords(timestamp, ump[0]); break;
                    case 2: target->Connection.SendSingleMessageWords(timestamp, ump[0], ump[1]); break;
                    case 3: target->Connection.SendSingleMessageWords(timestamp, ump[0], ump[1], ump[2]); break;
                    default: target->Connection.SendSingleMessageWords(timestamp, ump[0], ump[1], ump[2], ump[3]); break;
                    }

                    position += length;
                }
            }
            catch (...)
            {
            }

            return S_OK;
        }

        STDMETHOD(SetMessagesReceivedCallback)(_In_ IMidiEndpointConnectionMessagesReceivedCallback* callback) override
        {
            if (callback == nullptr)
            {
                return E_INVALIDARG;
            }

            std::scoped_lock guard{ m_shared->Dispatch };
            m_shared->Callback.copy_from(callback);

            return S_OK;
        }

        // Waits for a delivery in progress, so the engine can let its hub go once this returns.
        STDMETHOD(RemoveMessagesReceivedCallback)() override
        {
            std::scoped_lock guard{ m_shared->Dispatch };
            m_shared->Callback = nullptr;

            return S_OK;
        }

    private:
        struct SendTarget
        {
            midi2::MidiEndpointConnection Connection{ nullptr };
        };

        // What the service's threads reach. Held by their handlers, so it outlives the proxy if
        // a call is late.
        struct Shared
        {
            // Owned here rather than by the proxy, so a late handler never signals a closed handle.
            wil::unique_event_nothrow Wake{};

            std::atomic<std::shared_ptr<CiProxyController>> Controller{};
            std::atomic<std::shared_ptr<SendTarget>> Target{};

            // What apps send: MIDI-CI dropped, and Program Change watched.
            std::mutex ReceiveLock{};
            CiSysExFilter FromApps{};
            ProgramPauseTracker Tracker{};

            // What the engine sends apps.
            std::mutex SendLock{};
            CiSysExFilter FromInstrument{};

            std::mutex Dispatch{};
            winrt::com_ptr<IMidiEndpointConnectionMessagesReceivedCallback> Callback{};
        };

        // The Windows MIDI Services responder on the proxy's device.
        class Responder final : public CiProxyResponder
        {
        public:
            Responder(_In_ midi2ci::MidiCapabilityInquiryDeviceResponder responder, _In_ std::shared_ptr<Shared> shared) noexcept :
                m_responder{ std::move(responder) },
                m_shared{ std::move(shared) }
            {
            }

            void ListenForRequests() noexcept override
            {
                try
                {
                    if (m_responder == nullptr || !CiProxyHub::ContractPresent())
                    {
                        return;
                    }

                    m_token = m_responder.ProfileChangeRequested([shared = m_shared](auto&&, midi2ci::MidiProfileChangeRequestedEventArgs const& args)
                        {
                            OnRequest(shared, args);
                        });

                    m_listening = true;
                }
                catch (...)
                {
                    m_listening = false;
                }
            }

            bool SupportsRequestHandling() noexcept override
            {
                return m_listening && m_responder.SupportsRequestHandling();
            }

            bool AddProfile(_In_ uint8_t channel, _In_ std::array<uint8_t, 5> const& id, _In_ bool enabled) noexcept override
            {
                try
                {
                    return m_responder.AddProfile(ChannelAddress(channel), ProfileIdOf(id), enabled, 1);
                }
                catch (...)
                {
                    return false;
                }
            }

            bool SetProfileEnabled(_In_ uint8_t channel, _In_ std::array<uint8_t, 5> const& id, _In_ bool enabled) noexcept override
            {
                try
                {
                    return m_responder.SetProfileEnabled(ChannelAddress(channel), ProfileIdOf(id), enabled);
                }
                catch (...)
                {
                    return false;
                }
            }

            void SetResponding(_In_ bool responding) noexcept override
            {
                try
                {
                    m_responder.IsEnabled(responding);
                }
                catch (...)
                {
                }
            }

            void StopListening() noexcept
            {
                try
                {
                    if (m_listening)
                    {
                        m_responder.ProfileChangeRequested(m_token);
                    }
                }
                catch (...)
                {
                }

                m_listening = false;
            }

        private:
            // On the service's thread, within its time to answer: decides at once, without a
            // deferral.
            static void OnRequest(_In_ std::shared_ptr<Shared> const& shared, _In_ midi2ci::MidiProfileChangeRequestedEventArgs const& args) noexcept
            {
                try
                {
                    auto const controller = shared->Controller.load();
                    auto const request = args.Request();

                    if (controller == nullptr || request == nullptr)
                    {
                        args.Accept(false);
                        return;
                    }

                    auto const accept = controller->OnRemoteRequest(BytesOf(request.RequestedProfileId()), request.TurnOnRequested());

                    args.Accept(accept);
                }
                catch (...)
                {
                    try
                    {
                        args.Accept(false);
                    }
                    catch (...)
                    {
                    }
                }
            }

            midi2ci::MidiCapabilityInquiryDeviceResponder m_responder{ nullptr };
            std::shared_ptr<Shared> m_shared{};
            winrt::event_token m_token{};
            bool m_listening{ false };
        };

        struct Device
        {
            midi2::MidiSession Session{ nullptr };
            midi2virtual::MidiVirtualDevice VirtualDevice{ nullptr };
            midi2::MidiEndpointConnection Connection{ nullptr };
            winrt::event_token ReceivedToken{};
            std::unique_ptr<Responder> CiResponder{};
            std::shared_ptr<CiProxyController> Controller{};
            std::shared_ptr<CiDescription const> PublishedDescription{};
            std::wstring Key{};
        };

        // A file edit can change the control names without changing the proxy's identity.
        // Only the worker touches this snapshot, never the MIDI receive thread.
        static void PublishControllers(_Inout_ Device& device, _In_ RouteCiProxy const& config) noexcept
        {
            auto const& description = config.Settings.Description;
            if (description == device.PublishedDescription)
            {
                return;
            }

            try
            {
                auto const responder = device.VirtualDevice.CapabilityInquiry();
                if (responder == nullptr)
                {
                    return;
                }

                auto const resource = winrt::to_hstring(midiapp::ci::builder::ControllerListResource);
                auto const list = description != nullptr ?
                    midiapp::ci::builder::ControllerListForChannel(*description, config.Settings.Channel) : std::wstring{};

                if (list.empty())
                {
                    (void)responder.RemoveResource(resource, L"");
                }
                else
                {
                    responder.SetResource(resource, L"", winrt::hstring{ list });
                }

                device.PublishedDescription = description;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to publish the proxy's controller list.")
        }

        void Wake() noexcept
        {
            if (m_shared->Wake)
            {
                m_shared->Wake.SetEvent();
            }
        }

        // On the service's thread.
        static void Deliver(_In_ Shared& shared, _In_ midi2::MidiMessageReceivedEventArgs const& args) noexcept
        {
            try
            {
                uint32_t words[4]{};
                auto const count = args.FillWords(words[0], words[1], words[2], words[3]);

                if (count == 0 || count > 4)
                {
                    return;
                }

                bool pass{ false };
                auto event{ ProgramEvent::None };

                {
                    std::scoped_lock guard{ shared.ReceiveLock };
                    pass = shared.FromApps.Pass(words, count);
                    event = shared.Tracker.Observe(words, count);
                }

                if (event != ProgramEvent::None)
                {
                    if (auto const controller = shared.Controller.load(); controller != nullptr)
                    {
                        controller->OnProgram(event);
                    }

                    if (shared.Wake)
                    {
                        shared.Wake.SetEvent();
                    }
                }

                if (!pass)
                {
                    return;
                }

                std::scoped_lock guard{ shared.Dispatch };

                if (shared.Callback != nullptr)
                {
                    LOG_IF_FAILED(shared.Callback->MessagesReceived(GUID{}, GUID{}, args.Timestamp(), count, words));
                }
            }
            catch (...)
            {
                // The service's thread must never see an exception.
            }
        }

        // On the worker. false, with madeEndpoint set, when the service made the endpoint but it
        // couldn't be opened: nothing takes it away until the service restarts, so it isn't
        // tried again.
        std::unique_ptr<Device> Open(_In_ RouteCiProxy const& config, _In_ CiProxyPlan const& plan, _Out_ bool& madeEndpoint)
        {
            madeEndpoint = false;

            if (!midi2virtual::MidiVirtualDeviceManager::IsTransportAvailable())
            {
                return nullptr;
            }

            auto made = std::make_unique<Device>();
            made->Key = DeviceKeyOf(config, plan);
            made->Session = midi2::MidiSession::Create(resources::GetString(L"CiProxySessionName"));

            if (made->Session == nullptr)
            {
                return nullptr;
            }

            auto const identity = ProxyIdentity();

            midi2enum::MidiDeclaredEndpointInfo info{};
            info.Name(winrt::hstring{ config.Name });
            info.ProductInstanceId(winrt::hstring{ FreshVirtualDeviceProductInstanceId(CiProxyProductInstanceId(config.DeviceId)) });
            info.SupportsMidi10Protocol(true);
            info.SupportsMidi20Protocol(true);
            info.SupportsReceivingJitterReductionTimestamps(false);
            info.SupportsSendingJitterReductionTimestamps(false);
            info.SpecificationVersionMajor(1);
            info.SpecificationVersionMinor(1);
            info.HasStaticFunctionBlocks(true);

            midi2virtual::MidiVirtualDeviceCreationConfig creation{ info.Name(), resources::GetString(L"CiProxyDeviceDescription"), resources::GetString(L"CiProxyDeviceInfoManufacturer"), info, identity };

            midi2enum::MidiFunctionBlock block{};
            block.Number(ProxyFunctionBlock);
            block.Name(winrt::hstring{ config.Name });
            block.IsActive(true);
            block.Direction(midi2enum::MidiFunctionBlockDirection::Bidirectional);
            block.UIHint(midi2enum::MidiFunctionBlockUIHint::Bidirectional);
            block.RepresentsMidi10Connection(midi2enum::MidiFunctionBlockRepresentsMidi10Connection::Not10);
            block.FirstGroup(midi2::MidiGroup{ ProxyGroup });
            block.GroupCount(1);
            block.MidiCIMessageVersionFormat(ProxyMidiCiVersion);
            creation.FunctionBlocks().Append(block);

            made->VirtualDevice = midi2virtual::MidiVirtualDeviceManager::CreateVirtualDevice(creation);

            if (made->VirtualDevice == nullptr)
            {
                return nullptr;
            }

            madeEndpoint = true;

            // What the responder answers isn't passed on as well.
            made->VirtualDevice.SuppressHandledMessages(true);

            auto const responder = made->VirtualDevice.CapabilityInquiry();

            if (responder != nullptr)
            {
                try
                {
                    responder.DeviceInfo(midi2ci::MidiDeviceInfo{
                        identity,
                        resources::GetString(L"CiProxyDeviceInfoManufacturer"),
                        resources::GetString(L"CiProxyDeviceInfoFamily"),
                        resources::GetString(L"CiProxyDeviceInfoModel") });
                }
                catch (...)
                {
                }
            }

            made->Connection = made->Session.CreateEndpointConnection(made->VirtualDevice.DeviceEndpointDeviceId());

            if (made->Connection == nullptr)
            {
                return nullptr;
            }

            made->ReceivedToken = made->Connection.MessageReceived([shared = m_shared](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
                {
                    Deliver(*shared, args);
                });

            if (made->Connection.AddMessageProcessingPlugin(made->VirtualDevice) != midi2::MidiMessageProcessingPluginAddResult::Succeeded || !made->Connection.Open())
            {
                made->Connection.MessageReceived(made->ReceivedToken);
                made->Session.DisconnectEndpointConnection(made->Connection.ConnectionId());
                made->Connection = nullptr;
                return nullptr;
            }

            made->CiResponder = std::make_unique<Responder>(responder, m_shared);

            return made;
        }

        void StartManaging(_In_ Device& device, _In_ CiProxyPlan const& plan, _In_ RouteCiProxy const& config) noexcept
        {
            try
            {
                {
                    std::scoped_lock guard{ m_shared->ReceiveLock };
                    m_shared->FromApps.Reset();
                    m_shared->Tracker = ProgramPauseTracker{};
                    m_shared->Tracker.Configure(plan.Channel, plan.PauseOnOtherPrograms ? config.Settings.CheckedProgram : std::nullopt);
                }

                {
                    std::scoped_lock guard{ m_shared->SendLock };
                    m_shared->FromInstrument.Reset();
                }

                device.Controller = std::make_shared<CiProxyController>(plan);
                m_shared->Controller.store(device.Controller);

                auto target = std::make_shared<SendTarget>();
                target->Connection = device.Connection;
                m_shared->Target.store(std::move(target));

                PublishControllers(device, config);

                if (device.CiResponder == nullptr ||
                    device.Controller->Start(*device.CiResponder) == CiProxyStartResult::Unsupported)
                {
                    // On this proxy's own thread. The handler must never call Configure or
                    // Shutdown synchronously: Stop can't join its own thread.
                    m_hub.ReportUnavailable();
                }
            }
            catch (...)
            {
            }
        }

        void Close(_Inout_ std::unique_ptr<Device>& device) noexcept
        {
            if (device == nullptr)
            {
                return;
            }

            try
            {
                if (device->Controller != nullptr && device->CiResponder != nullptr)
                {
                    device->Controller->Withdraw(*device->CiResponder);
                }

                if (device->CiResponder != nullptr)
                {
                    device->CiResponder->StopListening();
                }
            }
            catch (...)
            {
            }

            m_shared->Controller.store(nullptr);
            m_shared->Target.store(nullptr);

            try
            {
                if (device->Connection != nullptr)
                {
                    device->Connection.MessageReceived(device->ReceivedToken);

                    if (device->Session != nullptr)
                    {
                        device->Session.DisconnectEndpointConnection(device->Connection.ConnectionId());
                    }
                }

                if (device->Session != nullptr)
                {
                    device->Session.Close();
                }
            }
            catch (...)
            {
            }

            device.reset();
        }

        void Run() noexcept
        {
            std::unique_ptr<Device> device{};

            // When a device that couldn't be made is tried again. Never, when the service made
            // its endpoint anyway, until something it declares changes.
            std::optional<ULONGLONG> retryAt{ 0 };
            std::wstring failedKey{};

            for (;;)
            {
                RouteCiProxy config{};
                bool stopping{ false };

                try
                {
                    std::scoped_lock guard{ m_configLock };
                    config = m_config;
                    stopping = m_stopping;
                }
                catch (...)
                {
                    stopping = true;
                }

                if (stopping)
                {
                    break;
                }

                DWORD wait{ INFINITE };

                try
                {
                    auto const plan = PlanOf(config);
                    auto const key = DeviceKeyOf(config, plan);

                    if (device != nullptr && device->Key != key)
                    {
                        Close(device);
                    }

                    if (!retryAt.has_value() && key != failedKey)
                    {
                        retryAt = 0;
                    }

                    if (device == nullptr)
                    {
                        if (retryAt.has_value() && ::GetTickCount64() >= *retryAt)
                        {
                            bool madeEndpoint{ false };

                            try
                            {
                                device = Open(config, plan, madeEndpoint);
                            }
                            catch (...)
                            {
                                device = nullptr;
                            }

                            if (device != nullptr)
                            {
                                StartManaging(*device, plan, config);
                            }
                            else
                            {
                                MIDIAPP_LOG_WARNING(L"Unable to make a MIDI-CI proxy's device.");

                                failedKey = key;
                                retryAt = madeEndpoint ? std::nullopt : std::optional<ULONGLONG>{ ::GetTickCount64() + DeviceRetryMilliseconds };
                            }
                        }

                        if (device == nullptr && retryAt.has_value())
                        {
                            wait = DeviceRetryMilliseconds;
                        }
                    }
                    else if (device->Controller != nullptr && device->CiResponder != nullptr)
                    {
                        {
                            std::scoped_lock guard{ m_shared->ReceiveLock };
                            m_shared->Tracker.Configure(plan.Channel, plan.PauseOnOtherPrograms ? config.Settings.CheckedProgram : std::nullopt);
                        }

                        PublishControllers(*device, config);
                        device->Controller->Update(plan);
                        (void)device->Controller->Sync(*device->CiResponder);
                    }
                }
                catch (...)
                {
                    wait = DeviceRetryMilliseconds;
                }

                ::WaitForSingleObject(m_shared->Wake.get(), wait);
            }

            Close(device);
        }

        CiProxyHub& m_hub;
        std::shared_ptr<Shared> m_shared{ std::make_shared<Shared>() };

        std::mutex m_configLock{};
        RouteCiProxy m_config{};
        bool m_stopping{ false };

        std::thread m_thread{};
    };

    CiProxyHub& CiProxyHub::Current() noexcept
    {
        // Deliberately never destroyed. A proxy's own thread reports to the hub, and a
        // function-local static would be gone at process exit. The route engine shuts it down
        // explicitly.
        static CiProxyHub* const hub = new CiProxyHub{};
        return *hub;
    }

    CiProxyHub::~CiProxyHub() noexcept
    {
        Shutdown();
    }

    bool CiProxyHub::ContractPresent() noexcept
    {
        static bool const present = []() noexcept
            {
                try
                {
                    return foundation::Metadata::ApiInformation::IsApiContractPresent(
                        L"Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", 2);
                }
                catch (...)
                {
                    return false;
                }
            }();

        return present;
    }

    bool CiProxyHub::ManagedProfilesAvailable() const noexcept
    {
        return ContractPresent() && !m_unavailable.load();
    }

    _Use_decl_annotations_
    void CiProxyHub::OnUnavailable(UnavailableHandler handler) noexcept
    {
        std::scoped_lock guard{ m_handlerLock };
        m_onUnavailable = std::move(handler);
    }

    void CiProxyHub::ReportUnavailable() noexcept
    {
        if (m_unavailable.exchange(true))
        {
            return;
        }

        try
        {
            UnavailableHandler handler{};

            {
                std::scoped_lock guard{ m_handlerLock };
                handler = m_onUnavailable;
            }

            if (handler)
            {
                handler();
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void CiProxyHub::Configure(std::vector<RouteCiProxy> const& proxies) noexcept
    {
        std::vector<winrt::com_ptr<Proxy>> stopping{};
        std::vector<std::pair<winrt::com_ptr<Proxy>, RouteCiProxy const*>> updating{};

        try
        {
            std::scoped_lock guard{ m_lock };

            std::set<std::wstring> kept{};

            for (auto const& planned : proxies)
            {
                kept.insert(planned.DeviceId);

                auto const found = m_proxies.find(planned.DeviceId);

                if (found != m_proxies.end())
                {
                    updating.emplace_back(found->second, &planned);
                    continue;
                }

                auto proxy = winrt::make_self<Proxy>(*this, planned);

                if (!proxy->Start())
                {
                    MIDIAPP_LOG_WARNING(L"Unable to start a MIDI-CI proxy.");
                    continue;
                }

                m_proxies.emplace(planned.DeviceId, std::move(proxy));
            }

            for (auto it = m_proxies.begin(); it != m_proxies.end();)
            {
                if (kept.count(it->first) == 0)
                {
                    stopping.push_back(std::move(it->second));
                    it = m_proxies.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the MIDI-CI proxies.")

        for (auto const& [proxy, planned] : updating)
        {
            proxy->Update(*planned);
        }

        // Not under the lock: each waits for its device to go.
        for (auto const& proxy : stopping)
        {
            proxy->Stop();
        }
    }

    _Use_decl_annotations_
    winrt::com_ptr<IMidiEndpointConnectionRaw> CiProxyHub::Endpoint(std::wstring const& deviceId) noexcept
    {
        std::scoped_lock guard{ m_lock };

        auto const found = m_proxies.find(deviceId);

        if (found == m_proxies.end())
        {
            return nullptr;
        }

        winrt::com_ptr<IMidiEndpointConnectionRaw> raw{};
        raw.copy_from(static_cast<IMidiEndpointConnectionRaw*>(found->second.get()));

        return raw;
    }

    _Use_decl_annotations_
    void CiProxyHub::Confirm(std::wstring const& deviceId) noexcept
    {
        winrt::com_ptr<Proxy> proxy{};

        {
            std::scoped_lock guard{ m_lock };

            auto const found = m_proxies.find(deviceId);

            if (found != m_proxies.end())
            {
                proxy = found->second;
            }
        }

        if (proxy != nullptr)
        {
            proxy->Confirm();
        }
    }

    void CiProxyHub::Shutdown() noexcept
    {
        std::map<std::wstring, winrt::com_ptr<Proxy>> stopping{};

        {
            std::scoped_lock guard{ m_lock };
            stopping.swap(m_proxies);
        }

        for (auto const& [id, proxy] : stopping)
        {
            UNREFERENCED_PARAMETER(id);
            proxy->Stop();
        }
    }
}
