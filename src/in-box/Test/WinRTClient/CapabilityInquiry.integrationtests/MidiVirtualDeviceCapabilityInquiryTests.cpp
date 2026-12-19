// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <functional>
#include <set>

using namespace winrt::Windows::Devices::Midi2;
using namespace winrt::Windows::Devices::Midi2::CapabilityInquiry;
using namespace winrt::Windows::Devices::Midi2::Enumeration;
using namespace winrt::Windows::Devices::Midi2::Transports::Virtual;

namespace json = winrt::Windows::Data::Json;

namespace
{
    // A virtual device and a client connected to it, which is the shape an application takes when
    // it wants to look like a device to everything else on the machine.
    struct VirtualDeviceUnderTest
    {
        MidiSession Session{ nullptr };
        MidiVirtualDevice Device{ nullptr };
        MidiEndpointConnection DeviceConnection{ nullptr };
        MidiEndpointConnection ClientConnection{ nullptr };
        std::wstring ProductInstanceId{};

        ~VirtualDeviceUnderTest()
        {
            if (DeviceConnection != nullptr && Session != nullptr && Device != nullptr)
            {
                DeviceConnection.RemoveMessageProcessingPlugin(Device.PluginId());
            }

            if (Session != nullptr)
            {
                Session.Close();
            }
        }
    };

    std::wstring MakeUniqueProductInstanceId()
    {
        std::wstring value{ winrt::to_hstring(winrt::Windows::Foundation::GuidHelper::CreateNewGuid()) };

        value.erase(
            std::remove_if(value.begin(), value.end(), [](wchar_t c) { return !std::iswalnum(c); }),
            value.end());

        return value;
    }

    std::unique_ptr<VirtualDeviceUnderTest> CreateVirtualDevice(std::wstring const& name)
    {
        VERIFY_IS_TRUE(MidiApi::EnsureServiceAvailable());

        auto result = std::make_unique<VirtualDeviceUnderTest>();

        result->ProductInstanceId = MakeUniqueProductInstanceId();

        MidiDeclaredEndpointInfo declaredEndpointInfo{};
        declaredEndpointInfo.Name(winrt::hstring{ name });
        declaredEndpointInfo.ProductInstanceId(winrt::hstring{ result->ProductInstanceId });
        declaredEndpointInfo.SpecificationVersionMajor(1);
        declaredEndpointInfo.SpecificationVersionMinor(1);
        declaredEndpointInfo.SupportsMidi10Protocol(true);
        declaredEndpointInfo.SupportsMidi20Protocol(true);
        declaredEndpointInfo.HasStaticFunctionBlocks(true);

        // Microsoft's own identifier, three bytes because the first is zero. The responder declares
        // this in its capability inquiry replies, which is what keeps the two carriers in step.
        MidiDeclaredDeviceIdentity declaredDeviceIdentity(
            0x00, 0x00, 0x41,
            0x0B, 0x00,
            0x01, 0x00,
            0x01, 0x00, 0x00, 0x00);

        MidiEndpointUserSuppliedInfo userSuppliedInfo{};

        MidiVirtualDeviceCreationConfig config(
            winrt::hstring{ name },
            L"Capability inquiry integration test",
            L"Windows MIDI Services Test",
            declaredEndpointInfo,
            declaredDeviceIdentity,
            userSuppliedInfo);

        result->Session = MidiSession::Create(L"Capability inquiry integration tests");
        VERIFY_IS_NOT_NULL(result->Session);

        result->Device = MidiVirtualDeviceManager::CreateVirtualDevice(config);
        VERIFY_IS_NOT_NULL(result->Device);

        result->DeviceConnection = result->Session.CreateEndpointConnection(
            result->Device.DeviceEndpointDeviceId());
        VERIFY_IS_NOT_NULL(result->DeviceConnection);

        auto const pluginAddResult = result->DeviceConnection.AddMessageProcessingPlugin(result->Device);
        VERIFY_IS_TRUE(pluginAddResult == MidiMessageProcessingPluginAddResult::Succeeded);

        VERIFY_IS_TRUE(result->DeviceConnection.Open());

        // The client-visible endpoint is created once the device side opens, so there is nothing
        // to connect to until then.
        winrt::hstring clientEndpointDeviceId{};

        for (int i = 0; i < 100 && clientEndpointDeviceId.empty(); i++)
        {
            Sleep(100);

            clientEndpointDeviceId = MidiVirtualDeviceManager::GetAssociatedClientEndpointDeviceId(
                result->Device.AssociationId());
        }

        VERIFY_IS_FALSE(clientEndpointDeviceId.empty());

        result->ClientConnection = result->Session.CreateEndpointConnection(clientEndpointDeviceId);
        VERIFY_IS_NOT_NULL(result->ClientConnection);

        VERIFY_IS_TRUE(result->ClientConnection.Open());

        return result;
    }
}


