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
#include <atomic>
#include <chrono>
#include <cwctype>
#include <functional>
#include <optional>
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

    std::unique_ptr<VirtualDeviceUnderTest> CreateVirtualDevice(
        std::wstring const& name,
        std::vector<MidiFunctionBlock> const& functionBlocks = {},
        bool const staticFunctionBlocks = true)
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
        declaredEndpointInfo.HasStaticFunctionBlocks(staticFunctionBlocks);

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

        for (auto const& block : functionBlocks)
        {
            config.FunctionBlocks().Append(block);
        }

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

    if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        // M2-101-UM section 5.8: a status the device can't answer gets a NAK, not silence.
        MidiCapabilityInquiryTestResponder observer{};
        observer.Start(device->ClientConnection, 0x0456789);
        observer.SetMessageHook([](MidiCapabilityInquiryMessage const&) { return true; });

        sendInquiry(0x05);

        MidiCapabilityInquiryMessage nak{ nullptr };

        auto const nakArrived = [&]()
            {
                for (auto const& message : observer.ReceivedMessages())
                {
                    if (message.MessageType() == MidiCapabilityInquiryMessageType::Nak &&
                        message.OriginalMessageType() == MidiCapabilityInquiryMessageType::EndpointInquiry &&
                        message.DestinationMuid() != nullptr &&
                        message.DestinationMuid().AsCombined28BitValue() == initiatorMuid)
                    {
                        nak = message;
                        return true;
                    }
                }

                return false;
            };

        for (int i = 0; i < 300 && !nakArrived(); i++)
        {
            Sleep(10);
        }

        VERIFY_IS_NOT_NULL(nak, L"an undefined status is answered with a NAK");
        VERIFY_ARE_EQUAL(nak.StatusCode(), (uint8_t)0x00);
        VERIFY_ARE_EQUAL(nak.SourceMuid().AsCombined28BitValue(), responderMuid);

        observer.Stop();

        std::lock_guard<std::mutex> guard(handedLock);
        VERIFY_ARE_EQUAL(handedStatuses.size(), (size_t)0, L"the responder owns this message, so it isn't handed on");
    }
    else
    {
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

namespace
{
    constexpr uint32_t BroadcastMuid{ 0x0FFFFFFF };

    MidiFunctionBlock MakeBlock(
        uint8_t const number,
        uint8_t const firstGroup,
        uint8_t const groupCount,
        uint8_t const ciVersion,
        bool const active = true)
    {
        MidiFunctionBlock block{};
        block.Number(number);
        block.Name(L"CI Block");
        block.IsActive(active);
        block.UIHint(MidiFunctionBlockUIHint::Bidirectional);
        block.FirstGroup(MidiGroup(firstGroup));
        block.GroupCount(groupCount);
        block.Direction(MidiFunctionBlockDirection::Bidirectional);
        block.RepresentsMidi10Connection(MidiFunctionBlockRepresentsMidi10Connection::Not10);
        block.MaxSystemExclusive8Streams(0);
        block.MidiCIMessageVersionFormat(ciVersion);

        return block;
    }

    void AppendMuid(std::vector<uint8_t>& bytes, uint32_t const muid)
    {
        bytes.push_back(static_cast<uint8_t>(muid & 0x7F));
        bytes.push_back(static_cast<uint8_t>((muid >> 7) & 0x7F));
        bytes.push_back(static_cast<uint8_t>((muid >> 14) & 0x7F));
        bytes.push_back(static_cast<uint8_t>((muid >> 21) & 0x7F));
    }

    std::vector<uint8_t> CiHeader(
        uint8_t const deviceId,
        uint8_t const messageType,
        uint8_t const version,
        uint32_t const source,
        uint32_t const destination)
    {
        std::vector<uint8_t> bytes{ 0x7E, deviceId, 0x0D, messageType, version };

        AppendMuid(bytes, source);
        AppendMuid(bytes, destination);

        return bytes;
    }

    std::vector<uint8_t> DiscoveryPayload(uint32_t const source)
    {
        auto bytes = CiHeader(0x7F, 0x70, 0x02, source, BroadcastMuid);

        // Identity, categories (profiles and property exchange), a 512 byte receivable size, and
        // output path 0.
        bytes.insert(bytes.end(), { 0x00, 0x00, 0x41, 0x0B, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00 });
        bytes.push_back(0x0C);
        bytes.insert(bytes.end(), { 0x00, 0x04, 0x00, 0x00 });
        bytes.push_back(0x00);

        return bytes;
    }

    struct ReceivedOnGroup
    {
        MidiCapabilityInquiryMessage Message{ nullptr };
        uint8_t Group{ 0 };
    };

    std::vector<ReceivedOnGroup> Received(
        FakeInitiator const& fake,
        MidiCapabilityInquiryMessageType const type,
        std::optional<uint32_t> const destination)
    {
        std::vector<ReceivedOnGroup> matching{};

        auto const messages = fake.Endpoint.ReceivedMessages();
        auto const groups = fake.Endpoint.ReceivedGroups();

        for (size_t i = 0; i < messages.size() && i < groups.size(); i++)
        {
            auto const& message = messages[i];

            if (message.MessageType() != type)
            {
                continue;
            }

            if (destination.has_value() &&
                (message.DestinationMuid() == nullptr ||
                 message.DestinationMuid().AsCombined28BitValue() != destination.value()))
            {
                continue;
            }

            matching.push_back({ message, groups[i] });
        }

        return matching;
    }

    std::vector<uint8_t> DataOf(MidiCapabilityInquiryMessage const& message)
    {
        std::vector<uint8_t> bytes{};

        for (auto const value : message.Data())
        {
            bytes.push_back(value);
        }

        return bytes;
    }

    struct InvalidatedRecord
    {
        uint32_t Invalidated{ 0 };
        uint32_t Replacement{ 0 };
        bool HasReplacement{ false };
        bool IsLocal{ false };
        bool HasGroup{ false };
        uint8_t Group{ 0 };
        bool HasFunctionBlock{ false };
        uint8_t FunctionBlock{ 0 };
    };

    struct InvalidationRecorder
    {
        std::mutex Lock{};
        std::vector<InvalidatedRecord> Records{};

        void Add(MidiMuidInvalidatedEventArgs const& args)
        {
            InvalidatedRecord record{};

            record.Invalidated = args.InvalidatedMuid() == nullptr ? 0 : args.InvalidatedMuid().AsCombined28BitValue();
            record.HasReplacement = args.ReplacementMuid() != nullptr;
            record.Replacement = record.HasReplacement ? args.ReplacementMuid().AsCombined28BitValue() : 0;
            record.IsLocal = args.IsLocal();
            record.HasGroup = args.Group() != nullptr;
            record.Group = record.HasGroup ? args.Group().Index() : 0;
            record.HasFunctionBlock = args.FunctionBlockNumber() != nullptr;
            record.FunctionBlock = record.HasFunctionBlock ? args.FunctionBlockNumber().Value() : 0;

            std::lock_guard<std::mutex> guard(Lock);
            Records.push_back(record);
        }

        std::vector<InvalidatedRecord> Snapshot()
        {
            std::lock_guard<std::mutex> guard(Lock);
            return Records;
        }
    };

    bool IsGapClosureDisabled()
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
            return true;
        }

        return false;
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceGivesEachFunctionBlockItsOwnMuid()
{
    if (IsGapClosureDisabled()) return;

    // Two blocks that take part in MIDI-CI, and one that declares no MIDI-CI support.
    auto const device = CreateVirtualDevice(
        L"CI Function Block Device",
        { MakeBlock(0, 0, 2, 0x02), MakeBlock(1, 2, 1, 0x02), MakeBlock(2, 3, 1, 0x00) });

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    FakeInitiator fake(device->ClientConnection, 0x0222222);

    for (uint8_t group = 0; group < 4; group++)
    {
        fake.Endpoint.SendRawSystemExclusive(DiscoveryPayload(0x0222222), group);
    }

    VERIFY_IS_TRUE(WaitFor([&]() { return Received(fake, MidiCapabilityInquiryMessageType::DiscoveryReply, 0x0222222).size() >= 3; }, 3000));

    // Anything late, like an answer for the block without MIDI-CI, would arrive by now.
    Sleep(300);

    auto const replies = Received(fake, MidiCapabilityInquiryMessageType::DiscoveryReply, 0x0222222);
    VERIFY_ARE_EQUAL(replies.size(), (size_t)3, L"one reply per group that has a MIDI-CI block");

    auto const block0 = responder.GetMuid(0).AsCombined28BitValue();
    auto const block1 = responder.GetMuid(1).AsCombined28BitValue();

    VERIFY_ARE_NOT_EQUAL(block0, block1, L"each block has its own MUID");

    std::set<uint8_t> groupsAnswered{};

    for (auto const& reply : replies)
    {
        groupsAnswered.insert(reply.Group);

        auto const data = DataOf(reply.Message);
        VERIFY_IS_TRUE(data.size() > 30);

        auto const source = reply.Message.SourceMuid().AsCombined28BitValue();

        if (reply.Group == 2)
        {
            VERIFY_ARE_EQUAL(source, block1);
            VERIFY_ARE_EQUAL(data[30], (uint8_t)1, L"the reply names the block it speaks for");
        }
        else
        {
            VERIFY_ARE_EQUAL(source, block0);
            VERIFY_ARE_EQUAL(data[30], (uint8_t)0);
        }
    }

    VERIFY_IS_TRUE(groupsAnswered == std::set<uint8_t>({ 0, 1, 2 }), L"group 3 has no MIDI-CI block and stays quiet");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceInvalidatesMuidWhenBlockMoves()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Moving Block Device", { MakeBlock(0, 0, 1, 0x02) }, false);

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    InvalidationRecorder recorder{};
    auto const token = responder.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { recorder.Add(args); });

    auto const original = responder.GetMuid(0).AsCombined28BitValue();

    FakeInitiator observer(device->ClientConnection, 0x0333333);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, 1, 1, 0x02)));

    VERIFY_IS_TRUE(WaitFor([&]() { return !recorder.Snapshot().empty(); }, 3000), L"MuidInvalidated is raised");

    auto const records = recorder.Snapshot();
    auto const replacement = responder.GetMuid(0).AsCombined28BitValue();

    VERIFY_ARE_NOT_EQUAL(replacement, original, L"the block draws a new MUID");
    VERIFY_ARE_EQUAL(records[0].Invalidated, original);
    VERIFY_IS_TRUE(records[0].IsLocal);
    VERIFY_IS_TRUE(records[0].HasReplacement);
    VERIFY_ARE_EQUAL(records[0].Replacement, replacement);
    VERIFY_IS_TRUE(records[0].HasFunctionBlock);
    VERIFY_ARE_EQUAL(records[0].FunctionBlock, (uint8_t)0);

    VERIFY_IS_TRUE(WaitFor([&]()
        {
            for (auto const& invalidate : Received(observer, MidiCapabilityInquiryMessageType::InvalidateMuid, BroadcastMuid))
            {
                if (invalidate.Message.TargetMuid() != nullptr &&
                    invalidate.Message.TargetMuid().AsCombined28BitValue() == original)
                {
                    return true;
                }
            }

            return false;
        }, 3000), L"the old MUID is withdrawn on the wire");

    responder.MuidInvalidated(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceRejectsAddressedPropertyInquiry()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Addressed PE Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    FakeInitiator fake(device->ClientConnection, 0x0444444);

    // Property Exchange addresses the whole function block (7F). A channel address is malformed.
    fake.Endpoint.SendPropertyChunk(0x34, responder.GetMuid(0), 5, "{\"resource\":\"DeviceInfo\"}", 1, 1, "", 0x00);

    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0444444).empty(); }, 3000));

    auto const nak = Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0444444)[0].Message;

    VERIFY_ARE_EQUAL((int)nak.OriginalMessageType(), (int)MidiCapabilityInquiryMessageType::PropertyGetDataInquiry);
    VERIFY_ARE_EQUAL(nak.StatusCode(), (uint8_t)0x41);

    Sleep(200);
    VERIFY_IS_TRUE(Received(fake, MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply, 0x0444444).empty());

    // The same request to the whole block is answered.
    fake.Endpoint.SendPropertyChunk(0x34, responder.GetMuid(0), 6, "{\"resource\":\"DeviceInfo\"}", 1, 1, "");

    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(fake, MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply, 0x0444444).empty(); }, 3000));
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceNaksReservedVersionBits()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Reserved Version Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    FakeInitiator fake(device->ClientConnection, 0x0555555);

    auto inquiry = CiHeader(0x7F, 0x72, 0x12, 0x0555555, responder.GetMuid(0).AsCombined28BitValue());
    inquiry.push_back(0x00);

    fake.Endpoint.SendRawSystemExclusive(inquiry);

    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0555555).empty(); }, 3000));

    auto const nak = Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0555555)[0].Message;

    VERIFY_ARE_EQUAL((int)nak.OriginalMessageType(), (int)MidiCapabilityInquiryMessageType::EndpointInquiry);
    VERIFY_ARE_EQUAL(nak.StatusCode(), (uint8_t)0x02);
    VERIFY_ARE_EQUAL(DataOf(nak)[4], (uint8_t)0x02, L"the NAK is written in our own format");

    Sleep(200);
    VERIFY_IS_TRUE(Received(fake, MidiCapabilityInquiryMessageType::EndpointInquiryReply, 0x0555555).empty());
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceNaksUnansweredInquiries()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Fallback NAK Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);
    responder.NakUnansweredInquiries(true);

    std::atomic<uint32_t> raised{ 0 };
    std::atomic<bool> claim{ false };

    auto const token = responder.UnansweredInquiryReceived([&](auto&&, MidiUnansweredInquiryReceivedEventArgs const& args)
        {
            raised++;
            args.Handled(claim.load());
        });

    FakeInitiator fake(device->ClientConnection, 0x0666666);

    auto const target = responder.GetMuid(0).AsCombined28BitValue();

    // 0x50 is a message type M2-101-UM doesn't define, so nothing in the responder answers it.
    fake.Endpoint.SendRawSystemExclusive(CiHeader(0x7F, 0x50, 0x02, 0x0666666, target));

    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0666666).empty(); }, 3000));

    auto const nak = Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0666666)[0].Message;
    VERIFY_ARE_EQUAL((int)nak.OriginalMessageType(), 0x50);
    VERIFY_ARE_EQUAL(nak.StatusCode(), (uint8_t)0x01);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)1, L"the application is asked first");

    // Claimed by the application: no NAK.
    claim = true;
    fake.Endpoint.SendRawSystemExclusive(CiHeader(0x7F, 0x50, 0x02, 0x0666666, target));
    VERIFY_IS_TRUE(WaitFor([&]() { return raised.load() == 2; }, 3000));

    // Never for a broadcast, an ACK or a NAK.
    claim = false;
    fake.Endpoint.SendRawSystemExclusive(CiHeader(0x7F, 0x50, 0x02, 0x0666666, BroadcastMuid));

    auto ack = CiHeader(0x7F, 0x7D, 0x02, 0x0666666, target);
    ack.insert(ack.end(), { 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    fake.Endpoint.SendRawSystemExclusive(ack);

    auto nakIn = CiHeader(0x7F, 0x7F, 0x02, 0x0666666, target);
    nakIn.insert(nakIn.end(), { 0x50, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    fake.Endpoint.SendRawSystemExclusive(nakIn);

    Sleep(500);

    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::Nak, 0x0666666).size(), (size_t)1);
    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::Ack, 0x0666666).size(), (size_t)0);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)2);

    responder.UnansweredInquiryReceived(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceHonorsInvalidateMuid()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Invalidate Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    InvalidationRecorder recorder{};
    auto const token = responder.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { recorder.Add(args); });

    FakeInitiator peer(device->ClientConnection, 0x0777777);
    FakeInitiator other(device->ClientConnection, 0x0788888);

    // The peer introduces itself, so the responder holds something about it.
    peer.Endpoint.SendRawSystemExclusive(DiscoveryPayload(0x0777777));
    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(peer, MidiCapabilityInquiryMessageType::DiscoveryReply, 0x0777777).empty(); }, 3000));

    // An Invalidate MUID acts on its Target MUID, not on the sender.
    auto invalidatePeer = CiHeader(0x7F, 0x7E, 0x02, 0x0788888, BroadcastMuid);
    AppendMuid(invalidatePeer, 0x0777777);
    other.Endpoint.SendRawSystemExclusive(invalidatePeer);

    VERIFY_IS_TRUE(WaitFor([&]() { return !recorder.Snapshot().empty(); }, 3000));

    auto records = recorder.Snapshot();
    VERIFY_ARE_EQUAL(records[0].Invalidated, (uint32_t)0x0777777);
    VERIFY_IS_FALSE(records[0].IsLocal);
    VERIFY_IS_FALSE(records[0].HasReplacement);

    // The responder's own MUID: it draws a fresh one.
    auto const original = responder.GetMuid(0).AsCombined28BitValue();

    auto invalidateLocal = CiHeader(0x7F, 0x7E, 0x02, 0x0788888, BroadcastMuid);
    AppendMuid(invalidateLocal, original);
    other.Endpoint.SendRawSystemExclusive(invalidateLocal);

    VERIFY_IS_TRUE(WaitFor([&]() { return recorder.Snapshot().size() >= 2; }, 3000));

    records = recorder.Snapshot();
    auto const replacement = responder.GetMuid(0).AsCombined28BitValue();

    VERIFY_ARE_NOT_EQUAL(replacement, original);
    VERIFY_ARE_EQUAL(records[1].Invalidated, original);
    VERIFY_IS_TRUE(records[1].IsLocal);
    VERIFY_IS_TRUE(records[1].HasReplacement);
    VERIFY_ARE_EQUAL(records[1].Replacement, replacement);
    VERIFY_IS_TRUE(records[1].HasFunctionBlock);
    VERIFY_ARE_EQUAL(records[1].FunctionBlock, (uint8_t)0x7F, L"no function blocks are declared, so the whole group");

    // A MUID nobody knows changes nothing.
    auto invalidateUnknown = CiHeader(0x7F, 0x7E, 0x02, 0x0788888, BroadcastMuid);
    AppendMuid(invalidateUnknown, 0x0799999);
    other.Endpoint.SendRawSystemExclusive(invalidateUnknown);

    Sleep(300);
    VERIFY_ARE_EQUAL(recorder.Snapshot().size(), (size_t)2);
    VERIFY_ARE_EQUAL(responder.GetMuid(0).AsCombined28BitValue(), replacement);

    responder.MuidInvalidated(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceResolvesMuidCollision()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Collision Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    auto const original = responder.GetMuid(0).AsCombined28BitValue();

    FakeInitiator observer(device->ClientConnection, 0x0123456);

    // Someone else picked the same MUID and asks who is out there.
    auto const sameMuid = original;
    observer.Endpoint.SendRawSystemExclusive(DiscoveryPayload(sameMuid));

    VERIFY_IS_TRUE(WaitFor([&]()
        {
            for (auto const& invalidate : Received(observer, MidiCapabilityInquiryMessageType::InvalidateMuid, BroadcastMuid))
            {
                if (invalidate.Message.TargetMuid() != nullptr &&
                    invalidate.Message.TargetMuid().AsCombined28BitValue() == original)
                {
                    return true;
                }
            }

            return false;
        }, 3000), L"the responder withdraws the colliding MUID");

    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(observer, MidiCapabilityInquiryMessageType::DiscoveryReply, original).empty(); }, 3000));

    auto const replacement = responder.GetMuid(0).AsCombined28BitValue();
    auto const reply = Received(observer, MidiCapabilityInquiryMessageType::DiscoveryReply, original)[0].Message;

    VERIFY_ARE_NOT_EQUAL(replacement, original);
    VERIFY_ARE_EQUAL(reply.SourceMuid().AsCombined28BitValue(), replacement, L"the Discovery is answered under the new MUID");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceIgnoresItsOwnEcho()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Echo Device");

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    FakeInitiator fake(device->ClientConnection, 0x0246802);

    fake.Endpoint.SendRawSystemExclusive(DiscoveryPayload(0x0246802));
    VERIFY_IS_TRUE(WaitFor([&]() { return !Received(fake, MidiCapabilityInquiryMessageType::DiscoveryReply, 0x0246802).empty(); }, 3000));

    auto const original = responder.GetMuid(0).AsCombined28BitValue();
    auto const sent = DataOf(Received(fake, MidiCapabilityInquiryMessageType::DiscoveryReply, 0x0246802)[0].Message);

    // A loop in the wiring hands the responder its own reply back, byte for byte.
    fake.Endpoint.SendRawSystemExclusive(sent);
    Sleep(300);

    VERIFY_ARE_EQUAL(responder.GetMuid(0).AsCombined28BitValue(), original, L"an exact echo isn't a collision");

    // The same MUID with a different product identity is another device.
    auto different = sent;
    different[15] = static_cast<uint8_t>((different[15] + 1) & 0x7F);
    fake.Endpoint.SendRawSystemExclusive(different);

    VERIFY_IS_TRUE(WaitFor([&]() { return responder.GetMuid(0).AsCombined28BitValue() != original; }, 3000), L"a different reply under our MUID is a collision");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceInfoNamesTheEndpoint()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Named Endpoint Device");

    auto responder = device->Device.CapabilityInquiry();

    // Property Exchange is only on once there's something to serve. The default DeviceInfo
    // comes with it.
    responder.SetResource(L"X-Anything", L"", L"{}");
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const deviceInfo = session.GetDeviceInfoAsync(found.GetAt(0).Muid()).get();
    VERIFY_IS_NOT_NULL(deviceInfo);
    VERIFY_ARE_EQUAL(std::wstring{ deviceInfo.Model() }, std::wstring{ L"CI Named Endpoint Device" });

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestSessionAcceptsMessagesFromMemberGroups()
{
    if (IsGapClosureDisabled()) return;

    // Block 0 spans groups 1 and 2 (indexes 0 and 1). Block 1 is on group 3 alone.
    auto const device = CreateVirtualDevice(
        L"CI Member Group Device",
        { MakeBlock(0, 0, 2, 0x02), MakeBlock(1, 2, 1, 0x02) });

    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    // The client endpoint learns the function blocks from the device, which takes a moment.
    VERIFY_IS_TRUE(WaitFor([&]()
    {
        auto const info = MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(
            device->ClientConnection.ConnectedEndpointDeviceId());

        return info != nullptr && info.GetDeclaredFunctionBlocks().Size() >= 2;
    }, 5000), L"the client endpoint declares both blocks");

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(1000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1, L"only block 0 is on the session's group");

    auto const blockMuid = responder.GetMuid(0).AsCombined28BitValue();
    VERIFY_ARE_EQUAL(found.GetAt(0).Muid().AsCombined28BitValue(), blockMuid);

    std::mutex lock{};
    std::vector<std::pair<uint32_t, uint8_t>> received{};

    auto const token = session.MessageReceived([&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
    {
        if (args.Message().MessageType() != MidiCapabilityInquiryMessageType::ProfileEnabledReport)
        {
            return;
        }

        std::lock_guard<std::mutex> guard(lock);
        received.push_back({ args.Message().SourceMuid().AsCombined28BitValue(), args.Group().Index() });
    });

    // The device's side of the connection, used only to send reports as the device would.
    MidiCapabilityInquiryTestResponder deviceSide{};
    deviceSide.AnswerDiscovery(false);
    deviceSide.SetMessageHook([](MidiCapabilityInquiryMessage const&) { return true; });
    deviceSide.Start(device->DeviceConnection, 0x0135791);

    auto const report = [](uint32_t const source)
    {
        auto bytes = CiHeader(0x7F, 0x24, 0x02, source, BroadcastMuid);
        bytes.insert(bytes.end(), { 0x7E, 0x01, 0x02, 0x03, 0x04 });
        bytes.insert(bytes.end(), { 0x00, 0x00 });
        return bytes;
    };

    // An unknown MUID on a member group, and the right MUID on a group outside its block.
    deviceSide.SendRawSystemExclusive(report(0x0135791), 1);
    deviceSide.SendRawSystemExclusive(report(blockMuid), 3);

    // The discovered block's MUID on the other group of its block.
    deviceSide.SendRawSystemExclusive(report(blockMuid), 1);

    auto const count = [&]()
    {
        std::lock_guard<std::mutex> guard(lock);
        return received.size();
    };

    VERIFY_IS_TRUE(WaitFor([&]() { return count() >= 1; }, 3000), L"a report from a member group arrives");
    Sleep(300);

    deviceSide.Stop();
    session.MessageReceived(token);

    std::lock_guard<std::mutex> guard(lock);
    VERIFY_ARE_EQUAL(received.size(), (size_t)1, L"nothing from an unknown MUID or a group outside the block");
    VERIFY_ARE_EQUAL(received[0].first, blockMuid);
    VERIFY_ARE_EQUAL(received[0].second, (uint8_t)1);

    session.Close();
}
// ---------------------------------------------------------------- managed profiles

namespace
{
    std::vector<uint8_t> IdBytesOf(MidiProfileId const& id)
    {
        return { id.IdByte1(), id.IdByte2(), id.IdByte3(), id.IdByte4(), id.IdByte5() };
    }

    std::vector<uint8_t> ProfileMessage(
        uint8_t const deviceId,
        uint8_t const messageType,
        uint32_t const source,
        uint32_t const destination,
        std::vector<uint8_t> const& tail = {})
    {
        auto bytes = CiHeader(deviceId, messageType, 0x02, source, destination);
        bytes.insert(bytes.end(), tail.begin(), tail.end());
        return bytes;
    }

    std::vector<uint8_t> SetProfileMessage(
        bool const on,
        uint8_t const deviceId,
        uint32_t const source,
        uint32_t const destination,
        std::vector<uint8_t> const& id,
        uint16_t const channelCount = 0)
    {
        auto tail = id;
        tail.push_back(static_cast<uint8_t>(channelCount & 0x7F));
        tail.push_back(static_cast<uint8_t>((channelCount >> 7) & 0x7F));

        return ProfileMessage(deviceId, on ? 0x22 : 0x23, source, destination, tail);
    }

    struct ProfileReport
    {
        MidiCapabilityInquiryMessageType Type{};
        uint8_t DeviceId{ 0 };
        uint8_t Group{ 0 };
        std::vector<uint8_t> Id{};
        uint16_t ChannelCount{ 0 };
    };

    std::vector<ProfileReport> ProfileReports(FakeInitiator const& fake)
    {
        std::vector<ProfileReport> reports{};

        auto const messages = fake.Endpoint.ReceivedMessages();
        auto const groups = fake.Endpoint.ReceivedGroups();

        for (size_t i = 0; i < messages.size() && i < groups.size(); i++)
        {
            auto const type = messages[i].MessageType();

            if (type != MidiCapabilityInquiryMessageType::ProfileAddedReport &&
                type != MidiCapabilityInquiryMessageType::ProfileRemovedReport &&
                type != MidiCapabilityInquiryMessageType::ProfileEnabledReport &&
                type != MidiCapabilityInquiryMessageType::ProfileDisabledReport)
            {
                continue;
            }

            ProfileReport report{};
            report.Type = type;
            report.DeviceId = messages[i].DeviceId();
            report.Group = groups[i];
            report.Id = messages[i].ProfileId() == nullptr ? std::vector<uint8_t>{} : IdBytesOf(messages[i].ProfileId());
            report.ChannelCount = messages[i].ProfileChannelCount();

            reports.push_back(report);
        }

        return reports;
    }

    // The device side of a managed profile test: one block on groups 0 and 1, enabled, and a fake
    // initiator on the client end.
    struct ManagedProfileRig
    {
        std::unique_ptr<VirtualDeviceUnderTest> Device{};
        MidiCapabilityInquiryDeviceResponder Responder{ nullptr };
        std::unique_ptr<FakeInitiator> Fake{};
        uint32_t BlockMuid{ 0 };
        uint32_t FakeMuid{ 0x0777777 };
    };

    std::unique_ptr<ManagedProfileRig> CreateManagedProfileRig(std::wstring const& name)
    {
        auto rig = std::make_unique<ManagedProfileRig>();

        rig->Device = CreateVirtualDevice(name, { MakeBlock(0, 0, 2, 0x02) });
        rig->Responder = rig->Device->Device.CapabilityInquiry();
        rig->Responder.IsEnabled(true);
        rig->BlockMuid = rig->Responder.GetMuid(0).AsCombined28BitValue();
        rig->Fake = std::make_unique<FakeInitiator>(rig->Device->ClientConnection, rig->FakeMuid);

        return rig;
    }

    MidiProfileAddress ChannelAddress(uint8_t const group, uint8_t const channel)
    {
        return MidiProfileAddress::CreateChannel(0, MidiGroup(group), MidiChannel(channel));
    }

    std::vector<ReceivedOnGroup> WaitForMessages(
        FakeInitiator const& fake,
        MidiCapabilityInquiryMessageType const type,
        uint32_t const destination,
        size_t const count,
        uint32_t const milliseconds = 3000)
    {
        WaitFor([&]() { return Received(fake, type, destination).size() >= count; }, milliseconds);
        return Received(fake, type, destination);
    }

    size_t WaitForReports(FakeInitiator const& fake, size_t const count, uint32_t const milliseconds = 3000)
    {
        WaitFor([&]() { return ProfileReports(fake).size() >= count; }, milliseconds);
        return ProfileReports(fake).size();
    }

    std::vector<uint8_t> const DefaultCcFull{ 0x7E, 0x21, 0x00, 0x01, 0x01 };
    std::vector<uint8_t> const DefaultCcPartial{ 0x7E, 0x21, 0x00, 0x01, 0x00 };
    std::vector<uint8_t> const DefaultCcHighest{ 0x7E, 0x21, 0x00, 0x01, 0x7F };

    MidiProfileId ProfileIdOf(std::vector<uint8_t> const& bytes)
    {
        return MidiProfileId(bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceLegacyProfileInquiryEndsWithBlockList()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Legacy Profile Order Device");

    auto responder = device->Device.CapabilityInquiry();

    auto const channelProfile = MidiProfileId::CreateStandardDefined(0x01, 0x01, 0x01, 0x01);
    auto const groupProfile = MidiProfileId::CreateStandardDefined(0x01, 0x02, 0x01, 0x01);
    auto const blockProfile = MidiProfileId::CreateStandardDefined(0x01, 0x03, 0x01, 0x01);

    auto list = [](MidiProfileId const& id)
    {
        auto vector = winrt::single_threaded_vector<MidiProfileId>();
        vector.Append(id);
        return vector;
    };

    responder.SetProfiles(0x7F, list(blockProfile), winrt::single_threaded_vector<MidiProfileId>());
    responder.SetProfiles(0x7E, winrt::single_threaded_vector<MidiProfileId>(), list(groupProfile));
    responder.SetProfiles(0x03, list(channelProfile), winrt::single_threaded_vector<MidiProfileId>());
    responder.IsEnabled(true);

    FakeInitiator fake(device->ClientConnection, 0x0717171);
    auto const target = responder.GetMuid(0).AsCombined28BitValue();

    fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x7F, 0x20, 0x0717171, target), 0);

    auto replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, 0x0717171, 3);
    Sleep(300);
    replies = Received(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, 0x0717171);

    VERIFY_ARE_EQUAL(replies.size(), (size_t)3, L"the channel list, the group list and the block list");
    VERIFY_ARE_EQUAL(replies[0].Message.DeviceId(), (uint8_t)0x03);
    VERIFY_ARE_EQUAL(replies[1].Message.DeviceId(), (uint8_t)0x7E);
    VERIFY_ARE_EQUAL(replies[2].Message.DeviceId(), (uint8_t)0x7F, L"the block list comes last");
    VERIFY_IS_TRUE(replies[2].Message.EnabledProfiles().GetAt(0).IsSameProfileAs(blockProfile));

    for (auto const& reply : replies)
    {
        VERIFY_ARE_EQUAL(reply.Group, (uint8_t)0, L"a legacy list answers on the inquiry group");
    }

    // A legacy list doesn't take Set Profile On for the app.
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x7E, 0x0717171, target, IdBytesOf(groupProfile)), 0);
    Sleep(500);
    VERIFY_ARE_EQUAL(ProfileReports(fake).size(), (size_t)0);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceManagedProfileInquiryOrder()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateManagedProfileRig(L"CI Managed Profile Order Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    auto const groupProfile = MidiProfileId::CreateStandardDefined(0x02, 0x01, 0x01, 0x01);
    auto const blockProfile = MidiProfileId::CreateStandardDefined(0x03, 0x01, 0x01, 0x01);

    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1));
    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(1, 0), ProfileIdOf(DefaultCcPartial), true, 1));
    VERIFY_IS_TRUE(responder.AddProfile(MidiProfileAddress::CreateGroup(0, MidiGroup(static_cast<uint8_t>(0))), groupProfile, true, 0));
    VERIFY_IS_TRUE(responder.AddProfile(MidiProfileAddress::CreateFunctionBlock(0), blockProfile, false, 0));

    // Not a member of the block, a duplicate, and a standard profile claiming level 7F.
    VERIFY_IS_FALSE(responder.AddProfile(ChannelAddress(3, 0), ProfileIdOf(DefaultCcFull), false, 1));
    VERIFY_IS_FALSE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1));
    VERIFY_IS_FALSE(responder.AddProfile(ChannelAddress(0, 1), ProfileIdOf(DefaultCcHighest), false, 1));

    VERIFY_ARE_EQUAL(responder.GetProfiles().Size(), (uint32_t)4);

    fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x7F, 0x20, rig->FakeMuid, rig->BlockMuid), 0);

    auto replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, rig->FakeMuid, 5);
    Sleep(300);
    replies = Received(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, rig->FakeMuid);

    VERIFY_ARE_EQUAL(replies.size(), (size_t)5);

    // Channels first, each on its own group.
    VERIFY_ARE_EQUAL(replies[0].Message.DeviceId(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(replies[0].Group, (uint8_t)0);
    VERIFY_ARE_EQUAL(replies[0].Message.DisabledProfiles().Size(), (uint32_t)1);
    VERIFY_ARE_EQUAL(replies[1].Message.DeviceId(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(replies[1].Group, (uint8_t)1);
    VERIFY_ARE_EQUAL(replies[1].Message.EnabledProfiles().Size(), (uint32_t)1);
    VERIFY_IS_TRUE(replies[1].Message.EnabledProfiles().GetAt(0).IsSameProfileAs(ProfileIdOf(DefaultCcPartial)));

    // Then 7E on each member group.
    VERIFY_ARE_EQUAL(replies[2].Message.DeviceId(), (uint8_t)0x7E);
    VERIFY_ARE_EQUAL(replies[2].Group, (uint8_t)0);
    VERIFY_ARE_EQUAL(replies[2].Message.EnabledProfiles().Size(), (uint32_t)1);
    VERIFY_ARE_EQUAL(replies[3].Message.DeviceId(), (uint8_t)0x7E);
    VERIFY_ARE_EQUAL(replies[3].Group, (uint8_t)1);
    VERIFY_ARE_EQUAL(replies[3].Message.EnabledProfiles().Size() + replies[3].Message.DisabledProfiles().Size(), (uint32_t)0);

    // Exactly one 7F, last.
    VERIFY_ARE_EQUAL(replies[4].Message.DeviceId(), (uint8_t)0x7F);
    VERIFY_ARE_EQUAL(replies[4].Message.DisabledProfiles().Size(), (uint32_t)1);

    // A direct inquiry gets that address only, and an empty answer is still an answer.
    fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x05, 0x20, rig->FakeMuid, rig->BlockMuid), 1);

    replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, rig->FakeMuid, 6);
    VERIFY_ARE_EQUAL(replies.size(), (size_t)6);
    VERIFY_ARE_EQUAL(replies[5].Message.DeviceId(), (uint8_t)0x05);
    VERIFY_ARE_EQUAL(replies[5].Group, (uint8_t)1);
    VERIFY_ARE_EQUAL(replies[5].Message.EnabledProfiles().Size() + replies[5].Message.DisabledProfiles().Size(), (uint32_t)0);

    fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x00, 0x20, rig->FakeMuid, rig->BlockMuid), 1);

    replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, rig->FakeMuid, 7);
    VERIFY_ARE_EQUAL(replies.size(), (size_t)7);
    VERIFY_ARE_EQUAL(replies[6].Message.EnabledProfiles().Size(), (uint32_t)1, L"channel 1 of group 2 is its own address");
    VERIFY_ARE_EQUAL(replies[6].Message.DisabledProfiles().Size(), (uint32_t)0);

    // A reserved device ID is malformed.
    fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x10, 0x20, rig->FakeMuid, rig->BlockMuid), 0);

    auto const naks = WaitForMessages(fake, MidiCapabilityInquiryMessageType::Nak, rig->FakeMuid, 1);
    VERIFY_ARE_EQUAL(naks.size(), (size_t)1);
    VERIFY_ARE_EQUAL(naks[0].Message.StatusCode(), (uint8_t)0x41);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceProfileChangeFollowsTheApplication()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateManagedProfileRig(L"CI Managed Profile Change Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    struct Seen
    {
        std::vector<uint8_t> Requested{};
        std::vector<uint8_t> Registered{};
        bool TurnOn{ false };
        uint32_t Initiator{ 0 };
    };

    std::mutex lock{};
    std::vector<Seen> seen{};
    std::atomic<int> mode{ 0 };
    MidiProfileChangeRequestedEventArgs held{ nullptr };
    winrt::Windows::Foundation::Deferral deferral{ nullptr };

    auto const token = responder.ProfileChangeRequested([&](auto&&, MidiProfileChangeRequestedEventArgs const& args)
    {
        Seen entry{};
        entry.Requested = IdBytesOf(args.Request().RequestedProfileId());
        entry.Registered = IdBytesOf(args.Request().Profile().ProfileId());
        entry.TurnOn = args.Request().TurnOnRequested();
        entry.Initiator = args.Request().InitiatorMuid().AsCombined28BitValue();

        switch (mode.load())
        {
        case 1:
            // Once refused, a request stays refused.
            args.Accept(false);
            args.Accept(true);
            break;

        case 2:
            {
                std::lock_guard<std::mutex> guard(lock);
                held = args;
                deferral = args.GetDeferral();
            }
            break;

        default:
            break;
        }

        std::lock_guard<std::mutex> guard(lock);
        seen.push_back(entry);
    });

    // Section 2: the same channel number on two groups, with different levels of Default CC.
    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1));
    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(1, 0), ProfileIdOf(DefaultCcPartial), false, 1));

    auto const reportCount = WaitForReports(fake, 2);
    VERIFY_ARE_EQUAL(reportCount, (size_t)2, L"two Added reports");

    auto const seenCount = [&]()
    {
        std::lock_guard<std::mutex> guard(lock);
        return seen.size();
    };

    // 7F asks for the highest level supported at that address: on group 2 that's partial.
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x00, rig->FakeMuid, rig->BlockMuid, DefaultCcHighest, 1), 1);

    VERIFY_ARE_EQUAL(WaitForReports(fake, 3), (size_t)3);
    auto reports = ProfileReports(fake);

    VERIFY_ARE_EQUAL((int)reports[2].Type, (int)MidiCapabilityInquiryMessageType::ProfileEnabledReport);
    VERIFY_ARE_EQUAL(reports[2].Group, (uint8_t)1);
    VERIFY_ARE_EQUAL(reports[2].DeviceId, (uint8_t)0x00);
    VERIFY_IS_TRUE(reports[2].Id == DefaultCcPartial, L"the report gives the real ID");
    VERIFY_ARE_EQUAL(reports[2].ChannelCount, (uint16_t)1);

    VERIFY_ARE_EQUAL(seenCount(), (size_t)1);

    {
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_IS_TRUE(seen[0].Requested == DefaultCcHighest);
        VERIFY_IS_TRUE(seen[0].Registered == DefaultCcPartial);
        VERIFY_IS_TRUE(seen[0].TurnOn);
        VERIFY_ARE_EQUAL(seen[0].Initiator, rig->FakeMuid);
    }

    for (auto const& state : responder.GetProfiles())
    {
        auto const group = state.Address().Group().Index();
        VERIFY_ARE_EQUAL(state.IsEnabled(), group == 1, L"only the group 2 registration is on");
    }

    // Already on: the state is reported again without asking the application.
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x00, rig->FakeMuid, rig->BlockMuid, DefaultCcHighest, 1), 1);
    VERIFY_ARE_EQUAL(WaitForReports(fake, 4), (size_t)4);
    VERIFY_ARE_EQUAL((int)ProfileReports(fake)[3].Type, (int)MidiCapabilityInquiryMessageType::ProfileEnabledReport);
    VERIFY_ARE_EQUAL(seenCount(), (size_t)1);

    // A refusal leaves it on, and says so.
    mode = 1;
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(false, 0x00, rig->FakeMuid, rig->BlockMuid, DefaultCcPartial), 1);
    VERIFY_ARE_EQUAL(WaitForReports(fake, 5), (size_t)5);
    reports = ProfileReports(fake);
    VERIFY_ARE_EQUAL((int)reports[4].Type, (int)MidiCapabilityInquiryMessageType::ProfileEnabledReport);
    VERIFY_IS_TRUE(reports[4].Id == DefaultCcPartial);
    VERIFY_ARE_EQUAL(seenCount(), (size_t)2);

    // A deferral holds the answer until it completes.
    mode = 2;
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(false, 0x00, rig->FakeMuid, rig->BlockMuid, DefaultCcPartial), 1);

    VERIFY_IS_TRUE(WaitFor([&]() { return seenCount() == 3; }, 3000));
    Sleep(300);
    VERIFY_ARE_EQUAL(ProfileReports(fake).size(), (size_t)5, L"nothing is reported while the deferral is held");

    {
        std::lock_guard<std::mutex> guard(lock);
        deferral.Complete();
        deferral = nullptr;
        held = nullptr;
    }

    VERIFY_ARE_EQUAL(WaitForReports(fake, 6), (size_t)6);
    reports = ProfileReports(fake);
    VERIFY_ARE_EQUAL((int)reports[5].Type, (int)MidiCapabilityInquiryMessageType::ProfileDisabledReport);
    VERIFY_IS_TRUE(reports[5].Id == DefaultCcPartial);

    // A deferral that outlives the two second budget is a refusal.
    auto const start = std::chrono::steady_clock::now();
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x00, rig->FakeMuid, rig->BlockMuid, DefaultCcPartial, 1), 1);

    VERIFY_ARE_EQUAL(WaitForReports(fake, 7, 5000), (size_t)7);
    auto const elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    LOG_OUTPUT(L"Expired deferral answered after %lld ms", static_cast<long long>(elapsed));

    VERIFY_IS_GREATER_THAN_OR_EQUAL(elapsed, (long long)1800);
    VERIFY_ARE_EQUAL((int)ProfileReports(fake)[6].Type, (int)MidiCapabilityInquiryMessageType::ProfileDisabledReport);

    {
        std::lock_guard<std::mutex> guard(lock);
        held.Accept(true);
        deferral.Complete();
    }

    Sleep(200);

    for (auto const& state : responder.GetProfiles())
    {
        VERIFY_IS_FALSE(state.IsEnabled(), L"a late answer changes nothing");
    }

    mode = 0;

    // Nothing at the address is NAK 03, and a profile that isn't there is NAK 04.
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x05, rig->FakeMuid, rig->BlockMuid, DefaultCcFull, 1), 0);
    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x00, rig->FakeMuid, rig->BlockMuid, { 0x7E, 0x22, 0x00, 0x01, 0x01 }, 1), 0);

    auto const naks = WaitForMessages(fake, MidiCapabilityInquiryMessageType::Nak, rig->FakeMuid, 2);
    VERIFY_ARE_EQUAL(naks.size(), (size_t)2);
    VERIFY_ARE_EQUAL(naks[0].Message.StatusCode(), (uint8_t)0x03);
    VERIFY_ARE_EQUAL((int)naks[0].Message.OriginalMessageType(), 0x22);
    VERIFY_ARE_EQUAL(naks[1].Message.StatusCode(), (uint8_t)0x04);

    responder.ProfileChangeRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceAnswersProfileDetails()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateManagedProfileRig(L"CI Managed Profile Details Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    std::vector<uint8_t> const multiChannel{ 0x7E, 0x31, 0x00, 0x01, 0x01 };
    auto const address = ChannelAddress(0, 2);

    VERIFY_IS_TRUE(responder.AddProfile(address, ProfileIdOf(multiChannel), false, 2));

    // Current count and maximum, two seven bit bytes each. A maximum below the registered width
    // is refused.
    auto details = winrt::single_threaded_vector<uint8_t>({ 0x02, 0x00, 0x04, 0x00 });
    VERIFY_IS_TRUE(responder.SetProfileDetails(address, ProfileIdOf(multiChannel), 0x00, details));
    VERIFY_IS_FALSE(responder.SetProfileDetails(address, ProfileIdOf(multiChannel), 0x00, winrt::single_threaded_vector<uint8_t>({ 0x02, 0x00, 0x01, 0x00 })));
    VERIFY_IS_FALSE(responder.SetProfileDetails(address, ProfileIdOf(multiChannel), 0x05, winrt::single_threaded_vector<uint8_t>({ 0x80 })));

    auto const inquire = [&](std::vector<uint8_t> const& id, uint8_t const target)
    {
        auto tail = id;
        tail.push_back(target);
        fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x02, 0x28, rig->FakeMuid, rig->BlockMuid, tail), 0);
    };

    inquire(multiChannel, 0x00);

    auto replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileDetailsInquiryReply, rig->FakeMuid, 1);
    VERIFY_ARE_EQUAL(replies.size(), (size_t)1);
    VERIFY_ARE_EQUAL(replies[0].Message.ProfileInquiryTarget(), (uint8_t)0x00);

    auto data = replies[0].Message.ProfileData();
    VERIFY_ARE_EQUAL(data.Size(), (uint32_t)4);
    VERIFY_ARE_EQUAL(data.GetAt(0), (uint8_t)0x00, L"the current count is zero while disabled");
    VERIFY_ARE_EQUAL(data.GetAt(2), (uint8_t)0x04);

    VERIFY_IS_TRUE(responder.SetProfileEnabled(address, ProfileIdOf(multiChannel), true));

    inquire(multiChannel, 0x00);

    replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileDetailsInquiryReply, rig->FakeMuid, 2);
    VERIFY_ARE_EQUAL(replies.size(), (size_t)2);
    VERIFY_ARE_EQUAL(replies[1].Message.ProfileData().GetAt(0), (uint8_t)0x02, L"and the real width while enabled");

    // A target with no data is general NAK 00. A profile that isn't there is NAK 04.
    inquire(multiChannel, 0x05);
    inquire({ 0x7E, 0x31, 0x00, 0x01, 0x02 }, 0x00);

    auto const naks = WaitForMessages(fake, MidiCapabilityInquiryMessageType::Nak, rig->FakeMuid, 2);
    VERIFY_ARE_EQUAL(naks.size(), (size_t)2);
    VERIFY_ARE_EQUAL(naks[0].Message.StatusCode(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(naks[1].Message.StatusCode(), (uint8_t)0x04, L"Details looks the profile up exactly");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceManagedProfileRouteSequence()
{
    if (IsGapClosureDisabled()) return;

    // What Patchbay does: handler first, then enable, then publish and toggle as the route changes.
    auto const device = CreateVirtualDevice(L"CI Managed Profile Route Device", { MakeBlock(0, 0, 2, 0x02) });
    auto responder = device->Device.CapabilityInquiry();

    std::atomic<uint32_t> raised{ 0 };
    auto const token = responder.ProfileChangeRequested([&](auto&&, auto&&) { raised++; });

    responder.IsEnabled(true);

    FakeInitiator fake(device->ClientConnection, 0x0787878);

    auto const address = ChannelAddress(1, 4);
    auto const partial = ProfileIdOf(DefaultCcPartial);
    auto const full = ProfileIdOf(DefaultCcFull);

    VERIFY_IS_TRUE(responder.AddProfile(address, partial, false, 1));
    VERIFY_IS_TRUE(responder.SetProfileEnabled(address, partial, true));
    VERIFY_IS_TRUE(responder.SetProfileEnabled(address, partial, true), L"already on is not an error");
    VERIFY_IS_TRUE(responder.SetProfileEnabled(address, partial, false));
    VERIFY_IS_TRUE(responder.SetProfileEnabled(address, partial, true));

    // A mutually exclusive level: the old one goes off before the new one comes on.
    VERIFY_IS_TRUE(responder.AddProfile(address, full, true, 1));

    VERIFY_IS_TRUE(responder.RemoveProfile(address, full));
    VERIFY_IS_TRUE(responder.RemoveProfile(address, partial));
    VERIFY_IS_FALSE(responder.RemoveProfile(address, partial));

    VERIFY_ARE_EQUAL(WaitForReports(fake, 10), (size_t)10);
    Sleep(300);

    auto const reports = ProfileReports(fake);
    VERIFY_ARE_EQUAL(reports.size(), (size_t)10);

    using type = MidiCapabilityInquiryMessageType;

    std::vector<std::pair<type, std::vector<uint8_t>>> const expected
    {
        { type::ProfileAddedReport, DefaultCcPartial },
        { type::ProfileEnabledReport, DefaultCcPartial },
        { type::ProfileDisabledReport, DefaultCcPartial },
        { type::ProfileEnabledReport, DefaultCcPartial },
        { type::ProfileAddedReport, DefaultCcFull },
        { type::ProfileDisabledReport, DefaultCcPartial },
        { type::ProfileEnabledReport, DefaultCcFull },
        { type::ProfileDisabledReport, DefaultCcFull },
        { type::ProfileRemovedReport, DefaultCcFull },
        { type::ProfileRemovedReport, DefaultCcPartial },
    };

    for (size_t i = 0; i < expected.size(); i++)
    {
        VERIFY_ARE_EQUAL((int)reports[i].Type, (int)expected[i].first);
        VERIFY_IS_TRUE(reports[i].Id == expected[i].second);
        VERIFY_ARE_EQUAL(reports[i].Group, (uint8_t)1);
        VERIFY_ARE_EQUAL(reports[i].DeviceId, (uint8_t)4);
    }

    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)0, L"local changes don't ask the application");
    VERIFY_ARE_EQUAL(responder.GetProfiles().Size(), (uint32_t)0);

    responder.ProfileChangeRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceLegacyAndManagedProfilesDontMix()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Profile Opt In Device", { MakeBlock(0, 0, 1, 0x02) });
    auto responder = device->Device.CapabilityInquiry();
    responder.IsEnabled(true);

    auto legacy = winrt::single_threaded_vector<MidiProfileId>();
    legacy.Append(MidiProfileId::CreateStandardDefined(0x01, 0x01, 0x01, 0x01));

    auto const empty = winrt::single_threaded_vector<MidiProfileId>();

    responder.SetProfiles(0x7F, legacy, empty);
    VERIFY_IS_FALSE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1),
        L"a legacy list is in use");

    responder.SetProfiles(0x7F, empty, empty);
    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1));

    // Once managed, the legacy list is left alone.
    responder.SetProfiles(0x7F, legacy, empty);

    FakeInitiator fake(device->ClientConnection, 0x0797979);
    auto const target = responder.GetMuid(0).AsCombined28BitValue();

    fake.Endpoint.SendRawSystemExclusive(ProfileMessage(0x7F, 0x20, 0x0797979, target), 0);

    auto replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, 0x0797979, 2);
    Sleep(300);
    replies = Received(fake, MidiCapabilityInquiryMessageType::ProfileInquiryReply, 0x0797979);

    VERIFY_ARE_EQUAL(replies.size(), (size_t)2);
    VERIFY_ARE_EQUAL(replies[0].Message.DeviceId(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(replies[1].Message.DeviceId(), (uint8_t)0x7F);
    VERIFY_ARE_EQUAL(replies[1].Message.EnabledProfiles().Size(), (uint32_t)0);
}

void MidiCapabilityInquirySessionTests::TestSessionManagesProfilesOnAVirtualDevice()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Session Profile Device", { MakeBlock(0, 0, 2, 0x02) });
    auto responder = device->Device.CapabilityInquiry();

    std::atomic<bool> refuse{ false };
    auto const token = responder.ProfileChangeRequested([&](auto&&, MidiProfileChangeRequestedEventArgs const& args)
    {
        if (refuse.load())
        {
            args.Accept(false);
        }
    });

    responder.IsEnabled(true);

    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1));
    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(1, 0), ProfileIdOf(DefaultCcPartial), false, 1));

    std::vector<uint8_t> const multiChannel{ 0x7E, 0x31, 0x00, 0x01, 0x01 };
    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(0, 2), ProfileIdOf(multiChannel), true, 2));
    VERIFY_IS_TRUE(responder.SetProfileDetails(ChannelAddress(0, 2), ProfileIdOf(multiChannel), 0x00,
        winrt::single_threaded_vector<uint8_t>({ 0x02, 0x00, 0x04, 0x00 })));

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(600);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();
    session.ResponseTimeoutMilliseconds(1500);

    auto const all = session.GetAllProfilesAsync(muid).get();
    VERIFY_ARE_EQUAL((int)all.Status(), (int)MidiCapabilityInquiryStatus::Success);

    auto const replies = all.Replies();
    VERIFY_ARE_EQUAL(replies.Size(), (uint32_t)4, L"channel 1 and 3 on group 1, channel 1 on group 2, then the block");

    bool sawGroupTwo{ false };

    for (auto const& reply : replies)
    {
        VERIFY_ARE_EQUAL((int)reply.Status(), (int)MidiCapabilityInquiryStatus::Success);

        if (reply.DeviceId() == 0x00 && reply.Group() != nullptr && reply.Group().Index() == 1)
        {
            sawGroupTwo = true;
            VERIFY_IS_TRUE(reply.DisabledProfiles().GetAt(0).IsSameProfileAs(ProfileIdOf(DefaultCcPartial)));
        }
    }

    VERIFY_IS_TRUE(sawGroupTwo, L"each reply keeps the group it arrived on");
    VERIFY_ARE_EQUAL(replies.GetAt(replies.Size() - 1).DeviceId(), (uint8_t)0x7F);

    // The use case: ask for the highest level and get the real one back.
    auto change = session.SetProfileOnAsync(muid, ChannelAddress(1, 0), ProfileIdOf(DefaultCcHighest), 1).get();

    VERIFY_ARE_EQUAL((int)change.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_TRUE(change.RequestedStateReached());
    VERIFY_IS_NOT_NULL(change.Report());
    VERIFY_ARE_EQUAL((int)change.Report().MessageType(), (int)MidiCapabilityInquiryMessageType::ProfileEnabledReport);
    VERIFY_IS_TRUE(IdBytesOf(change.Report().ProfileId()) == DefaultCcPartial);

    // A refusal is a successful exchange that didn't reach the requested state.
    refuse = true;
    change = session.SetProfileOffAsync(muid, ChannelAddress(1, 0), ProfileIdOf(DefaultCcPartial)).get();

    VERIFY_ARE_EQUAL((int)change.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_FALSE(change.RequestedStateReached());
    VERIFY_ARE_EQUAL((int)change.Report().MessageType(), (int)MidiCapabilityInquiryMessageType::ProfileEnabledReport);
    refuse = false;

    // An unused address is a NAK, with no report.
    change = session.SetProfileOnAsync(muid, ChannelAddress(0, 9), ProfileIdOf(DefaultCcFull), 1).get();

    VERIFY_ARE_EQUAL((int)change.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_IS_NULL(change.Report());
    VERIFY_IS_NOT_NULL(change.Nak());
    VERIFY_ARE_EQUAL(change.Nak().StatusCode(), (uint8_t)0x03);

    auto details = session.GetProfileDetailsAsync(muid, ChannelAddress(0, 2), ProfileIdOf(multiChannel), 0x00).get();

    VERIFY_ARE_EQUAL((int)details.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(details.InquiryTarget(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(details.TargetData().Size(), (uint32_t)4);
    VERIFY_ARE_EQUAL(details.TargetData().GetAt(0), (uint8_t)0x02);
    VERIFY_IS_TRUE(IdBytesOf(details.ProfileId()) == multiChannel);

    details = session.GetProfileDetailsAsync(muid, ChannelAddress(0, 2), ProfileIdOf(DefaultCcFull), 0x00).get();
    VERIFY_ARE_EQUAL((int)details.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(details.Nak().StatusCode(), (uint8_t)0x04);

    responder.ProfileChangeRequested(token);
    session.Close();
}

namespace
{
    // The value every Set test starts from.
    constexpr wchar_t SetTestPatch[] = L"{\"volume\":10,\"name\":\"a\",\"list\":[1,2,3],\"nested\":{\"x\":1,\"y\":2}}";

    // A virtual device with one stored resource that allows partial Sets, and an initiator that
    // records what the device sends. The initiator goes first when this is destroyed.
    struct SetRig
    {
        std::unique_ptr<VirtualDeviceUnderTest> Device{};
        MidiCapabilityInquiryDeviceResponder Responder{ nullptr };
        MidiUniqueId DeviceMuid{ nullptr };
        std::unique_ptr<FakeInitiator> Fake{};
    };

    std::unique_ptr<SetRig> CreateSetRig(std::wstring const& name, uint32_t const fakeMuid)
    {
        auto rig = std::make_unique<SetRig>();

        rig->Device = CreateVirtualDevice(name);
        rig->Responder = rig->Device->Device.CapabilityInquiry();

        rig->Responder.SetResource(L"X-Patch", L"", SetTestPatch);
        rig->Responder.SetResourceSubscribable(L"X-Patch", true);
        VERIFY_IS_TRUE(rig->Responder.SetResourceCanSet(L"X-Patch", MidiResourceListEntry::CanSetPartial()));
        rig->Responder.IsEnabled(true);

        rig->DeviceMuid = rig->Responder.GetMuid(0);
        rig->Fake = std::make_unique<FakeInitiator>(rig->Device->ClientConnection, fakeMuid);

        return rig;
    }

    MidiCapabilityInquiryMessage WaitForSetReply(FakeInitiator const& fake, uint8_t const requestId, uint32_t const milliseconds = 3000)
    {
        MidiCapabilityInquiryMessage found{ nullptr };

        WaitFor([&]()
        {
            for (auto const& message : MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply))
            {
                if (message.RequestId() == requestId)
                {
                    found = message;
                    return true;
                }
            }

            return false;
        }, milliseconds);

        return found;
    }

    int32_t SetReplyStatus(FakeInitiator& fake, uint8_t const requestId, uint32_t const milliseconds = 3000)
    {
        auto const reply = WaitForSetReply(fake, requestId, milliseconds);

        if (reply == nullptr || reply.Header() == nullptr)
        {
            return 0;
        }

        return static_cast<int32_t>(reply.Header().GetNamedNumber(L"status", 0));
    }

    int32_t SendSet(
        SetRig& rig,
        uint8_t const requestId,
        std::string const& header,
        std::string const& body,
        uint8_t const version = 0x02)
    {
        rig.Fake->Endpoint.SendPropertyChunk(0x36, rig.DeviceMuid, requestId, header, 1, 1, body, 0x7F, version);
        return SetReplyStatus(*rig.Fake, requestId);
    }

    // What the device holds now, through a Get.
    json::JsonObject StoredPatch(SetRig& rig, uint8_t const requestId)
    {
        rig.Fake->Endpoint.SendPropertyChunk(0x34, rig.DeviceMuid, requestId, "{\"resource\":\"X-Patch\"}", 1, 1, "");

        MidiCapabilityInquiryMessage reply{ nullptr };

        WaitFor([&]()
        {
            for (auto const& message : MessagesTo(*rig.Fake, MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply))
            {
                if (message.RequestId() == requestId)
                {
                    reply = message;
                    return true;
                }
            }

            return false;
        }, 3000);

        VERIFY_IS_NOT_NULL(reply);

        std::string text{};

        for (auto const value : reply.Body())
        {
            text.push_back(static_cast<char>(value));
        }

        json::JsonObject value{ nullptr };
        VERIFY_IS_TRUE(json::JsonObject::TryParse(winrt::to_hstring(text), value));

        return value;
    }

    bool StoredPatchIsUnchanged(SetRig& rig, uint8_t const requestId)
    {
        auto const value = StoredPatch(rig, requestId);
        return value.GetNamedNumber(L"volume", 0) == 10 && value.GetNamedString(L"name", L"") == L"a";
    }

    size_t AcknowledgmentsTo(FakeInitiator const& fake)
    {
        return MessagesTo(fake, MidiCapabilityInquiryMessageType::Ack).size();
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetPermissionAndLimits()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Set Permission Device");
    auto responder = device->Device.CapabilityInquiry();

    VERIFY_ARE_EQUAL(responder.GetResourceCanSet(L"X-Patch"), MidiResourceListEntry::CanSetNone());
    VERIFY_ARE_EQUAL(responder.ReceivablePropertySetMaximumSize(), (uint32_t)(256 * 1024));

    VERIFY_IS_FALSE(responder.TrySetReceivablePropertySetMaximumSize(0));
    VERIFY_IS_FALSE(responder.TrySetReceivablePropertySetMaximumSize(4 * 1024 * 1024 + 1));
    VERIFY_ARE_EQUAL(responder.ReceivablePropertySetMaximumSize(), (uint32_t)(256 * 1024));
    VERIFY_IS_TRUE(responder.TrySetReceivablePropertySetMaximumSize(1000));
    VERIFY_ARE_EQUAL(responder.ReceivablePropertySetMaximumSize(), (uint32_t)1000);

    // Identity and catalog resources are never writable, and the value has to be one M2-103-UM names.
    VERIFY_IS_FALSE(responder.SetResourceCanSet(L"DeviceInfo", MidiResourceListEntry::CanSetFull()));
    VERIFY_IS_FALSE(responder.SetResourceCanSet(L"ResourceList", MidiResourceListEntry::CanSetFull()));
    VERIFY_IS_FALSE(responder.SetResourceCanSet(L"ChannelList", MidiResourceListEntry::CanSetFull()));
    VERIFY_IS_FALSE(responder.SetResourceCanSet(L"", MidiResourceListEntry::CanSetFull()));
    VERIFY_IS_FALSE(responder.SetResourceCanSet(L"X-Patch", L"sometimes"));
    VERIFY_ARE_EQUAL(responder.GetResourceCanSet(L"DeviceInfo"), MidiResourceListEntry::CanSetNone());

    responder.SetResource(L"X-Patch", L"", L"{\"a\":1}");
    VERIFY_IS_TRUE(responder.SetResourceCanSet(L"X-Patch", MidiResourceListEntry::CanSetFull()));
    VERIFY_IS_TRUE(responder.SetResourceCanSet(L"X-Later", MidiResourceListEntry::CanSetPartial()));
    VERIFY_ARE_EQUAL(responder.GetResourceCanSet(L"X-Patch"), MidiResourceListEntry::CanSetFull());

    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const list = session.GetResourceListAsync(found.GetAt(0).Muid()).get();
    VERIFY_IS_NOT_NULL(list);

    auto const patch = list.GetEntry(L"X-Patch");
    VERIFY_IS_NOT_NULL(patch);
    VERIFY_ARE_EQUAL(patch.CanSet(), MidiResourceListEntry::CanSetFull());

    // Writable with no data yet: listed, so an initiator can find it.
    auto const later = list.GetEntry(L"X-Later");
    VERIFY_IS_NOT_NULL(later);
    VERIFY_ARE_EQUAL(later.CanSet(), MidiResourceListEntry::CanSetPartial());

    VERIFY_IS_TRUE(responder.SetResourceCanSet(L"X-Patch", MidiResourceListEntry::CanSetNone()));
    VERIFY_ARE_EQUAL(responder.GetResourceCanSet(L"X-Patch"), MidiResourceListEntry::CanSetNone());

    auto const after = session.GetResourceListAsync(found.GetAt(0).Muid()).get();
    VERIFY_IS_NOT_NULL(after);
    VERIFY_ARE_EQUAL(after.GetEntry(L"X-Patch").CanSet(), MidiResourceListEntry::CanSetNone());

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetRefusesBadRequests()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Set Refusal Device", 0x0123401);

    std::atomic<uint32_t> raised{ 0 };
    auto const token = rig->Responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const&) { raised++; });

    VERIFY_IS_TRUE(rig->Responder.SetResourceCanSet(L"X-Full", MidiResourceListEntry::CanSetFull()));
    rig->Responder.SetResource(L"X-Full", L"", L"{\"a\":1}");
    rig->Responder.SetResource(L"X-Fixed", L"", L"{\"a\":1}");

    VERIFY_ARE_EQUAL(SendSet(*rig, 1, "{\"resource\":\"X-Unknown\"}", "{\"a\":2}"), 404, L"unknown resource");
    VERIFY_ARE_EQUAL(SendSet(*rig, 2, "{\"resource\":\"X-Patch\",\"resId\":\"other\"}", "{\"a\":2}"), 404, L"unknown resId");
    VERIFY_ARE_EQUAL(SendSet(*rig, 3, "{\"resource\":\"X-Fixed\"}", "{\"a\":2}"), 405, L"not writable");
    VERIFY_ARE_EQUAL(SendSet(*rig, 4, "{\"resource\":\"X-Full\",\"setPartial\":true}", "{\"/a\":2}"), 405, L"full Sets only");
    VERIFY_ARE_EQUAL(SendSet(*rig, 5, "{\"resource\":\"DeviceInfo\"}", "{}"), 405, L"never writable");
    VERIFY_ARE_EQUAL(SendSet(*rig, 6, "{\"resource\":\"X-Patch\",\"mediaType\":\"application/octet-stream\"}", "{}"), 415);
    VERIFY_ARE_EQUAL(SendSet(*rig, 7, "{\"resource\":\"X-Patch\",\"mutualEncoding\":\"Mcoded7\"}", "{}"), 415);
    VERIFY_ARE_EQUAL(SendSet(*rig, 8, "{\"setPartial\":true}", "{}"), 400, L"no resource");
    VERIFY_ARE_EQUAL(SendSet(*rig, 9, "{\"resource\":\"X-Patch\",\"setPartial\":1}", "{}"), 400, L"setPartial isn't a Boolean");
    VERIFY_ARE_EQUAL(SendSet(*rig, 10, "{\"resource\":\"X-Patch\"}", "{\"volume\":"), 400, L"not JSON");
    VERIFY_ARE_EQUAL(SendSet(*rig, 11, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/missing\":1}"), 400, L"path doesn't exist");
    VERIFY_ARE_EQUAL(SendSet(*rig, 12, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/nested\":1,\"/nested/x\":2}"), 400, L"paths overlap");
    VERIFY_ARE_EQUAL(SendSet(*rig, 13, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/volume\":{\"a\":1}}"), 400, L"not a string, number or Boolean");
    VERIFY_ARE_EQUAL(SendSet(*rig, 14, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/list/3\":1}"), 400, L"index out of range");
    VERIFY_ARE_EQUAL(SendSet(*rig, 15, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/list/01\":1}"), 400, L"leading zero");
    VERIFY_ARE_EQUAL(SendSet(*rig, 16, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/na~2me\":1}"), 400, L"bad escape");
    VERIFY_ARE_EQUAL(SendSet(*rig, 17, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "[1]"), 400, L"not an object");

    VERIFY_IS_TRUE(rig->Responder.TrySetReceivablePropertySetMaximumSize(16));
    VERIFY_ARE_EQUAL(SendSet(*rig, 18, "{\"resource\":\"X-Patch\"}", "{\"volume\":12345678901234}"), 413);
    VERIFY_IS_TRUE(rig->Responder.TrySetReceivablePropertySetMaximumSize(256 * 1024));

    // The data ended early.
    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 19, "{\"resource\":\"X-Patch\"}", 2, 1, "{\"volume\":");
    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 19, "", 2, 0, "11}");
    VERIFY_ARE_EQUAL(SetReplyStatus(*rig->Fake, 19), 342);
    VERIFY_ARE_EQUAL(MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::Nak).size(), (size_t)0, L"chunk 0 isn't out of sequence");

    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)0, L"the application never sees a refused Set");
    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 20));

    // Media types ignore case. Accepted, and with no handler answering, the responder stores it.
    VERIFY_ARE_EQUAL(SendSet(*rig, 21, "{\"resource\":\"X-Patch\",\"mediaType\":\"Application/JSON\",\"mutualEncoding\":\"ASCII\"}", "{\"volume\":11}"), 200);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)1);
    VERIFY_ARE_EQUAL(StoredPatch(*rig, 22).GetNamedNumber(L"volume", 0), 11.0);

    rig->Responder.PropertySetRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetFollowsTheApplication()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Set Decision Device", 0x0123402);

    std::mutex lock{};
    std::vector<MidiPropertySetRequest> requests{};
    std::vector<bool> returns{};
    std::atomic<int> mode{ 0 };

    auto const record = [&](bool const returned)
    {
        std::lock_guard<std::mutex> guard(lock);
        returns.push_back(returned);
    };

    auto const first = rig->Responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const& args)
    {
        {
            std::lock_guard<std::mutex> guard(lock);
            requests.push_back(args.Request());
        }

        switch (mode.load())
        {
        case 1: record(args.TrySetResponse(200, L"", true)); break;
        case 2: record(args.TrySetResponse(405, L"Busy", false)); break;
        case 3: record(args.TrySetResponse(201, L"", false)); break;
        case 4: record(args.TrySetResponse(200, L"", false)); break;
        case 5: record(args.TrySetResponse(200, L"", true)); break;
        case 6: throw winrt::hresult_error(E_FAIL);
        default: break;
        }
    });

    auto const second = rig->Responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const& args)
    {
        switch (mode.load())
        {
        case 1: record(args.TrySetResponse(200, L"", false)); break;
        case 5: record(args.TrySetResponse(200, L"", true)); break;
        default: break;
        }
    });

    auto const takeReturns = [&]()
    {
        std::lock_guard<std::mutex> guard(lock);
        auto result = returns;
        returns.clear();
        return result;
    };

    auto const requestCount = [&]()
    {
        std::lock_guard<std::mutex> guard(lock);
        return requests.size();
    };

    auto const subscribeId = StartSubscription(*rig->Fake, rig->DeviceMuid, 100, "X-Patch");
    VERIFY_IS_FALSE(subscribeId.empty());

    auto const updates = [&]() { return MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).size(); };

    // Two handlers disagree about who writes the value: 500, nothing stored, nobody told.
    mode = 1;
    VERIFY_ARE_EQUAL(SendSet(*rig, 1, "{\"resource\":\"X-Patch\"}", "{\"volume\":20}"), 500);
    VERIFY_IS_TRUE(takeReturns() == std::vector<bool>({ true, false }));
    VERIFY_ARE_EQUAL(requestCount(), (size_t)1, L"raised once for the request");
    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 2));

    // A refusal keeps its own message.
    mode = 2;
    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 3, "{\"resource\":\"X-Patch\"}", 1, 1, "{\"volume\":20}");
    auto const refused = WaitForSetReply(*rig->Fake, 3);
    VERIFY_IS_NOT_NULL(refused);
    VERIFY_ARE_EQUAL(refused.Header().GetNamedNumber(L"status", 0), 405.0);
    VERIFY_ARE_EQUAL(refused.Header().GetNamedString(L"message", L""), winrt::hstring{ L"Busy" });
    takeReturns();

    // Accepted but not applied, and applied by the application itself: nothing stored either way.
    mode = 3;
    VERIFY_ARE_EQUAL(SendSet(*rig, 4, "{\"resource\":\"X-Patch\"}", "{\"volume\":20}"), 201);
    mode = 4;
    VERIFY_ARE_EQUAL(SendSet(*rig, 5, "{\"resource\":\"X-Patch\"}", "{\"volume\":20}"), 200);
    takeReturns();
    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 6));

    // A failing handler gives 500.
    mode = 6;
    VERIFY_ARE_EQUAL(SendSet(*rig, 7, "{\"resource\":\"X-Patch\"}", "{\"volume\":20}"), 500);
    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 8));

    VERIFY_ARE_EQUAL(updates(), (size_t)0, L"no automatic update without an SDK write");

    // Two handlers agree on 200/true: one write, one update to the subscriber.
    mode = 5;
    auto const beforeRequests = requestCount();
    VERIFY_ARE_EQUAL(SendSet(*rig, 9, "{\"resource\":\"X-Patch\",\"setPartial\":true}", "{\"/volume\":30,\"/nested/x\":5,\"/list/1\":\"two\",\"/name\":true}"), 200);
    VERIFY_IS_TRUE(takeReturns() == std::vector<bool>({ true, false }));

    auto const patched = StoredPatch(*rig, 10);
    VERIFY_ARE_EQUAL(patched.GetNamedNumber(L"volume", 0), 30.0);
    VERIFY_ARE_EQUAL(patched.GetNamedObject(L"nested").GetNamedNumber(L"x", 0), 5.0);
    VERIFY_ARE_EQUAL(patched.GetNamedObject(L"nested").GetNamedNumber(L"y", 0), 2.0);
    VERIFY_ARE_EQUAL(patched.GetNamedArray(L"list").GetStringAt(1), winrt::hstring{ L"two" });
    VERIFY_IS_TRUE(patched.GetNamedBoolean(L"name", false));

    VERIFY_IS_TRUE(WaitFor([&]() { return updates() == 1; }, 3000));
    Sleep(300);
    VERIFY_ARE_EQUAL(updates(), (size_t)1, L"subscribers are told once");

    // The request the application saw, as it arrived.
    MidiPropertySetRequest seen{ nullptr };
    {
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_ARE_EQUAL(requests.size(), beforeRequests + 1);
        seen = requests.back();
    }

    VERIFY_ARE_EQUAL(seen.Resource(), winrt::hstring{ L"X-Patch" });
    VERIFY_IS_TRUE(seen.IsPartial());
    VERIFY_ARE_EQUAL(seen.MediaType(), winrt::hstring{ L"application/json" });
    VERIFY_ARE_EQUAL(seen.MutualEncoding(), winrt::hstring{ L"ASCII" });
    VERIFY_ARE_EQUAL(seen.RequestId(), (uint8_t)9);
    VERIFY_ARE_EQUAL(seen.InitiatorMuid().AsCombined28BitValue(), (uint32_t)0x0123402);

    std::string body{};
    for (auto const value : seen.Body())
    {
        body.push_back(static_cast<char>(value));
    }
    VERIFY_ARE_EQUAL(body, std::string{ "{\"/volume\":30,\"/nested/x\":5,\"/list/1\":\"two\",\"/name\":true}" });

    rig->Responder.PropertySetRequested(first);
    rig->Responder.PropertySetRequested(second);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetDecisionTime()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Set Timing Device", 0x0123403);

    std::mutex lock{};
    std::vector<winrt::Windows::Foundation::Deferral> deferrals{};
    std::vector<MidiPropertySetRequestedEventArgs> held{};

    auto const token = rig->Responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const& args)
    {
        auto deferral = args.GetDeferral();
        std::lock_guard<std::mutex> guard(lock);
        deferrals.push_back(deferral);
        held.push_back(args);
    });

    // A MIDI-CI 1.1 peer: no Timeout Wait, and 341 after 2 seconds.
    auto started = std::chrono::steady_clock::now();
    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 1, "{\"resource\":\"X-Patch\"}", 1, 1, "{\"volume\":20}", 0x7F, 0x01);
    VERIFY_ARE_EQUAL(SetReplyStatus(*rig->Fake, 1, 5000), 341);
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    LOG_OUTPUT(L"341 after %lld ms", static_cast<long long>(elapsed));
    VERIFY_IS_TRUE(elapsed >= 1800 && elapsed < 4000);
    VERIFY_ARE_EQUAL(AcknowledgmentsTo(*rig->Fake), (size_t)0);

    {
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_IS_NOT_NULL(deferrals.back());

        // Too late now.
        VERIFY_IS_FALSE(held.back().TrySetResponse(200, L"", true));
        VERIFY_IS_TRUE(held.back().GetDeferral() == nullptr);
        deferrals.back().Complete();
    }

    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 2));

    // A MIDI-CI 1.2 peer: Timeout Wait at 1 second, so the decision outlives 2 seconds.
    started = std::chrono::steady_clock::now();
    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 3, "{\"resource\":\"X-Patch\"}", 1, 1, "{\"volume\":20}");

    VERIFY_IS_TRUE(WaitFor([&]() { return AcknowledgmentsTo(*rig->Fake) == 1; }, 3000));
    elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    LOG_OUTPUT(L"Timeout Wait after %lld ms", static_cast<long long>(elapsed));
    VERIFY_IS_TRUE(elapsed >= 800 && elapsed < 2000);

    auto const ack = MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::Ack).front();
    VERIFY_ARE_EQUAL((int)ack.OriginalMessageType(), 0x36);
    VERIFY_ARE_EQUAL(ack.StatusCode(), (uint8_t)0x10);
    VERIFY_ARE_EQUAL(ack.StatusData(), (uint8_t)0x64);
    VERIFY_ARE_EQUAL(ack.StatusDetails().GetAt(0), (uint8_t)3, L"the Request ID");
    VERIFY_ARE_EQUAL(ack.SourceVersion(), (uint8_t)0x02);

    Sleep(2500);
    VERIFY_IS_TRUE(WaitForSetReply(*rig->Fake, 3, 0) == nullptr, L"still deciding after 3 seconds");

    {
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_IS_TRUE(held.back().TrySetResponse(200, L"", true));
        deferrals.back().Complete();
    }

    VERIFY_ARE_EQUAL(SetReplyStatus(*rig->Fake, 3), 200);
    VERIFY_ARE_EQUAL(StoredPatch(*rig, 4).GetNamedNumber(L"volume", 0), 20.0);

    // The same peer says in Discovery that it uses MIDI-CI 1.1, then sends a 1.2 Set. That isn't
    // evidence of Timeout Wait support.
    auto discovery = DiscoveryPayload(0x0123403);
    discovery[4] = 0x01;
    discovery.pop_back();
    rig->Fake->Endpoint.SendRawSystemExclusive(discovery);
    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::DiscoveryReply).empty(); }, 3000));

    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 5, "{\"resource\":\"X-Patch\"}", 1, 1, "{\"volume\":40}");
    VERIFY_ARE_EQUAL(SetReplyStatus(*rig->Fake, 5, 5000), 341);
    VERIFY_ARE_EQUAL(AcknowledgmentsTo(*rig->Fake), (size_t)1, L"no new Timeout Wait");

    {
        // The first two were completed above. A Deferral can't be completed twice.
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_ARE_EQUAL(deferrals.size(), (size_t)3);
        deferrals.back().Complete();
    }

    rig->Responder.PropertySetRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetBeforeOptInIsTheApplications()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Set Before Opt In Device");
    auto responder = device->Device.CapabilityInquiry();
    responder.SetResource(L"X-Patch", L"", L"{\"a\":1}");
    responder.IsEnabled(true);

    std::atomic<uint32_t> received{ 0 };
    std::atomic<uint32_t> raised{ 0 };

    auto const messageToken = responder.MessageReceived([&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
    {
        if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::PropertySetDataInquiry)
        {
            received++;
        }
    });

    auto const setToken = responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const&) { raised++; });

    FakeInitiator fake(device->ClientConnection, 0x0123404);

    fake.Endpoint.SendPropertyChunk(0x36, responder.GetMuid(0), 1, "{\"resource\":\"X-Patch\"}", 1, 1, "{\"a\":2}");

    VERIFY_IS_TRUE(WaitFor([&]() { return received.load() == 1; }, 3000));
    Sleep(500);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)0);
    VERIFY_ARE_EQUAL(MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply).size(), (size_t)0);

    responder.MessageReceived(messageToken);
    responder.PropertySetRequested(setToken);
}