void MidiCapabilityInquirySessionTests::TestVirtualDeviceAnswersDiscoveryAndResources()
{
    auto const device = CreateVirtualDevice(L"CI Virtual Device");

    auto responder = device->Device.CapabilityInquiry();
    VERIFY_IS_NOT_NULL(responder);

    // Nothing published yet, so there is nothing to declare.
    VERIFY_ARE_EQUAL(
        (int)responder.SupportedCategories(),
        (int)MidiCapabilityInquiryCategories::None);

    MidiDeviceInfo deviceInfo{};
    deviceInfo.Manufacturer(L"Contoso");
    deviceInfo.Family(L"Test Family");
    deviceInfo.Model(L"CI Virtual Device");
    responder.DeviceInfo(deviceInfo);

    MidiProgramList programList{};

    for (uint32_t i = 0; i < 300; i++)
    {
        MidiProgramListEntry entry{};
        entry.Title(winrt::hstring{ L"Program " + std::to_wstring(i) });
        entry.BankMsb((uint8_t)0);
        entry.BankLsb((uint8_t)0);
        entry.ProgramChange((uint8_t)(i % 128));

        programList.Entries().Append(entry);
    }

    responder.SetProgramList(L"main", programList);

    // Publishing something is what makes the device declare property exchange.
    VERIFY_IS_TRUE(
        ((int)responder.SupportedCategories() &
         (int)MidiCapabilityInquiryCategories::PropertyExchange) != 0);

    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(4000);

    auto const found = session.DiscoverAsync().get();

    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    VERIFY_IS_TRUE(found.GetAt(0).SupportsPropertyExchange());
    VERIFY_ARE_EQUAL(muid.AsCombined28BitValue(), responder.GetMuid(0).AsCombined28BitValue());

    // The identity in the capability inquiry reply has to be the one the device declares
    // everywhere else, or the two carriers would disagree about who this is.
    VERIFY_ARE_EQUAL(found.GetAt(0).Identity().SystemExclusiveId().at(2), (uint8_t)0x41);

    // The resource list is built from what was published, so a device does not describe itself
    // twice.
    auto const resources = session.GetResourceListAsync(muid).get();

    VERIFY_IS_NOT_NULL(resources);
    if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        // M2-105-UM: ResourceList doesn't list itself.
        VERIFY_IS_FALSE(resources.SupportsResource(L"ResourceList"));
    }
    else
    {
        VERIFY_IS_TRUE(resources.SupportsResource(L"ResourceList"));
    }
    VERIFY_IS_TRUE(resources.SupportsResource(L"DeviceInfo"));
    VERIFY_IS_TRUE(resources.SupportsResource(L"ProgramList"));
    VERIFY_IS_FALSE(resources.SupportsResource(L"ChannelList"));

    auto const readBack = session.GetDeviceInfoAsync(muid).get();

    VERIFY_IS_NOT_NULL(readBack);
    VERIFY_ARE_EQUAL(readBack.Manufacturer(), winrt::hstring{ L"Contoso" });
    VERIFY_ARE_EQUAL(readBack.Model(), winrt::hstring{ L"CI Virtual Device" });

    // Three hundred programs cannot fit in one message, so this exercises the responder's own
    // chunking and paging as well as the session's reassembly.
    auto const programs = session.GetProgramListAsync(muid, L"main").get();

    VERIFY_IS_NOT_NULL(programs);
    VERIFY_ARE_EQUAL(programs.Entries().Size(), (uint32_t)300);
    VERIFY_ARE_EQUAL(programs.Entries().GetAt(299).Title(), winrt::hstring{ L"Program 299" });

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSaysNothingUntilEnabled()
{
    auto const device = CreateVirtualDevice(L"CI Quiet Device");

    auto responder = device->Device.CapabilityInquiry();

    MidiDeviceInfo deviceInfo{};
    deviceInfo.Manufacturer(L"Contoso");
    responder.DeviceInfo(deviceInfo);

    // Deliberately not enabled. Answering Discovery is a device saying it implements capability
    // inquiry, and it should only say that when an application has asked it to.
    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(600);

    VERIFY_ARE_EQUAL(session.DiscoverAsync().get().Size(), (uint32_t)0);

    responder.IsEnabled(true);

    VERIFY_ARE_EQUAL(session.DiscoverAsync().get().Size(), (uint32_t)1);

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceAnswersProfilesAndUnknownResources()
{
    auto const device = CreateVirtualDevice(L"CI Profile Device");

    auto responder = device->Device.CapabilityInquiry();

    auto const enabledProfile = MidiProfileId::CreateStandardDefined(0x01, 0x01, 0x01, 0x01);
    auto const disabledProfile = MidiProfileId::CreateStandardDefined(0x01, 0x02, 0x01, 0x01);

    auto enabled = winrt::single_threaded_vector<MidiProfileId>();
    enabled.Append(enabledProfile);

    auto disabled = winrt::single_threaded_vector<MidiProfileId>();
    disabled.Append(disabledProfile);

    responder.SetProfiles(0x7F, enabled, disabled);

    // A resource this API has no type for is published as its JSON text and answered the same way
    // as the ones it does.
    responder.SetResource(L"StateList", L"", L"[{\"title\":\"Scene 1\",\"resId\":\"scene1\"}]");

    responder.IsEnabled(true);

    VERIFY_IS_TRUE(
        ((int)responder.SupportedCategories() &
         (int)MidiCapabilityInquiryCategories::ProfileConfiguration) != 0);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    VERIFY_IS_TRUE(found.GetAt(0).SupportsProfiles());

    auto const profiles = session.GetProfilesAsync(muid, 0x7F).get();

    VERIFY_ARE_EQUAL((int)profiles.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(profiles.EnabledProfiles().Size(), (uint32_t)1);
    VERIFY_IS_TRUE(profiles.EnabledProfiles().GetAt(0).IsSameProfileAs(enabledProfile));
    VERIFY_ARE_EQUAL(profiles.DisabledProfiles().Size(), (uint32_t)1);

    // A device with no profiles at the address asked about still answers, with both lists empty.
    // That is a real answer, and not the same as saying nothing.
    auto const channelProfiles = session.GetProfilesAsync(muid, 0x00).get();

    VERIFY_ARE_EQUAL((int)channelProfiles.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(channelProfiles.EnabledProfiles().Size(), (uint32_t)0);
    VERIFY_ARE_EQUAL(channelProfiles.DisabledProfiles().Size(), (uint32_t)0);

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"StateList"));

    auto const stateList = session.GetPropertyDataAsync(muid, header).get();

    VERIFY_ARE_EQUAL((int)stateList.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_NOT_NULL(stateList.BodyAsJson());
    VERIFY_ARE_EQUAL(
        stateList.BodyAsJson().GetArray().GetObjectAt(0).GetNamedString(L"title"),
        winrt::hstring{ L"Scene 1" });

    // Asking for something the device does not publish is answered, not ignored: 404 in the reply
    // header is how a device says it does not have that resource.
    json::JsonObject missingHeader{};
    missingHeader.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"NoSuchResource"));

    auto const missing = session.GetPropertyDataAsync(muid, missingHeader).get();

    VERIFY_ARE_EQUAL((int)missing.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(missing.ResourceStatus(), 404);

    session.Close();
}

// The device already declares its product instance id in endpoint discovery, and capability
// inquiry has to report the same one.
void MidiCapabilityInquirySessionTests::TestVirtualDeviceAnswersEndpointInquiry()
{
    auto const device = CreateVirtualDevice(L"CI Endpoint Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const responderMuid = found.GetAt(0).Muid().AsCombined28BitValue();
    auto const initiatorMuid = session.SourceMuid().AsCombined28BitValue();

    wil::unique_event_nothrow replyReceived;
    replyReceived.create();

    std::vector<uint8_t> reply{};
    uint8_t replyStatus{ 0xFF };
    std::vector<uint8_t> replyInformation{};

    auto const replyToken = session.MessageReceived([&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
        {
            if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::EndpointInquiryReply)
            {
                reply.clear();

                for (auto const value : args.Message().Data())
                {
                    reply.push_back(value);
                }

                replyStatus = args.Message().EndpointStatus();
                replyInformation.clear();

                for (auto const value : args.Message().EndpointInformation())
                {
                    replyInformation.push_back(value);
                }

                replyReceived.SetEvent();
            }
        });

    wil::unique_event_nothrow handedToApplication;
    handedToApplication.create();

    std::mutex handedLock;
    std::vector<uint8_t> handedStatuses{};

    auto const unansweredToken = responder.MessageReceived([&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
        {
            if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::EndpointInquiry)
            {
                {
                    std::lock_guard<std::mutex> guard(handedLock);
                    handedStatuses.push_back(args.Message().EndpointStatus());
                }

                handedToApplication.SetEvent();
            }
        });

    auto const writeMuid = [](std::vector<uint8_t>& bytes, uint32_t const muid)
        {
            bytes.push_back(static_cast<uint8_t>(muid & 0x7F));
            bytes.push_back(static_cast<uint8_t>((muid >> 7) & 0x7F));
            bytes.push_back(static_cast<uint8_t>((muid >> 14) & 0x7F));
            bytes.push_back(static_cast<uint8_t>((muid >> 21) & 0x7F));
        };

    auto const sendInquiry = [&](uint8_t const status)
        {
            auto const messages = MidiCapabilityInquiryMessageBuilder::BuildEndpointInquiry(
                0, MidiGroup((uint8_t)0), session.SourceMuid(), found.GetAt(0).Muid(), status);

            auto packets = winrt::single_threaded_vector<IMidiUniversalPacket>();

            for (auto const& message : messages)
            {
                packets.Append(message);
            }

            VERIFY_IS_TRUE(MidiEndpointConnection::SendMessageSucceeded(
                device->ClientConnection.SendMultipleMessagesPacketList(packets)));
        };

    sendInquiry(0x00);

    VERIFY_IS_TRUE(replyReceived.wait(3000), L"Inquiry: Endpoint is answered");

    // Worked out from the message table: the status echoed, a two byte length, then the id.
    std::vector<uint8_t> expected{ 0x7E, 0x7F, 0x0D, 0x73, 0x02 };

    writeMuid(expected, responderMuid);
    writeMuid(expected, initiatorMuid);

    expected.push_back(0x00);
    expected.push_back(static_cast<uint8_t>(device->ProductInstanceId.size() & 0x7F));
    expected.push_back(static_cast<uint8_t>((device->ProductInstanceId.size() >> 7) & 0x7F));

    for (auto const character : device->ProductInstanceId)
    {
        expected.push_back(static_cast<uint8_t>(character));
    }

    VERIFY_ARE_EQUAL(reply.size(), expected.size());
    VERIFY_IS_TRUE(reply == expected, L"the reply carries the product instance id the device declares");

    VERIFY_ARE_EQUAL(replyStatus, (uint8_t)0x00);
    VERIFY_IS_TRUE(
        replyInformation == std::vector<uint8_t>(expected.begin() + 16, expected.end()),
        L"the decoded message hands back the same id");

    // No other status is defined, so the responder leaves it to the application.
    sendInquiry(0x05);

    VERIFY_IS_TRUE(handedToApplication.wait(3000), L"an undefined status reaches the application");

    {
        // Messages are handled in order, so the first inquiry would be here already if it had been
        // handed on as well as answered.
        std::lock_guard<std::mutex> guard(handedLock);

        VERIFY_ARE_EQUAL(handedStatuses.size(), (size_t)1);
        VERIFY_ARE_EQUAL(handedStatuses[0], (uint8_t)0x05);
    }

    session.MessageReceived(replyToken);
    responder.MessageReceived(unansweredToken);

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSendsSevenBitJson()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateVirtualDevice(L"CI Seven Bit Device");

    auto responder = device->Device.CapabilityInquiry();

    winrt::hstring const manufacturer{ L"Caf\u00E9 Synth \u00FCber \U0001F3B9" };

    MidiDeviceInfo deviceInfo{};
    deviceInfo.Manufacturer(manufacturer);
    responder.DeviceInfo(deviceInfo);

    responder.SetResource(L"X-Names", L"", L"{\"name\":\"Gr\u00F6\u00DFe\"}");

    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    // M2-103-UM section 6.4: JSON without an encoding is ASCII, so anything else is escaped.
    for (auto const resource : { L"DeviceInfo", L"X-Names" })
    {
        json::JsonObject header{};
        header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(resource));

        auto const response = session.GetPropertyDataAsync(muid, header).get();

        VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
        VERIFY_IS_TRUE(response.Body().Size() > 0);

        for (auto const value : response.Body())
        {
            VERIFY_IS_TRUE(value < 0x80);
        }

        VERIFY_IS_NOT_NULL(response.BodyAsJson());
    }

    auto const readBack = session.GetDeviceInfoAsync(muid).get();

    VERIFY_IS_NOT_NULL(readBack);
    VERIFY_ARE_EQUAL(readBack.Manufacturer(), manufacturer);

    json::JsonObject namesHeader{};
    namesHeader.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"X-Names"));

    auto const names = session.GetPropertyDataAsync(muid, namesHeader).get();

    VERIFY_ARE_EQUAL(
        names.BodyAsJson().GetObject().GetNamedString(L"name"),
        winrt::hstring{ L"Gr\u00F6\u00DFe" });

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceResourceListFollowsTheSpec()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateVirtualDevice(L"CI Resource List Device");

    auto responder = device->Device.CapabilityInquiry();

    // Only a custom resource, and no device info set by the application.
    responder.SetResource(L"X-Patch", L"", L"{\"a\":1}");
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    auto const resources = session.GetResourceListAsync(muid).get();

    VERIFY_IS_NOT_NULL(resources);

    // M2-105-UM: ResourceList isn't listed, and DeviceInfo is required of every device.
    VERIFY_IS_FALSE(resources.SupportsResource(L"ResourceList"));
    VERIFY_IS_TRUE(resources.SupportsResource(L"DeviceInfo"));
    VERIFY_IS_TRUE(resources.SupportsResource(L"X-Patch"));

    // A listed resource has to answer, so DeviceInfo is filled from the declared identity.
    auto const deviceInfo = session.GetDeviceInfoAsync(muid).get();

    VERIFY_IS_NOT_NULL(deviceInfo);
    VERIFY_IS_NOT_NULL(deviceInfo.Identity());
    VERIFY_ARE_EQUAL(deviceInfo.Identity().SystemExclusiveId().at(2), (uint8_t)0x41);

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceEndsSubscriptionsWhenDataGoes()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateVirtualDevice(L"CI Subscription End Device");

    auto responder = device->Device.CapabilityInquiry();

    responder.SetResource(L"X-Patch", L"", L"{\"a\":1}");
    responder.SetResourceSubscribable(L"X-Patch", true);
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    wil::unique_event ended{ wil::EventOptions::None };

    auto const token = session.PropertySubscriptionUpdated(
        [&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
        {
            if (args.IsSubscriptionEnded())
            {
                ended.SetEvent();
            }
        });

    // Removing the resource ends the subscriptions to it.
    auto const first = session.SubscribeAsync(muid, L"X-Patch", L"").get();
    VERIFY_IS_TRUE(first.IsActive());

    VERIFY_IS_TRUE(responder.RemoveResource(L"X-Patch", L""));

    VERIFY_IS_TRUE(ended.wait(5000), L"removing the resource ends the subscription");
    VERIFY_IS_FALSE(first.IsActive());

    // So does no longer allowing subscriptions to it.
    responder.SetResource(L"X-Patch", L"", L"{\"a\":2}");

    auto const second = session.SubscribeAsync(muid, L"X-Patch", L"").get();
    VERIFY_IS_TRUE(second.IsActive());

    responder.SetResourceSubscribable(L"X-Patch", false);

    VERIFY_IS_TRUE(ended.wait(5000), L"turning subscriptions off ends the subscription");
    VERIFY_IS_FALSE(second.IsActive());

    VERIFY_ARE_EQUAL(session.GetSubscriptions().Size(), (uint32_t)0);

    session.PropertySubscriptionUpdated(token);
    session.Close();
}
namespace
{
    // An initiator built by hand on the client end of a virtual device, so a test can send what a
    // session never would: an end for someone else's subscription, or no answer to an update. It
    // records what arrives and answers nothing on its own.
    struct FakeInitiator
    {
        MidiCapabilityInquiryTestResponder Endpoint{};

        FakeInitiator(MidiEndpointConnection const& connection, uint32_t muid)
        {
            Endpoint.Start(connection, muid);
            Endpoint.SetMessageHook([](MidiCapabilityInquiryMessage const&) { return true; });
        }

        ~FakeInitiator()
        {
            Endpoint.Stop();
        }
    };

    bool WaitFor(std::function<bool()> const& condition, uint32_t milliseconds)
    {
        auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);

        while (std::chrono::steady_clock::now() < deadline)
        {
            if (condition())
            {
                return true;
            }

            Sleep(10);
        }

        return condition();
    }

    std::vector<MidiCapabilityInquiryMessage> MessagesTo(
        FakeInitiator const& fake,
        MidiCapabilityInquiryMessageType const type)
    {
        std::vector<MidiCapabilityInquiryMessage> matching{};

        auto const muid = fake.Endpoint.Muid().AsCombined28BitValue();

        for (auto const& message : fake.Endpoint.ReceivedMessages())
        {
            if (message.MessageType() == type &&
                message.DestinationMuid() != nullptr &&
                message.DestinationMuid().AsCombined28BitValue() == muid)
            {
                matching.push_back(message);
            }
        }

        return matching;
    }

    MidiCapabilityInquiryMessage WaitForSubscriptionReply(FakeInitiator const& fake, uint8_t const requestId)
    {
        MidiCapabilityInquiryMessage found{ nullptr };

        WaitFor([&]()
        {
            for (auto const& message : MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply))
            {
                if (message.RequestId() == requestId)
                {
                    found = message;
                    return true;
                }
            }

            return false;
        }, 3000);

        return found;
    }

    winrt::hstring StartSubscription(
        FakeInitiator& fake,
        MidiUniqueId const& device,
        uint8_t const requestId,
        std::string const& resource)
    {
        fake.Endpoint.SendPropertyChunk(
            0x38, device, requestId, "{\"command\":\"start\",\"resource\":\"" + resource + "\"}", 1, 1, "");

        auto const reply = WaitForSubscriptionReply(fake, requestId);

        VERIFY_IS_NOT_NULL(reply);
        VERIFY_ARE_EQUAL(reply.Header().GetNamedNumber(L"status", 0), 200.0);

        return reply.Header().GetNamedString(L"subscribeId", L"");
    }

    int32_t EndSubscription(
        FakeInitiator& fake,
        MidiUniqueId const& device,
        uint8_t const requestId,
        winrt::hstring const& subscribeId)
    {
        fake.Endpoint.SendPropertyChunk(
            0x38, device, requestId,
            "{\"command\":\"end\",\"subscribeId\":\"" + winrt::to_string(subscribeId) + "\"}", 1, 1, "");

        auto const reply = WaitForSubscriptionReply(fake, requestId);

        VERIFY_IS_NOT_NULL(reply);

        return static_cast<int32_t>(reply.Header().GetNamedNumber(L"status", 0));
    }

    std::unique_ptr<VirtualDeviceUnderTest> CreateSubscribableDevice(
        std::wstring const& name,
        winrt::hstring const& value)
    {
        auto device = CreateVirtualDevice(name);

        auto responder = device->Device.CapabilityInquiry();

        responder.SetResource(L"X-Patch", L"", value);
        responder.SetResourceSubscribable(L"X-Patch", true);
        responder.IsEnabled(true);

        return device;
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceEndNeedsTheSubscriber()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateSubscribableDevice(L"CI Subscription Owner Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator owner(device->ClientConnection, 0x0234567);
    FakeInitiator other(device->ClientConnection, 0x0345678);

    auto const subscribeId = StartSubscription(owner, deviceMuid, 1, "X-Patch");

    // M2-103-UM Table 39: at most eight characters.
    VERIFY_IS_FALSE(subscribeId.empty());
    VERIFY_IS_TRUE(subscribeId.size() <= 8);

    for (auto const character : subscribeId)
    {
        VERIFY_IS_TRUE(
            (character >= L'a' && character <= L'z') ||
            (character >= L'0' && character <= L'9') ||
            character == L'_');
    }

    // Only the initiator that holds a subscription can end it, and an unknown ID isn't a success.
    VERIFY_ARE_EQUAL(EndSubscription(other, deviceMuid, 2, subscribeId), 404);
    VERIFY_ARE_EQUAL(EndSubscription(owner, deviceMuid, 3, L"zzz"), 404);

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1, L"the subscription is still there");

    VERIFY_ARE_EQUAL(EndSubscription(owner, deviceMuid, 4, subscribeId), 200);

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)0);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceUpdateRequestIdsAreNotReused()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateSubscribableDevice(L"CI Update Request Id Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator owner(device->ClientConnection, 0x0234567);

    VERIFY_IS_FALSE(StartSubscription(owner, deviceMuid, 1, "X-Patch").empty());

    // The initiator answers none of these, so each Request ID stays in use.
    for (uint32_t i = 0; i < 128; i++)
    {
        VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);
    }

    VERIFY_IS_TRUE(WaitFor([&]() { return MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).size() >= 128; }, 5000));

    auto const updates = MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry);

    std::set<uint8_t> requestIds{};

    for (auto const& update : updates)
    {
        requestIds.insert(update.RequestId());
    }

    VERIFY_ARE_EQUAL(requestIds.size(), (size_t)128);

    // All 128 IDs are waiting for an answer, so there's none left to send another update with.
    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)0);

    auto const sendsWithFreedId = [&](uint8_t const freed)
    {
        auto const before = MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).size();

        if (!WaitFor([&]() { return responder.NotifyResourceChanged(L"X-Patch", L"") == 1; }, 3000))
        {
            return false;
        }

        if (!WaitFor([&]() { return MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).size() > before; }, 3000))
        {
            return false;
        }

        return MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).back().RequestId() == freed;
    };

    // A reply frees its ID.
    auto const answered = updates[5].RequestId();
    owner.Endpoint.SendPropertyChunk(0x39, deviceMuid, answered, "{\"status\":200}", 1, 1, "");

    VERIFY_IS_TRUE(sendsWithFreedId(answered), L"the answered ID is used again");

    // So does a NAK for it.
    auto const refused = updates[6].RequestId();
    owner.Endpoint.SendAcknowledgment(
        true, deviceMuid, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry, 0x20, 0,
        { refused, 0, 0, 0, 0 });

    VERIFY_IS_TRUE(sendsWithFreedId(refused), L"the refused ID is used again");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceDropsSubscriberThatRejectsAnUpdate()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateSubscribableDevice(L"CI Rejected Update Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator owner(device->ClientConnection, 0x0234567);

    VERIFY_IS_FALSE(StartSubscription(owner, deviceMuid, 1, "X-Patch").empty());

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).empty(); }, 3000));

    auto const update = MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).front();

    // The initiator says it doesn't know this subscription, so the device stops sending to it.
    owner.Endpoint.SendPropertyChunk(0x39, deviceMuid, update.RequestId(), "{\"status\":404}", 1, 1, "");

    VERIFY_IS_TRUE(
        WaitFor([&]() { return responder.NotifyResourceChanged(L"X-Patch", L"") == 0; }, 3000),
        L"the subscriber is dropped");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSendsNotifyForLargeUpdates()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    std::wstring large{ L"{\"text\":\"" };
    large.append(3000, L'a');
    large.append(L"\"}");

    auto const device = CreateSubscribableDevice(L"CI Large Update Device", winrt::hstring{ large });
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator owner(device->ClientConnection, 0x0234567);

    auto const subscribeId = StartSubscription(owner, deviceMuid, 1, "X-Patch");

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).empty(); }, 3000));

    // Time for any further chunks to arrive.
    Sleep(300);

    // M2-103-UM section 11.1.1: data that needs more than one chunk is announced with notify, and
    // the initiator gets it with an inquiry of its own.
    auto const updates = MessagesTo(owner, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry);

    VERIFY_ARE_EQUAL(updates.size(), (size_t)1);
    VERIFY_ARE_EQUAL(updates[0].ChunkCount(), (uint16_t)1);
    VERIFY_ARE_EQUAL(updates[0].Header().GetNamedString(L"command", L""), winrt::hstring{ L"notify" });
    VERIFY_ARE_EQUAL(updates[0].Header().GetNamedString(L"subscribeId", L""), subscribeId);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceProgramListNeedsResIdWhenThereAreSeveral()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateVirtualDevice(L"CI Several Program Lists Device");

    auto responder = device->Device.CapabilityInquiry();

    for (auto const resourceId : { L"a", L"b" })
    {
        MidiProgramList programList{};

        MidiProgramListEntry entry{};
        entry.Title(winrt::hstring{ L"Program " } + resourceId);
        programList.Entries().Append(entry);

        responder.SetProgramList(resourceId, programList);
    }

    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    // M2-103-UM section 8.5: a resource with requireResId can't be asked for without one.
    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"ProgramList"));

    auto const withoutId = session.GetPropertyDataAsync(muid, header).get();
    VERIFY_ARE_NOT_EQUAL((int)withoutId.Status(), (int)MidiCapabilityInquiryStatus::Success);

    header.SetNamedValue(L"resId", json::JsonValue::CreateStringValue(L"b"));

    auto const withId = session.GetPropertyDataAsync(muid, header).get();
    VERIFY_ARE_EQUAL((int)withId.Status(), (int)MidiCapabilityInquiryStatus::Success);

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceStoredResourceCanBePaged()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const device = CreateVirtualDevice(L"CI Paged Resource Device");

    auto responder = device->Device.CapabilityInquiry();

    MidiResourceList resourceList{};
    MidiResourceListEntry entry{ L"X-Items" };
    entry.CanPaginate(true);
    resourceList.Entries().Append(entry);

    responder.ResourceList(resourceList);
    responder.SetResource(L"X-Items", L"", L"[1,2,3,4,5]");
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    // M2-103-UM section 8.6.2: a resource that declares canPaginate is sliced and reports totalCount.
    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"X-Items"));
    header.SetNamedValue(L"offset", json::JsonValue::CreateNumberValue(1));
    header.SetNamedValue(L"limit", json::JsonValue::CreateNumberValue(2));

    auto const page = session.GetPropertyDataAsync(muid, header).get();

    VERIFY_ARE_EQUAL((int)page.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(page.Header().GetNamedNumber(L"totalCount", -1), 5.0);

    auto const items = page.BodyAsJson().GetArray();

    VERIFY_ARE_EQUAL(items.Size(), (uint32_t)2);
    VERIFY_ARE_EQUAL(items.GetNumberAt(0), 2.0);
    VERIFY_ARE_EQUAL(items.GetNumberAt(1), 3.0);

    session.Close();
}
