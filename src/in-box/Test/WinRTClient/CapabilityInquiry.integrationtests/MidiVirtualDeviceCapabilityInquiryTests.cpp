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
#include <thread>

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

        // The client endpoint learns the device's function blocks a little after it opens. A test
        // that starts before then sees no blocks, and a session drops replies from their groups.
        if (!functionBlocks.empty())
        {
            uint32_t declared{ 0 };

            for (int i = 0; i < 50; i++)
            {
                auto const info = MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(clientEndpointDeviceId);

                declared = info == nullptr ? 0 : info.GetDeclaredFunctionBlocks().Size();

                if (declared >= functionBlocks.size())
                {
                    break;
                }

                Sleep(100);
            }

            if (declared < functionBlocks.size())
            {
                LOG_OUTPUT(L"The client endpoint declared %u of the %u function blocks after 5 seconds.",
                    declared, static_cast<uint32_t>(functionBlocks.size()));
            }

            VERIFY_IS_TRUE(declared >= functionBlocks.size());
        }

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

    // Says how many Property Exchange requests at once the fake initiator takes, and waits for
    // the device to answer.
    void ReportRequestLimit(FakeInitiator& fake, MidiUniqueId const& device, uint8_t const limit)
    {
        auto const answers = [&]()
        {
            return MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiryReply).size();
        };

        auto const before = answers();

        fake.Endpoint.Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesInquiry(
            0, MidiGroup((uint8_t)0), fake.Endpoint.Muid(), device, limit, 0x02));

        VERIFY_IS_TRUE(WaitFor([&]() { return answers() > before; }, 3000));
    }

    std::vector<MidiCapabilityInquiryMessage> UpdatesTo(FakeInitiator const& fake)
    {
        return MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry);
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

    // The most requests at once an initiator can say it takes.
    ReportRequestLimit(owner, deviceMuid, 127);

    VERIFY_IS_FALSE(StartSubscription(owner, deviceMuid, 1, "X-Patch").empty());

    // The initiator answers none of these, so each Request ID stays in use.
    for (uint32_t i = 0; i < 127; i++)
    {
        VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);
    }

    VERIFY_IS_TRUE(WaitFor([&]() { return UpdatesTo(owner).size() >= 127; }, 5000));

    auto const updates = UpdatesTo(owner);

    std::set<uint8_t> unanswered{};

    for (auto const& update : updates)
    {
        unanswered.insert(update.RequestId());
    }

    VERIFY_ARE_EQUAL(unanswered.size(), (size_t)127);

    // Each answer lets one held update out, with an ID that isn't waiting for an answer.
    auto const sendsHeldUpdateAfter = [&](uint8_t const freed, std::function<void()> const& answer)
    {
        VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1, L"held, but counted");

        auto const before = UpdatesTo(owner).size();

        Sleep(200);
        VERIFY_ARE_EQUAL(UpdatesTo(owner).size(), before, L"nothing goes out until one is answered");

        answer();
        unanswered.erase(freed);

        if (!WaitFor([&]() { return UpdatesTo(owner).size() > before; }, 3000))
        {
            return false;
        }

        auto const used = UpdatesTo(owner).back().RequestId();
        auto const isFree = unanswered.count(used) == 0;

        unanswered.insert(used);

        return isFree;
    };

    // A reply answers an update.
    auto const answered = updates[5].RequestId();

    VERIFY_IS_TRUE(sendsHeldUpdateAfter(answered, [&]()
    {
        owner.Endpoint.SendPropertyChunk(0x39, deviceMuid, answered, "{\"status\":200}", 1, 1, "");
    }), L"a reply lets the held update out");

    // So does a NAK.
    auto const refused = updates[6].RequestId();

    VERIFY_IS_TRUE(sendsHeldUpdateAfter(refused, [&]()
    {
        owner.Endpoint.SendAcknowledgment(
            true, deviceMuid, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry, 0x20, 0,
            { refused, 0, 0, 0, 0 });
    }), L"a NAK lets the held update out");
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

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSendsLargeUpdatesInFull()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    std::wstring large{ L"{\"text\":\"" };
    large.append(3000, L'a');
    large.append(L"\"}");

    auto const device = CreateSubscribableDevice(L"CI Large Update Device", winrt::hstring{ L"{\"text\":\"small\"}" });
    auto responder = device->Device.CapabilityInquiry();

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const muid = found.GetAt(0).Muid();

    wil::unique_event updated{ wil::EventOptions::None };
    winrt::hstring command{};
    winrt::hstring body{};
    uint16_t chunkCount{ 0 };

    auto const token = session.PropertySubscriptionUpdated(
        [&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
        {
            command = args.Command();

            if (args.Update() != nullptr)
            {
                body = args.Update().BodyAsText();
                chunkCount = args.Update().ChunkCount();
            }

            updated.SetEvent();
        });

    auto const subscription = session.SubscribeAsync(muid, L"X-Patch", L"").get();
    VERIFY_IS_TRUE(subscription.IsActive());

    responder.SetResource(L"X-Patch", L"", winrt::hstring{ large });
    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    // An application built before notify existed never asks for the data after one, so the
    // device keeps sending full, in as many chunks as the data needs.
    VERIFY_IS_TRUE(updated.wait(5000), L"the update arrives");

    session.PropertySubscriptionUpdated(token);

    VERIFY_ARE_EQUAL(command, winrt::hstring{ L"full" });
    VERIFY_IS_TRUE(chunkCount > 1);
    VERIFY_ARE_EQUAL(body, winrt::hstring{ large });

    session.Close();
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

    // The block moves and grows. Moving a block to other groups without changing its size
    // currently stops the MIDI service, which is a separate defect.
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, 1, 2, 0x02)));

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

    auto const inquire = [&](std::vector<uint8_t> const& id, uint8_t const target, uint8_t const deviceId = 0x02)
    {
        auto tail = id;
        tail.push_back(target);
        fake.Endpoint.SendRawSystemExclusive(ProfileMessage(deviceId, 0x28, rig->FakeMuid, rig->BlockMuid, tail), 0);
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

    // An address with no profiles at all is NAK 03, as for Set Profile On and Off.
    inquire(multiChannel, 0x00, 0x05);

    auto const unused = WaitForMessages(fake, MidiCapabilityInquiryMessageType::Nak, rig->FakeMuid, 3);
    VERIFY_ARE_EQUAL(unused.size(), (size_t)3);
    VERIFY_ARE_EQUAL(unused[2].Message.DeviceId(), (uint8_t)0x05);
    VERIFY_ARE_EQUAL(unused[2].Message.StatusCode(), (uint8_t)0x03, L"channel 5 is not in use");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportsRequestHandling()
{
    auto const device = CreateVirtualDevice(L"CI Request Handling Device");

    // Supported exactly when the servicing gate is on.
    VERIFY_ARE_EQUAL(device->Device.CapabilityInquiry().SupportsRequestHandling(), Feature_Servicing_MIDICIApiGapClosure::IsEnabled());
}

void MidiCapabilityInquirySessionTests::TestDiscoveryAdvertisesManagedProfilesAndControllerNames()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Controller Mapping Device", { MakeBlock(0, 0, 1, 0x02) });
    auto responder = device->Device.CapabilityInquiry();
    auto const address = ChannelAddress(0, 0);
    auto const partial = ProfileIdOf(DefaultCcPartial);

    responder.SetResource(L"AllCtrlList", L"", LR"([{"title":"Filter cutoff","ctrlType":"cc","ctrlIndex":[74],"channel":1,"transmit":"none"}])");
    VERIFY_IS_TRUE(responder.AddProfile(address, partial, true, 1));
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);
    auto const peer = found.GetAt(0);
    VERIFY_IS_TRUE(peer.SupportsProfiles());
    VERIFY_IS_TRUE(peer.SupportsPropertyExchange());

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"AllCtrlList"));
    auto const reply = session.GetPropertyDataAsync(peer.Muid(), header).get();
    VERIFY_ARE_EQUAL((int)reply.Status(), (int)MidiCapabilityInquiryStatus::Success);
    auto const controls = reply.BodyAsJson().GetArray();
    VERIFY_ARE_EQUAL(controls.Size(), (uint32_t)1);
    VERIFY_IS_TRUE(controls.GetObjectAt(0).GetNamedString(L"title") == L"Filter cutoff");

    auto const off = session.SetProfileOffAsync(peer.Muid(), address, partial).get();
    VERIFY_IS_TRUE(off.RequestedStateReached());
    VERIFY_IS_TRUE((responder.SupportedCategories() & MidiCapabilityInquiryCategories::ProfileConfiguration) != MidiCapabilityInquiryCategories::None,
        L"A disabled profile is still available.");
    VERIFY_IS_TRUE(responder.RemoveProfile(address, partial));
    VERIFY_IS_TRUE(responder.SupportedCategories() == MidiCapabilityInquiryCategories::PropertyExchange);
    session.Close();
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

    VERIFY_IS_TRUE(responder.RemoveProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull)));
    VERIFY_IS_TRUE(responder.SupportedCategories() == MidiCapabilityInquiryCategories::None,
        L"An empty legacy list must not advertise profiles after the last managed profile is removed.");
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

void MidiCapabilityInquirySessionTests::TestVirtualDeviceProfileChangeHandlerThatThrowsRefuses()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateManagedProfileRig(L"CI Profile Handler Throws Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    std::atomic<uint32_t> raised{ 0 };

    // Throws before it says anything, which mustn't count as approval.
    auto const token = responder.ProfileChangeRequested([&](auto&&, MidiProfileChangeRequestedEventArgs const&)
    {
        raised++;
        throw winrt::hresult_error(E_FAIL);
    });

    VERIFY_IS_TRUE(responder.AddProfile(ChannelAddress(0, 0), ProfileIdOf(DefaultCcFull), false, 1));
    VERIFY_ARE_EQUAL(WaitForReports(fake, 1), (size_t)1, L"the Added report");

    fake.Endpoint.SendRawSystemExclusive(SetProfileMessage(true, 0x00, rig->FakeMuid, rig->BlockMuid, DefaultCcFull, 1), 0);

    VERIFY_ARE_EQUAL(WaitForReports(fake, 2), (size_t)2);
    Sleep(300);

    auto const reports = ProfileReports(fake);

    VERIFY_ARE_EQUAL(reports.size(), (size_t)2);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)1);
    VERIFY_ARE_EQUAL((int)reports[1].Type, (int)MidiCapabilityInquiryMessageType::ProfileDisabledReport, L"a refusal reports the state that stayed");
    VERIFY_IS_TRUE(reports[1].Id == DefaultCcFull);

    for (auto const& state : responder.GetProfiles())
    {
        VERIFY_IS_FALSE(state.IsEnabled(), L"a handler that throws refuses");
    }

    responder.ProfileChangeRequested(token);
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

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetResponseMessageLimit()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Set Message Limit Device", 0x0123403);

    // A 512 byte message makes a header longer than the smallest receivable size, so the
    // initiator says it takes more.
    auto discovery = DiscoveryPayload(0x0123403);
    discovery[discovery.size() - 4] = 0x10;
    rig->Fake->Endpoint.SendRawSystemExclusive(discovery);
    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::DiscoveryReply).empty(); }, 3000));

    std::mutex lock{};
    std::vector<bool> returns{};
    std::wstring message{};

    auto const token = rig->Responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const& args)
    {
        std::lock_guard<std::mutex> guard(lock);
        returns.push_back(args.TrySetResponse(405, winrt::hstring{ message }, false));
    });

    // M2-103-UM Table 14: at most 512 bytes after escaping. Too long is refused, and the reply is 500.
    struct Case
    {
        std::wstring Message;
        bool Accepted;
    };

    Case const cases[]
    {
        { std::wstring(512, L'a'), true },
        { std::wstring(511, L'a') + L"\u00E9", false },
        { std::wstring(300, L'"'), false },
    };

    uint8_t requestId{ 1 };

    for (auto const& item : cases)
    {
        {
            std::lock_guard<std::mutex> guard(lock);
            message = item.Message;
            returns.clear();
        }

        VERIFY_ARE_EQUAL(SendSet(*rig, requestId, "{\"resource\":\"X-Patch\"}", "{\"volume\":20}"), item.Accepted ? 405 : 500);

        {
            std::lock_guard<std::mutex> guard(lock);
            VERIFY_IS_TRUE(returns == std::vector<bool>({ item.Accepted }));
        }

        requestId++;
    }

    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, requestId));

    rig->Responder.PropertySetRequested(token);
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

namespace
{
    constexpr uint32_t ReportFakeMuid{ 0x0123406 };

    constexpr uint8_t ReportNoData{ 0x00 };
    constexpr uint8_t ReportNonDefault{ 0x01 };
    constexpr uint8_t ReportFull{ 0x7F };

    constexpr uint8_t ReportCcAndProgram{ 0x12 };

    // Everything the virtual device sends, one packet per entry, in arrival order.
    struct WordCapture
    {
        std::mutex Lock{};
        std::vector<std::vector<uint32_t>> Packets{};

        std::vector<std::vector<uint32_t>> Snapshot()
        {
            std::lock_guard<std::mutex> guard(Lock);
            return Packets;
        }
    };

    // A virtual device with one block on group 1 that does MIDI-CI 1.2, a responder for it, an
    // initiator that sends raw inquiries, and a capture of the raw words that come back.
    struct ReportRig
    {
        std::unique_ptr<VirtualDeviceUnderTest> Device{};
        MidiCapabilityInquiryDeviceResponder Responder{ nullptr };
        uint32_t BlockMuid{ 0 };
        std::unique_ptr<FakeInitiator> Fake{};
        std::shared_ptr<WordCapture> Capture{ std::make_shared<WordCapture>() };
        winrt::event_token CaptureToken{};

        ~ReportRig()
        {
            if (Device != nullptr && Device->ClientConnection != nullptr)
            {
                Device->ClientConnection.MessageReceived(CaptureToken);
            }
        }
    };

    std::unique_ptr<ReportRig> CreateReportRig(std::wstring const& name)
    {
        auto rig = std::make_unique<ReportRig>();

        rig->Device = CreateVirtualDevice(name, { MakeBlock(0, 0, 1, 0x02) });
        rig->Responder = rig->Device->Device.CapabilityInquiry();
        rig->Responder.IsEnabled(true);
        rig->BlockMuid = rig->Responder.GetMuid(0).AsCombined28BitValue();
        rig->Fake = std::make_unique<FakeInitiator>(rig->Device->ClientConnection, ReportFakeMuid);

        auto const capture = rig->Capture;

        rig->CaptureToken = rig->Device->ClientConnection.MessageReceived([capture](auto&&, MidiMessageReceivedEventArgs const& args)
        {
            uint32_t word0{ 0 };
            uint32_t word1{ 0 };
            uint32_t word2{ 0 };
            uint32_t word3{ 0 };

            auto const count = args.FillWords(word0, word1, word2, word3);

            std::vector<uint32_t> words{ word0, word1, word2, word3 };
            words.resize(count);

            std::lock_guard<std::mutex> guard(capture->Lock);
            capture->Packets.push_back(words);
        });

        return rig;
    }

    std::vector<uint8_t> ReportInquiry(
        uint8_t const deviceId,
        uint8_t const dataControl,
        uint8_t const system,
        uint8_t const channelController,
        uint8_t const noteData,
        uint32_t const source,
        uint32_t const destination)
    {
        auto bytes = CiHeader(deviceId, 0x42, 0x02, source, destination);
        bytes.insert(bytes.end(), { dataControl, system, 0x00, channelController, noteData });
        return bytes;
    }

    // SysEx7 packets for a payload without F0 and F7, six bytes to a packet (M2-104-UM 7.7).
    std::vector<std::vector<uint32_t>> PackSystemExclusive7(std::vector<uint8_t> const& bytes, uint8_t const group)
    {
        std::vector<std::vector<uint32_t>> packets{};

        size_t offset{ 0 };
        bool first{ true };

        while (first || offset < bytes.size())
        {
            auto const count = (std::min)(static_cast<size_t>(6), bytes.size() - offset);
            bool const last = offset + count >= bytes.size();
            uint32_t const status = first && last ? 0 : first ? 1 : last ? 3 : 2;

            uint8_t chunk[6]{};
            std::copy(bytes.begin() + offset, bytes.begin() + offset + count, chunk);

            packets.push_back({
                0x30000000u | (static_cast<uint32_t>(group) << 24) | (status << 20) | (static_cast<uint32_t>(count) << 16) |
                    (static_cast<uint32_t>(chunk[0]) << 8) | chunk[1],
                (static_cast<uint32_t>(chunk[2]) << 24) | (static_cast<uint32_t>(chunk[3]) << 16) |
                    (static_cast<uint32_t>(chunk[4]) << 8) | chunk[5] });

            offset += count;
            first = false;
        }

        return packets;
    }

    // Begin, the state messages and End, as the responder must send them.
    std::vector<std::vector<uint32_t>> ExpectedReport(
        uint8_t const deviceId,
        uint32_t const responder,
        uint32_t const initiator,
        uint8_t const system,
        uint8_t const channelController,
        uint8_t const noteData,
        std::vector<std::vector<uint32_t>> const& state)
    {
        auto begin = CiHeader(deviceId, 0x43, 0x02, responder, initiator);
        begin.insert(begin.end(), { system, 0x00, channelController, noteData });

        auto const end = CiHeader(deviceId, 0x44, 0x02, responder, initiator);

        auto packets = PackSystemExclusive7(begin, 0);
        packets.insert(packets.end(), state.begin(), state.end());

        auto const endPackets = PackSystemExclusive7(end, 0);
        packets.insert(packets.end(), endPackets.begin(), endPackets.end());

        return packets;
    }

    bool ContainsInOrder(
        std::vector<std::vector<uint32_t>> const& received,
        std::vector<std::vector<uint32_t>> const& expected)
    {
        if (expected.empty() || received.size() < expected.size())
        {
            return false;
        }

        for (size_t start = 0; start + expected.size() <= received.size(); start++)
        {
            if (std::equal(expected.begin(), expected.end(), received.begin() + start))
            {
                return true;
            }
        }

        return false;
    }

    bool WaitForReport(ReportRig& rig, std::vector<std::vector<uint32_t>> const& expected, uint32_t const milliseconds = 4000)
    {
        return WaitFor([&]() { return ContainsInOrder(rig.Capture->Snapshot(), expected); }, milliseconds);
    }

    // The state in the proposal's example: volume, pan and program on channel 1 of group 1.
    std::vector<std::vector<uint32_t>> const ExampleState
    {
        { 0x40B00700, 0xFFFFFFFF },
        { 0x40B00A00, 0x80000000 },
        { 0x40C00000, 0x05000000 },
    };

    winrt::Windows::Foundation::Collections::IVector<IMidiUniversalPacket> PacketsOf(std::vector<std::vector<uint32_t>> const& state)
    {
        auto packets = winrt::single_threaded_vector<IMidiUniversalPacket>();

        for (auto const& words : state)
        {
            if (words.size() == 1)
            {
                packets.Append(MidiMessage32(0, words[0]));
            }
            else
            {
                packets.Append(MidiMessage64(0, words[0], words[1]));
            }
        }

        return packets;
    }

    bool RegisterExampleSupport(MidiCapabilityInquiryDeviceResponder const& responder)
    {
        return responder.SetMidiMessageReportSupport(
            0,
            MidiGroup((uint8_t)0),
            0x0001,
            MidiMessageReportSystemMessages::None,
            MidiMessageReportChannelControllerMessages::ControlChange | MidiMessageReportChannelControllerMessages::ProgramChange,
            MidiMessageReportNoteDataMessages::None);
    }

    std::vector<ReceivedOnGroup> ReportNaks(FakeInitiator const& fake)
    {
        return Received(fake, MidiCapabilityInquiryMessageType::Nak, ReportFakeMuid);
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportExampleWords()
{
    if (IsGapClosureDisabled()) return;

    // The words of the example in the proposal, with MUID 1 for the initiator and 2 for the
    // responder. The helpers have to produce exactly these, or the comparison below proves nothing.
    std::vector<std::vector<uint32_t>> const exampleInquiry{ { 0x30167E00, 0x0D420201 }, { 0x30260000, 0x00020000 }, { 0x3036007F, 0x00001200 } };
    std::vector<std::vector<uint32_t>> const exampleReport
    {
        { 0x30167E00, 0x0D430202 }, { 0x30260000, 0x00010000 }, { 0x30350000, 0x00120000 },
        { 0x40B00700, 0xFFFFFFFF }, { 0x40B00A00, 0x80000000 }, { 0x40C00000, 0x05000000 },
        { 0x30167E00, 0x0D440202 }, { 0x30260000, 0x00010000 }, { 0x30310000, 0x00000000 },
    };

    VERIFY_IS_TRUE(PackSystemExclusive7(ReportInquiry(0x00, ReportFull, 0, ReportCcAndProgram, 0, 1, 2), 0) == exampleInquiry);
    VERIFY_IS_TRUE(ExpectedReport(0x00, 2, 1, 0, ReportCcAndProgram, 0, ExampleState) == exampleReport);

    auto const rig = CreateReportRig(L"CI Report Example Device");
    auto& responder = rig->Responder;

    std::mutex lock{};
    std::vector<std::wstring> problems{};
    std::atomic<uint32_t> raised{ 0 };
    std::atomic<bool> submitted{ false };
    std::atomic<bool> emptyNext{ false };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const& args)
    {
        raised++;

        auto const note = [&](wchar_t const* problem)
        {
            std::lock_guard<std::mutex> guard(lock);
            problems.push_back(problem);
        };

        if (args.Request() == nullptr || args.Request().MessageType() != MidiCapabilityInquiryMessageType::MidiMessageReport) note(L"Request");
        if (args.InquiryGroup() == nullptr || args.InquiryGroup().Index() != 0) note(L"InquiryGroup");
        if (args.FunctionBlockNumber() != 0) note(L"FunctionBlockNumber");
        if (args.MaximumMessageCount() != 65536) note(L"MaximumMessageCount");

        auto const groups = args.ReportGroups();

        if (groups == nullptr || groups.Size() != 1)
        {
            note(L"ReportGroups");
        }
        else
        {
            auto const group = groups.GetAt(0);

            if (group.Group().Index() != 0) note(L"ReportGroups Group");
            if (group.ChannelMask() != 0x0001) note(L"ReportGroups ChannelMask");
            if ((uint32_t)group.ChannelControllerMessages() != ReportCcAndProgram) note(L"ReportGroups ChannelControllerMessages");
            if (group.SystemMessages() != MidiMessageReportSystemMessages::None) note(L"ReportGroups SystemMessages");
            if (group.NoteDataMessages() != MidiMessageReportNoteDataMessages::None) note(L"ReportGroups NoteDataMessages");
        }

        submitted = args.TrySetMessages(emptyNext ? PacketsOf({}) : PacketsOf(ExampleState));

        // One submission per request. A second one changes nothing.
        if (args.TrySetMessages(PacketsOf({}))) note(L"second TrySetMessages");
    });

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));

    rig->Fake->Endpoint.SendRawSystemExclusive(ReportInquiry(0x00, ReportFull, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0);

    VERIFY_IS_TRUE(WaitForReport(*rig, ExpectedReport(0x00, rig->BlockMuid, ReportFakeMuid, 0, ReportCcAndProgram, 0, ExampleState)), L"Begin, the three values and End, in that order");
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)1);
    VERIFY_IS_TRUE(submitted.load());

    {
        std::lock_guard<std::mutex> guard(lock);

        for (auto const& problem : problems)
        {
            LOG_OUTPUT(L"Wrong: %s", problem.c_str());
        }

        VERIFY_ARE_EQUAL(problems.size(), (size_t)0);
    }

    // Nothing differs from the defaults, so an empty list is the honest answer.
    emptyNext = true;
    rig->Fake->Endpoint.SendRawSystemExclusive(ReportInquiry(0x00, ReportNonDefault, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0);

    VERIFY_IS_TRUE(WaitForReport(*rig, ExpectedReport(0x00, rig->BlockMuid, ReportFakeMuid, 0, ReportCcAndProgram, 0, {})));
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)2);
    VERIFY_IS_TRUE(submitted.load());
    VERIFY_ARE_EQUAL(ReportNaks(*rig->Fake).size(), (size_t)0);

    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportProcessInquiryNeedsAProvider()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Provider Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    auto const supportsProcessInquiry = [&]()
    {
        return ((uint32_t)responder.SupportedCategories() & (uint32_t)MidiCapabilityInquiryCategories::ProcessInquiry) != 0;
    };

    auto const askCapabilities = [&]()
    {
        fake.Endpoint.SendRawSystemExclusive(CiHeader(0x7F, 0x40, 0x02, ReportFakeMuid, rig->BlockMuid), 0);
    };

    // Nobody to supply the values, so there's nothing to promise.
    VERIFY_IS_FALSE(RegisterExampleSupport(responder));
    VERIFY_IS_FALSE(supportsProcessInquiry());

    auto token = responder.MidiMessageReportRequested([](auto&&, MidiMessageReportRequestedEventArgs const&) {});

    auto const cc = MidiMessageReportChannelControllerMessages::ControlChange;
    auto const noSystem = MidiMessageReportSystemMessages::None;
    auto const noNotes = MidiMessageReportNoteDataMessages::None;

    VERIFY_IS_FALSE(responder.SetMidiMessageReportSupport(0, MidiGroup((uint8_t)0), 0, noSystem, cc, noNotes), L"channel families need channels");
    VERIFY_IS_FALSE(responder.SetMidiMessageReportSupport(0, MidiGroup((uint8_t)0), 1, noSystem, (MidiMessageReportChannelControllerMessages)0x40, noNotes), L"reserved bits");
    VERIFY_IS_FALSE(responder.SetMidiMessageReportSupport(0, MidiGroup((uint8_t)0), 1, (MidiMessageReportSystemMessages)0x08, cc, noNotes), L"reserved system bits");
    VERIFY_IS_FALSE(responder.SetMidiMessageReportSupport(1, MidiGroup((uint8_t)0), 1, noSystem, cc, noNotes), L"no block 1");
    VERIFY_IS_FALSE(responder.SetMidiMessageReportSupport(0, MidiGroup((uint8_t)3), 1, noSystem, cc, noNotes), L"group 4 isn't in the block");
    VERIFY_IS_FALSE(supportsProcessInquiry());

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));
    VERIFY_IS_TRUE(supportsProcessInquiry());

    askCapabilities();

    auto replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProcessInquiryCapabilitiesReply, ReportFakeMuid, 1);

    VERIFY_ARE_EQUAL(replies.size(), (size_t)1);
    VERIFY_IS_TRUE(replies[0].Message.HasProcessInquiryFeatures());
    VERIFY_ARE_EQUAL(replies[0].Message.ProcessInquiryFeatures(), (uint8_t)0x01, L"MIDI Message Report");
    VERIFY_ARE_EQUAL(replies[0].Message.SourceMuid().AsCombined28BitValue(), rig->BlockMuid);
    VERIFY_ARE_EQUAL(replies[0].Group, (uint8_t)0);

    // The provider leaves. The registration stays, but nothing is promised.
    responder.MidiMessageReportRequested(token);
    VERIFY_IS_FALSE(supportsProcessInquiry());

    askCapabilities();

    replies = WaitForMessages(fake, MidiCapabilityInquiryMessageType::ProcessInquiryCapabilitiesReply, ReportFakeMuid, 2);

    VERIFY_ARE_EQUAL(replies.size(), (size_t)2);
    VERIFY_ARE_EQUAL(replies[1].Message.ProcessInquiryFeatures(), (uint8_t)0x00);

    // A request for data now has nobody to answer it.
    fake.Endpoint.SendRawSystemExclusive(ReportInquiry(0x00, ReportFull, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0);

    VERIFY_IS_TRUE(WaitFor([&]() { return ReportNaks(fake).size() == 1; }, 3000));
    VERIFY_ARE_EQUAL(ReportNaks(fake)[0].Message.StatusCode(), (uint8_t)0x40);

    // Removing the registration needs no provider. Afterward this block doesn't do process inquiry.
    VERIFY_IS_TRUE(responder.SetMidiMessageReportSupport(0, MidiGroup((uint8_t)0), 0, noSystem, MidiMessageReportChannelControllerMessages::None, noNotes));

    askCapabilities();
    Sleep(500);

    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::ProcessInquiryCapabilitiesReply, ReportFakeMuid).size(), (size_t)2);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportWithoutCallingTheApplication()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report No Data Device");
    auto& responder = rig->Responder;

    std::atomic<uint32_t> raised{ 0 };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const&) { raised++; });

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));

    // No Data: Begin carries what would have been reported, and there's no state.
    rig->Fake->Endpoint.SendRawSystemExclusive(ReportInquiry(0x00, ReportNoData, 0, 0x3F, 0, ReportFakeMuid, rig->BlockMuid), 0);
    VERIFY_IS_TRUE(WaitForReport(*rig, ExpectedReport(0x00, rig->BlockMuid, ReportFakeMuid, 0, ReportCcAndProgram, 0, {})));

    // Nothing that was asked for is supported, so Begin and End carry nothing.
    rig->Fake->Endpoint.SendRawSystemExclusive(ReportInquiry(0x7E, ReportFull, 0, 0x01, 0x01, ReportFakeMuid, rig->BlockMuid), 0);
    VERIFY_IS_TRUE(WaitForReport(*rig, ExpectedReport(0x7E, rig->BlockMuid, ReportFakeMuid, 0, 0, 0, {})));

    Sleep(300);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)0);
    VERIFY_ARE_EQUAL(ReportNaks(*rig->Fake).size(), (size_t)0);

    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportRefusesBadRequests()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Bad Request Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    std::atomic<uint32_t> raised{ 0 };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const&) { raised++; });

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));

    struct BadRequest
    {
        std::vector<uint8_t> Bytes;
        uint8_t Status;
        wchar_t const* Name;
    };

    std::vector<BadRequest> const requests
    {
        { ReportInquiry(0x05, ReportNoData, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0x03, L"an unused channel, even for No Data" },
        { ReportInquiry(0x05, ReportFull, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0x03, L"an unused channel" },
        { ReportInquiry(0x00, 0x05, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0x41, L"a reserved data control" },
        { ReportInquiry(0x7E, ReportFull, 0x01, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0x41, L"System without 7F" },
        { ReportInquiry(0x00, ReportFull, 0, 0x40, 0, ReportFakeMuid, rig->BlockMuid), 0x41, L"a reserved bit" },
        { ReportInquiry(0x20, ReportFull, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0x41, L"a reserved Device ID" },
    };

    for (size_t i = 0; i < requests.size(); i++)
    {
        LOG_OUTPUT(L"%s", requests[i].Name);

        fake.Endpoint.SendRawSystemExclusive(requests[i].Bytes, 0);

        VERIFY_IS_TRUE(WaitFor([&]() { return ReportNaks(fake).size() == i + 1; }, 3000));

        auto const nak = ReportNaks(fake)[i].Message;

        VERIFY_ARE_EQUAL(nak.StatusCode(), requests[i].Status);
        VERIFY_ARE_EQUAL((int)nak.OriginalMessageType(), (int)MidiCapabilityInquiryMessageType::MidiMessageReport);
        VERIFY_ARE_EQUAL(nak.SourceMuid().AsCombined28BitValue(), rig->BlockMuid);
    }

    Sleep(300);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)0);
    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::MidiMessageReportReply, ReportFakeMuid).size(), (size_t)0);

    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportProviderFailures()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Provider Failure Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    enum class Mode { SubmitThenAbort, Throw, Clock, WrongChannel, EmptyFull, Nothing, UnreleasedNote };

    std::atomic<Mode> mode{ Mode::SubmitThenAbort };
    std::atomic<bool> lastResult{ false };
    std::atomic<bool> abortResult{ false };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const& args)
    {
        switch (mode.load())
        {
        case Mode::SubmitThenAbort:
            lastResult = args.TrySetMessages(PacketsOf(ExampleState));
            abortResult = args.Abort();
            break;
        case Mode::Throw:
            throw winrt::hresult_error(E_FAIL);
        case Mode::Clock:
            lastResult = args.TrySetMessages(PacketsOf({ { 0x10F80000 } }));
            break;
        case Mode::WrongChannel:
            lastResult = args.TrySetMessages(PacketsOf({ { 0x40B10700, 0xFFFFFFFF } }));
            break;
        case Mode::EmptyFull:
            lastResult = args.TrySetMessages(PacketsOf({}));
            break;
        case Mode::Nothing:
            break;
        case Mode::UnreleasedNote:
            lastResult = args.TrySetMessages(PacketsOf({ { 0x40903C00, 0x80000000 } }));
            break;
        }
    });

    VERIFY_IS_TRUE(responder.SetMidiMessageReportSupport(
        0, MidiGroup((uint8_t)0), 0x0001,
        MidiMessageReportSystemMessages::None,
        MidiMessageReportChannelControllerMessages::ControlChange | MidiMessageReportChannelControllerMessages::ProgramChange,
        MidiMessageReportNoteDataMessages::Notes));

    struct Case
    {
        Mode Which;
        uint8_t Status;
        bool TrySetResult;
        wchar_t const* Name;
    };

    std::vector<Case> const cases
    {
        { Mode::SubmitThenAbort, 0x20, true, L"Abort after a submission wins" },
        { Mode::Throw, 0x40, false, L"a handler that throws" },
        { Mode::Clock, 0x40, false, L"a clock isn't state" },
        { Mode::WrongChannel, 0x40, false, L"a channel that wasn't asked for" },
        { Mode::EmptyFull, 0x40, false, L"an empty Full report" },
        { Mode::Nothing, 0x40, false, L"no submission isn't an empty one" },
        { Mode::UnreleasedNote, 0x40, false, L"a Note On needs its Note Off" },
    };

    for (size_t i = 0; i < cases.size(); i++)
    {
        LOG_OUTPUT(L"%s", cases[i].Name);

        mode = cases[i].Which;
        lastResult = !cases[i].TrySetResult;

        fake.Endpoint.SendRawSystemExclusive(ReportInquiry(0x00, ReportFull, 0, ReportCcAndProgram, 0x01, ReportFakeMuid, rig->BlockMuid), 0);

        VERIFY_IS_TRUE(WaitFor([&]() { return ReportNaks(fake).size() == i + 1; }, 4000));

        auto const nak = ReportNaks(fake)[i].Message;

        VERIFY_ARE_EQUAL(nak.StatusCode(), cases[i].Status);
        VERIFY_ARE_EQUAL((int)nak.OriginalMessageType(), (int)MidiCapabilityInquiryMessageType::MidiMessageReport);

        if (cases[i].Which != Mode::Throw && cases[i].Which != Mode::Nothing)
        {
            VERIFY_ARE_EQUAL(lastResult.load(), cases[i].TrySetResult);
        }

        if (cases[i].Which == Mode::SubmitThenAbort)
        {
            VERIFY_IS_TRUE(abortResult.load());
        }
    }

    Sleep(300);
    VERIFY_ARE_EQUAL(ReportNaks(fake).size(), cases.size());
    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::MidiMessageReportReply, ReportFakeMuid).size(), (size_t)0, L"a failure opens no report");
    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::MidiMessageReportEnd, ReportFakeMuid).size(), (size_t)0);

    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportDecisionTime()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Decision Time Device");
    auto& responder = rig->Responder;
    auto& fake = *rig->Fake;

    std::mutex lock{};
    MidiMessageReportRequestedEventArgs held{ nullptr };
    winrt::Windows::Foundation::Deferral deferral{ nullptr };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const& args)
    {
        std::lock_guard<std::mutex> guard(lock);
        held = args;
        deferral = args.GetDeferral();
    });

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));

    auto const started = std::chrono::steady_clock::now();

    fake.Endpoint.SendRawSystemExclusive(ReportInquiry(0x00, ReportFull, 0, ReportCcAndProgram, 0, ReportFakeMuid, rig->BlockMuid), 0);

    VERIFY_IS_TRUE(WaitFor([&]() { return ReportNaks(fake).size() == 1; }, 5000));

    auto const elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();

    LOG_OUTPUT(L"NAK after %lld ms", static_cast<long long>(elapsed));

    VERIFY_IS_TRUE(elapsed >= 1500 && elapsed <= 4000, L"two seconds to decide");
    VERIFY_ARE_EQUAL(ReportNaks(fake)[0].Message.StatusCode(), (uint8_t)0x40);

    {
        std::lock_guard<std::mutex> guard(lock);

        VERIFY_IS_NOT_NULL(held);
        VERIFY_IS_NOT_NULL(deferral);
        VERIFY_IS_FALSE(held.TrySetMessages(PacketsOf(ExampleState)), L"too late");
        VERIFY_IS_FALSE(held.Abort(), L"too late");

        deferral.Complete();
    }

    Sleep(300);
    VERIFY_ARE_EQUAL(Received(fake, MidiCapabilityInquiryMessageType::MidiMessageReportReply, ReportFakeMuid).size(), (size_t)0);

    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReportLargerThanOneSend()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Large Device");
    auto& responder = rig->Responder;

    std::atomic<size_t> count{ 0 };

    // Control changes on every channel, sixteen to an index.
    auto const makeState = [](size_t const total)
    {
        std::vector<std::vector<uint32_t>> state{};

        for (size_t i = 0; i < total; i++)
        {
            auto const channel = static_cast<uint32_t>(i % 16);
            auto const index = static_cast<uint32_t>(i / 16);

            state.push_back({ 0x40B00000u | (channel << 16) | (index << 8), static_cast<uint32_t>(i) * 0x10000u });
        }

        return state;
    };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const& args)
    {
        args.TrySetMessages(PacketsOf(makeState(count.load())));
    });

    VERIFY_IS_TRUE(responder.SetMidiMessageReportSupport(
        0, MidiGroup((uint8_t)0), 0xFFFF,
        MidiMessageReportSystemMessages::None,
        MidiMessageReportChannelControllerMessages::ControlChange,
        MidiMessageReportNoteDataMessages::None));

    // 336 two-word messages and the framing fill 684 words exactly, 337 don't, and 2048 take seven
    // calls at that limit. The receiver can't see the calls, but it has to see one whole report.
    for (size_t const total : { (size_t)336, (size_t)337, (size_t)2048 })
    {
        LOG_OUTPUT(L"%zu messages", total);

        count = total;

        rig->Fake->Endpoint.SendRawSystemExclusive(ReportInquiry(0x7E, ReportFull, 0, 0x02, 0, ReportFakeMuid, rig->BlockMuid), 0);

        VERIFY_IS_TRUE(WaitForReport(*rig, ExpectedReport(0x7E, rig->BlockMuid, ReportFakeMuid, 0, 0x02, 0, makeState(total)), 8000));
    }

    VERIFY_ARE_EQUAL(ReportNaks(*rig->Fake).size(), (size_t)0);

    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestSessionGetsMidiMessageReport()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Session Device");
    auto& responder = rig->Responder;

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const& args)
    {
        args.TrySetMessages(PacketsOf(ExampleState));
    });

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));

    auto session = MidiCapabilityInquirySession::Create(rig->Device->ClientConnection);
    session.ResponseTimeoutMilliseconds(2000);

    auto const found = session.DiscoverAsync().get();

    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);
    VERIFY_IS_TRUE(found.GetAt(0).SupportsProcessInquiry());

    auto const muid = found.GetAt(0).Muid();

    auto const capabilities = session.GetProcessInquiryCapabilitiesAsync(muid).get();

    VERIFY_IS_NOT_NULL(capabilities);
    VERIFY_ARE_EQUAL((int)capabilities.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_TRUE(capabilities.SupportsMidiMessageReport());
    VERIFY_ARE_EQUAL(capabilities.ResponderMuid().AsCombined28BitValue(), rig->BlockMuid);

    auto const ccAndProgram = MidiMessageReportChannelControllerMessages::ControlChange | MidiMessageReportChannelControllerMessages::ProgramChange;

    auto const report = session.GetMidiMessageReportAsync(
        muid, 0x00, MidiMessageReportDataControl::Full,
        MidiMessageReportSystemMessages::None, ccAndProgram | MidiMessageReportChannelControllerMessages::PitchBend,
        MidiMessageReportNoteDataMessages::None).get();

    VERIFY_IS_NOT_NULL(report);
    VERIFY_ARE_EQUAL((int)report.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(report.ResponderMuid().AsCombined28BitValue(), rig->BlockMuid);
    VERIFY_IS_NULL(report.Nak());
    VERIFY_ARE_EQUAL(report.Group().Index(), (uint8_t)0);
    VERIFY_ARE_EQUAL(report.DeviceId(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL((uint32_t)report.ChannelControllerMessages(), (uint32_t)ccAndProgram, L"what Begin said, not what was asked");
    VERIFY_IS_FALSE(report.WasLimitExceeded());
    VERIFY_ARE_EQUAL(report.Messages().Size(), (uint32_t)3);

    for (uint32_t i = 0; i < 3; i++)
    {
        auto const words = report.Messages().GetAt(i).GetAllWords();

        VERIFY_ARE_EQUAL(words.Size(), (uint32_t)2);
        VERIFY_ARE_EQUAL(words.GetAt(0), ExampleState[i][0]);
        VERIFY_ARE_EQUAL(words.GetAt(1), ExampleState[i][1]);
    }

    // No Data collects nothing.
    auto const noData = session.GetMidiMessageReportAsync(
        muid, 0x00, MidiMessageReportDataControl::NoData,
        MidiMessageReportSystemMessages::None, ccAndProgram, MidiMessageReportNoteDataMessages::None).get();

    VERIFY_ARE_EQUAL((int)noData.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL((uint32_t)noData.ChannelControllerMessages(), (uint32_t)ccAndProgram);
    VERIFY_ARE_EQUAL(noData.Messages().Size(), (uint32_t)0);

    auto const unused = session.GetMidiMessageReportAsync(
        muid, 0x05, MidiMessageReportDataControl::Full,
        MidiMessageReportSystemMessages::None, ccAndProgram, MidiMessageReportNoteDataMessages::None).get();

    VERIFY_ARE_EQUAL((int)unused.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_IS_NOT_NULL(unused.Nak());
    VERIFY_ARE_EQUAL(unused.Nak().StatusCode(), (uint8_t)0x03);
    VERIFY_ARE_EQUAL(unused.Messages().Size(), (uint32_t)0);

    session.Close();
    responder.MidiMessageReportRequested(token);
}

void MidiCapabilityInquirySessionTests::TestSessionMidiMessageReportOutcomes()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateReportRig(L"CI Report Outcome Device");
    auto& responder = rig->Responder;

    std::atomic<bool> abort{ true };

    auto const token = responder.MidiMessageReportRequested([&](auto&&, MidiMessageReportRequestedEventArgs const& args)
    {
        if (abort)
        {
            args.Abort();
            return;
        }

        // Answer late, so a second request arrives while this one is open.
        auto deferral = args.GetDeferral();

        std::thread([args, deferral]()
        {
            Sleep(800);
            args.TrySetMessages(PacketsOf(ExampleState));
            deferral.Complete();
        }).detach();
    });

    VERIFY_IS_TRUE(RegisterExampleSupport(responder));

    auto session = MidiCapabilityInquirySession::Create(rig->Device->ClientConnection);
    session.ResponseTimeoutMilliseconds(2000);

    VERIFY_ARE_EQUAL(session.DiscoverAsync().get().Size(), (uint32_t)1);

    auto const muid = responder.GetMuid(0);
    auto const ccAndProgram = MidiMessageReportChannelControllerMessages::ControlChange | MidiMessageReportChannelControllerMessages::ProgramChange;

    auto const request = [&](MidiCapabilityInquirySession const& from)
    {
        return from.GetMidiMessageReportAsync(
            muid, 0x00, MidiMessageReportDataControl::Full,
            MidiMessageReportSystemMessages::None, ccAndProgram, MidiMessageReportNoteDataMessages::None);
    };

    auto const aborted = request(session).get();

    VERIFY_ARE_EQUAL((int)aborted.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(aborted.Nak().StatusCode(), (uint8_t)0x20);
    VERIFY_ARE_EQUAL(aborted.Messages().Size(), (uint32_t)0);

    // One collection at a time on a connection, even from another session.
    abort = false;

    auto other = MidiCapabilityInquirySession::Create(rig->Device->ClientConnection);
    other.ResponseTimeoutMilliseconds(2000);

    auto const first = request(session);
    Sleep(200);
    auto const busy = request(other).get();

    VERIFY_ARE_EQUAL((int)busy.Status(), (int)MidiCapabilityInquiryStatus::Failed);

    auto const answered = first.get();

    VERIFY_ARE_EQUAL((int)answered.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(answered.Messages().Size(), (uint32_t)3);

    // The device stops answering.
    responder.IsEnabled(false);
    session.ResponseTimeoutMilliseconds(500);

    auto const silent = request(session).get();

    VERIFY_ARE_EQUAL((int)silent.Status(), (int)MidiCapabilityInquiryStatus::NoResponse);
    VERIFY_ARE_EQUAL(silent.Messages().Size(), (uint32_t)0);

    other.Close();
    session.Close();
    responder.MidiMessageReportRequested(token);
}

// A device that frames its report wrongly, played by a test responder on the device's side.
void MidiCapabilityInquirySessionTests::TestSessionMidiMessageReportFraming()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Report Framing Device", { MakeBlock(0, 0, 1, 0x02) });

    enum class Script { Clean, NakAfterBegin, NoEnd, BeginTooWide, EndWithoutBegin, OverLimit };

    std::atomic<Script> script{ Script::Clean };

    MidiCapabilityInquiryTestResponder deviceSide{};
    deviceSide.AnswerDiscovery(false);

    auto const connection = device->DeviceConnection;
    auto const group = MidiGroup((uint8_t)0);

    auto const sendWords = [connection](std::vector<uint32_t> const& words)
    {
        for (uint32_t attempt = 0; attempt < 1000; attempt++)
        {
            if (MidiEndpointConnection::SendMessageSucceeded(
                connection.SendMultipleMessagesWordArray(0, 0, static_cast<uint32_t>(words.size()), words)))
            {
                return true;
            }

            Sleep(1);
        }

        return false;
    };

    deviceSide.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::MidiMessageReport)
        {
            return true;
        }

        auto const initiator = message.SourceMuid();
        auto const current = script.load();

        deviceSide.Defer(0, [&, initiator, current]()
        {
            auto const begin = [&](MidiMessageReportChannelControllerMessages const masks)
            {
                deviceSide.Send(MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportReply(
                    0, group, 0x00, deviceSide.Muid(), initiator,
                    MidiMessageReportSystemMessages::None, masks, MidiMessageReportNoteDataMessages::None));
            };

            auto const end = [&]()
            {
                deviceSide.Send(MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportEnd(
                    0, group, 0x00, deviceSide.Muid(), initiator));
            };

            auto const controlChange = MidiMessageReportChannelControllerMessages::ControlChange;

            switch (current)
            {
            case Script::Clean:
                begin(controlChange);
                // Another channel, a program change Begin didn't include, then the value.
                sendWords({ 0x40B10700, 0x11111111, 0x40C00000, 0x05000000, 0x40B00700, 0xFFFFFFFF });
                end();
                break;

            case Script::NakAfterBegin:
                begin(controlChange);
                sendWords({ 0x40B00700, 0xFFFFFFFF });
                deviceSide.SendAcknowledgment(true, initiator, MidiCapabilityInquiryMessageType::MidiMessageReport, 0x20, 0, { 0, 0, 0, 0, 0 });
                break;

            case Script::NoEnd:
                begin(controlChange);
                sendWords({ 0x40B00700, 0xFFFFFFFF });
                break;

            case Script::BeginTooWide:
                begin(controlChange | MidiMessageReportChannelControllerMessages::PitchBend);
                end();
                break;

            case Script::EndWithoutBegin:
                end();
                break;

            case Script::OverLimit:
            {
                begin(controlChange);

                std::vector<uint32_t> batch{};

                for (uint32_t i = 0; i < 64; i++)
                {
                    batch.push_back(0x40B00700);
                    batch.push_back(i);
                }

                // 65,536 is the most a report may hold. Send a few batches past it.
                for (uint32_t sent = 0; sent < 65536 + 128; sent += 64)
                {
                    if (!sendWords(batch))
                    {
                        break;
                    }
                }

                end();
                break;
            }
            }
        });

        return true;
    });

    deviceSide.Start(connection, 0x0246802);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(2000);

    auto const request = [&]()
    {
        return session.GetMidiMessageReportAsync(
            deviceSide.Muid(), 0x00, MidiMessageReportDataControl::Full,
            MidiMessageReportSystemMessages::None,
            MidiMessageReportChannelControllerMessages::ControlChange | MidiMessageReportChannelControllerMessages::ProgramChange,
            MidiMessageReportNoteDataMessages::None).get();
    };

    auto const clean = request();

    VERIFY_ARE_EQUAL((int)clean.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(clean.Messages().Size(), (uint32_t)1, L"only the selected channel, and only what Begin allows");
    VERIFY_ARE_EQUAL(clean.Messages().GetAt(0).GetAllWords().GetAt(1), (uint32_t)0xFFFFFFFF);

    script = Script::NakAfterBegin;
    auto const nak = request();

    VERIFY_ARE_EQUAL((int)nak.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_IS_NOT_NULL(nak.Nak());
    VERIFY_ARE_EQUAL(nak.Nak().StatusCode(), (uint8_t)0x20);
    VERIFY_ARE_EQUAL(nak.Messages().Size(), (uint32_t)0);

    script = Script::NoEnd;
    session.ResponseTimeoutMilliseconds(500);
    auto const noEnd = request();

    VERIFY_ARE_EQUAL((int)noEnd.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);
    VERIFY_ARE_EQUAL(noEnd.Messages().Size(), (uint32_t)0);

    script = Script::BeginTooWide;
    auto const tooWide = request();

    VERIFY_ARE_EQUAL((int)tooWide.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);

    script = Script::EndWithoutBegin;
    auto const endFirst = request();

    VERIFY_ARE_EQUAL((int)endFirst.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);

    script = Script::OverLimit;
    session.ResponseTimeoutMilliseconds(4000);
    auto const overLimit = request();

    VERIFY_ARE_EQUAL((int)overLimit.Status(), (int)MidiCapabilityInquiryStatus::Failed);
    VERIFY_IS_TRUE(overLimit.WasLimitExceeded());
    VERIFY_ARE_EQUAL(overLimit.Messages().Size(), (uint32_t)0);

    session.Close();
    deviceSide.Stop();
}

// ---------------------------------------------------------------- property exchange gap closure

namespace
{
    std::vector<MidiCapabilityInquiryMessage> GetRepliesTo(FakeInitiator const& fake, uint8_t const requestId)
    {
        std::vector<MidiCapabilityInquiryMessage> chunks{};

        for (auto const& message : MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply))
        {
            if (message.RequestId() == requestId)
            {
                chunks.push_back(message);
            }
        }

        return chunks;
    }

    MidiCapabilityInquiryMessage WaitForGetReply(FakeInitiator const& fake, uint8_t const requestId)
    {
        MidiCapabilityInquiryMessage found{ nullptr };

        WaitFor([&]()
        {
            auto const chunks = GetRepliesTo(fake, requestId);

            if (chunks.empty())
            {
                return false;
            }

            found = chunks.front();
            return true;
        }, 3000);

        return found;
    }

    int32_t StatusOf(MidiCapabilityInquiryMessage const& message)
    {
        if (message == nullptr || message.Header() == nullptr)
        {
            return 0;
        }

        return static_cast<int32_t>(message.Header().GetNamedNumber(L"status", 0));
    }

    std::string TextOf(winrt::Windows::Foundation::Collections::IVector<uint8_t> const& bytes)
    {
        std::string text{};

        if (bytes != nullptr)
        {
            for (auto const value : bytes)
            {
                text.push_back(static_cast<char>(value));
            }
        }

        return text;
    }

    // Chunks 1 to N, once each and in order.
    bool IsWhole(std::vector<MidiCapabilityInquiryMessage> const& chunks)
    {
        if (chunks.empty())
        {
            return false;
        }

        auto const count = chunks.front().ChunkCount();

        if (count == 0 || chunks.size() != count)
        {
            return false;
        }

        for (size_t i = 0; i < chunks.size(); i++)
        {
            if (chunks[i].ChunkNumber() != i + 1 || chunks[i].ChunkCount() != count)
            {
                return false;
            }
        }

        return true;
    }

    std::string BodyOf(std::vector<MidiCapabilityInquiryMessage> const& chunks)
    {
        std::string text{};

        for (auto const& chunk : chunks)
        {
            text += TextOf(chunk.Body());
        }

        return text;
    }

    // Waits until a count stops changing, and returns it.
    size_t WaitUntilQuiet(std::function<size_t()> const& count)
    {
        auto last = count();

        for (int i = 0; i < 20; i++)
        {
            Sleep(500);

            auto const now = count();

            if (now == last)
            {
                break;
            }

            last = now;
        }

        return last;
    }

    void AppendPackets(
        std::vector<MidiMessage64>& packets,
        winrt::Windows::Foundation::Collections::IVector<MidiMessage64> const& more)
    {
        VERIFY_IS_NOT_NULL(more);

        for (auto const& packet : more)
        {
            packets.push_back(packet);
        }
    }

    void AppendPackets(std::vector<MidiMessage64>& packets, std::vector<MidiMessage64> const& more)
    {
        packets.insert(packets.end(), more.begin(), more.end());
    }

    std::wstring LargeText(size_t const length)
    {
        std::wstring text{ L"{\"text\":\"" };
        text.append(length, L'a');
        text.append(L"\"}");

        return text;
    }

    // The value of "text" in a JSON reply body, or empty when it isn't there.
    std::wstring TextFieldOf(std::string const& body)
    {
        json::JsonObject value{ nullptr };

        if (!json::JsonObject::TryParse(winrt::to_hstring(body), value))
        {
            return {};
        }

        return std::wstring{ value.GetNamedString(L"text", L"") };
    }

    // A device with one large stored resource, and an initiator that answers nothing.
    struct LargeReplyRig
    {
        std::unique_ptr<VirtualDeviceUnderTest> Device{};
        MidiCapabilityInquiryDeviceResponder Responder{ nullptr };
        MidiUniqueId DeviceMuid{ nullptr };
        std::unique_ptr<FakeInitiator> Fake{};
    };

    constexpr size_t LargeTextLength{ 20000 };

    std::unique_ptr<LargeReplyRig> CreateLargeReplyRig(std::wstring const& name, uint32_t const fakeMuid)
    {
        auto rig = std::make_unique<LargeReplyRig>();

        rig->Device = CreateVirtualDevice(name);
        rig->Responder = rig->Device->Device.CapabilityInquiry();
        rig->Responder.SetResource(L"X-Big", L"", winrt::hstring{ LargeText(LargeTextLength) });
        rig->Responder.IsEnabled(true);

        rig->DeviceMuid = rig->Responder.GetMuid(0);
        rig->Fake = std::make_unique<FakeInitiator>(rig->Device->ClientConnection, fakeMuid);

        return rig;
    }

    std::vector<MidiMessage64> BigGetPackets(LargeReplyRig& rig, uint8_t const requestId)
    {
        return MidiCapabilityInquiryTestResponder::PackSystemExclusive(
            rig.Fake->Endpoint.PropertyChunkPayload(0x34, rig.DeviceMuid, requestId, "{\"resource\":\"X-Big\"}", 1, 1, ""));
    }

    winrt::Windows::Foundation::Collections::IVector<MidiMessage64> NakPackets(
        LargeReplyRig& rig,
        MidiCapabilityInquiryMessageType const originalType,
        uint8_t const requestId)
    {
        return MidiCapabilityInquiryMessageBuilder::BuildNak(
            0, MidiGroup((uint8_t)0), 0x7F, rig.Fake->Endpoint.Muid(), rig.DeviceMuid, originalType,
            0x20, 0, winrt::single_threaded_vector<uint8_t>({ requestId, 0, 0, 0, 0 }), L"");
    }

    std::vector<MidiMessage64> NotifyPackets(LargeReplyRig& rig, uint8_t const requestId, int32_t const status)
    {
        return MidiCapabilityInquiryTestResponder::PackSystemExclusive(
            rig.Fake->Endpoint.PropertyChunkPayload(
                0x3F, rig.DeviceMuid, requestId, "{\"status\":" + std::to_string(status) + "}", 1, 1, ""));
    }

    // Sends a Get for the large resource with something after it in the same batch, and returns
    // how many chunks of the reply arrived and how many a whole reply takes. The reply can stop
    // before its first chunk goes out.
    std::pair<size_t, uint16_t> ChunksAfter(LargeReplyRig& rig, uint8_t const requestId, std::vector<MidiMessage64> const& after)
    {
        json::JsonObject header{};
        header.SetNamedValue(L"status", json::JsonValue::CreateNumberValue(200));

        // The initiator never sent Discovery, so the device sends it 512 byte messages.
        auto const whole = MidiCapabilityInquiryMessageBuilder::GetPropertyChunkCount(
            header, static_cast<uint32_t>(LargeText(LargeTextLength).size()), 512);
        VERIFY_IS_TRUE(whole > 4);

        std::vector<MidiMessage64> packets{};

        AppendPackets(packets, BigGetPackets(rig, requestId));
        AppendPackets(packets, after);

        rig.Fake->Endpoint.SendPackets(packets);

        WaitFor([&]() { return !GetRepliesTo(*rig.Fake, requestId).empty(); }, 1000);

        auto const arrived = WaitUntilQuiet([&]() { return GetRepliesTo(*rig.Fake, requestId).size(); });

        LOG_OUTPUT(L"Request %u: %zu of %u chunks", requestId, arrived, whole);

        for (auto const& chunk : GetRepliesTo(*rig.Fake, requestId))
        {
            VERIFY_ARE_EQUAL(chunk.ChunkCount(), whole);

            if (chunk.ChunkNumber() == 1)
            {
                VERIFY_ARE_EQUAL(StatusOf(chunk), 200);
            }
        }

        return { arrived, whole };
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceEndSaysTheResponderEndedIt()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateSubscribableDevice(L"CI Ended By Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator fake(device->ClientConnection, 0x0234571);

    auto const subscribeId = StartSubscription(fake, deviceMuid, 1, "X-Patch");
    VERIFY_IS_FALSE(subscribeId.empty());

    VERIFY_IS_TRUE(responder.RemoveResource(L"X-Patch", L""));

    MidiCapabilityInquiryMessage end{ nullptr };

    VERIFY_IS_TRUE(WaitFor([&]()
    {
        for (auto const& message : MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry))
        {
            if (message.Header() != nullptr && message.Header().GetNamedString(L"command", L"") == L"end")
            {
                end = message;
                return true;
            }
        }

        return false;
    }, 3000), L"the device ends the subscription");

    // M2-103-UM Table 38: an end from the responder says so.
    VERIFY_ARE_EQUAL(end.Header().GetNamedString(L"subscribeId", L""), subscribeId);
    VERIFY_ARE_EQUAL(end.Header().GetNamedString(L"endedBy", L""), winrt::hstring{ L"responder" });
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceEchoesOnlyAsciiEncoding()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Encoding Echo Device");
    auto responder = device->Device.CapabilityInquiry();

    responder.SetResource(L"X-Patch", L"", L"{\"a\":1}");
    responder.IsEnabled(true);

    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator fake(device->ClientConnection, 0x0234572);

    auto const get = [&](uint8_t const requestId, std::string const& header)
    {
        fake.Endpoint.SendPropertyChunk(0x34, deviceMuid, requestId, header, 1, 1, "");

        auto const reply = WaitForGetReply(fake, requestId);
        VERIFY_IS_NOT_NULL(reply);
        VERIFY_IS_NOT_NULL(reply.Header());

        return reply;
    };

    auto const ascii = get(1, "{\"resource\":\"X-Patch\",\"mutualEncoding\":\"ASCII\"}");
    VERIFY_ARE_EQUAL(StatusOf(ascii), 200);
    VERIFY_ARE_EQUAL(ascii.Header().GetNamedString(L"mutualEncoding", L""), winrt::hstring{ L"ASCII" });

    auto const unnamed = get(2, "{\"resource\":\"X-Patch\"}");
    VERIFY_ARE_EQUAL(StatusOf(unnamed), 200);
    VERIFY_IS_FALSE(unnamed.Header().HasKey(L"mutualEncoding"));

    auto const missing = get(3, "{\"resource\":\"X-None\",\"mutualEncoding\":\"ASCII\"}");
    VERIFY_ARE_EQUAL(StatusOf(missing), 404);
    VERIFY_IS_FALSE(missing.Header().HasKey(L"mutualEncoding"));

    // The data is only ever sent as ASCII, and a reply's encoding has to match the request's
    // (M2-103-UM Table 14), so any other encoding is refused with 415.
    auto const other = get(4, "{\"resource\":\"X-Patch\",\"mutualEncoding\":\"Mcoded7\"}");
    VERIFY_ARE_EQUAL(StatusOf(other), 415);
    VERIFY_IS_FALSE(other.Header().HasKey(L"mutualEncoding"));
    VERIFY_IS_FALSE(other.Header().GetNamedString(L"message", L"").empty());

    auto const compressed = get(5, "{\"resource\":\"X-Patch\",\"mutualEncoding\":\"zlib+Mcoded7\"}");
    VERIFY_ARE_EQUAL(StatusOf(compressed), 415);

    auto const builtIn = get(6, "{\"resource\":\"ResourceList\",\"mutualEncoding\":\"Mcoded7\"}");
    VERIFY_ARE_EQUAL(StatusOf(builtIn), 415);

    // A resource that isn't there is 404, whatever encoding was asked for.
    auto const missingOther = get(7, "{\"resource\":\"X-None\",\"mutualEncoding\":\"Mcoded7\"}");
    VERIFY_ARE_EQUAL(StatusOf(missingOther), 404);

    // An encoding that isn't text is a wrong-typed header field.
    auto const wrongType = get(8, "{\"resource\":\"X-Patch\",\"mutualEncoding\":7}");
    VERIFY_ARE_EQUAL(StatusOf(wrongType), 400);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceResourceListPagingIsHonest()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateVirtualDevice(L"CI Paging Device");
    auto responder = device->Device.CapabilityInquiry();

    responder.SetResource(L"X-Object", L"", L"{\"a\":1}");
    responder.SetResource(L"X-Array", L"", L"[1,2,3]");

    MidiProgramList programList{};
    MidiProgramListEntry program{};
    program.Title(L"Program 1");
    programList.Entries().Append(program);
    responder.SetProgramList(L"", programList);

    MidiResourceList list{};

    for (auto const name : { L"X-Object", L"X-Empty", L"ChCtrlList", L"X-Array", L"ProgramList" })
    {
        MidiResourceListEntry entry{ name };
        entry.CanPaginate(true);
        list.Entries().Append(entry);
    }

    responder.ResourceList(list);
    responder.IsEnabled(true);

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(3000);

    auto const found = session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

    auto const resources = session.GetResourceListAsync(found.GetAt(0).Muid()).get();
    VERIFY_IS_NOT_NULL(resources);

    auto const pages = [&](wchar_t const* name)
    {
        auto const entry = resources.GetEntry(name);
        VERIFY_IS_NOT_NULL(entry, name);
        return entry.CanPaginate();
    };

    // M2-103-UM section 8.6.2: canPaginate only where the device can page.
    VERIFY_IS_FALSE(pages(L"X-Object"), L"an object can't be paged");
    VERIFY_IS_FALSE(pages(L"X-Empty"), L"there's nothing to page");
    VERIFY_IS_FALSE(pages(L"ChCtrlList"), L"there's nothing to page");
    VERIFY_IS_TRUE(pages(L"X-Array"));
    VERIFY_IS_TRUE(pages(L"ProgramList"));

    // The application's own list is left as it was.
    VERIFY_IS_TRUE(responder.ResourceList().GetEntry(L"X-Object").CanPaginate());

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceRefusesFlowControl()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Flow Control Device", 0x0234573);

    std::atomic<uint32_t> raised{ 0 };
    auto const token = rig->Responder.PropertySetRequested([&](auto&&, auto&&) { raised++; });

    auto const get = [&](uint8_t const requestId, std::string const& header)
    {
        rig->Fake->Endpoint.SendPropertyChunk(0x34, rig->DeviceMuid, requestId, header, 1, 1, "");

        auto const reply = WaitForGetReply(*rig->Fake, requestId);
        VERIFY_IS_NOT_NULL(reply);

        return reply;
    };

    // M2-103-UM sections 15.2 and 15.3: 406 for flow control, with a message and no data.
    auto const refused = get(1, "{\"resource\":\"X-Patch\",\"flowControl\":true}");
    VERIFY_ARE_EQUAL(StatusOf(refused), 406);
    VERIFY_IS_FALSE(refused.Header().GetNamedString(L"message", L"").empty());
    VERIFY_ARE_EQUAL(refused.Body().Size(), (uint32_t)0);

    auto const wrongType = get(2, "{\"resource\":\"X-Patch\",\"flowControl\":\"yes\"}");
    VERIFY_ARE_EQUAL(StatusOf(wrongType), 400);
    VERIFY_ARE_EQUAL(wrongType.Body().Size(), (uint32_t)0);

    auto const served = get(3, "{\"resource\":\"X-Patch\",\"flowControl\":false}");
    VERIFY_ARE_EQUAL(StatusOf(served), 200);
    VERIFY_IS_TRUE(served.Body().Size() > 0);

    // A Set is answered on its first chunk, because a flow control sender waits there.
    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 4, "{\"resource\":\"X-Patch\",\"flowControl\":true}", 2, 1, "{\"volume\":");

    auto const setReply = WaitForSetReply(*rig->Fake, 4);
    VERIFY_IS_NOT_NULL(setReply);
    VERIFY_ARE_EQUAL(StatusOf(setReply), 406);
    VERIFY_IS_FALSE(setReply.Header().GetNamedString(L"message", L"").empty());

    rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, 4, "", 2, 2, "20}");
    Sleep(300);

    size_t replies{ 0 };

    for (auto const& message : MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply))
    {
        if (message.RequestId() == 4)
        {
            replies++;
        }
    }

    VERIFY_ARE_EQUAL(replies, (size_t)1, L"one reply");

    VERIFY_ARE_EQUAL(SendSet(*rig, 5, "{\"resource\":\"X-Patch\",\"flowControl\":1}", "{\"volume\":20}"), 400);

    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)0, L"the application never sees a refused Set");
    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 6));

    rig->Responder.PropertySetRequested(token);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceTakesFourRequestsAtOnce()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Four Requests Device", 0x0234574);

    // What the device says it takes.
    {
        auto session = MidiCapabilityInquirySession::Create(rig->Device->ClientConnection);
        session.ResponseTimeoutMilliseconds(3000);

        auto const found = session.DiscoverAsync().get();
        VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);

        auto const muid = found.GetAt(0).Muid();
        VERIFY_ARE_EQUAL((int)session.RequestPropertyExchangeCapabilitiesAsync(muid).get(), (int)MidiCapabilityInquiryStatus::Success);
        VERIFY_ARE_EQUAL(session.GetResponder(muid).MaximumSimultaneousPropertyRequests(), (uint8_t)4);

        session.Close();
    }

    // Four Sets waiting on the application at once, decided last to first.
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

    for (uint8_t requestId = 1; requestId <= 4; requestId++)
    {
        rig->Fake->Endpoint.SendPropertyChunk(
            0x36, rig->DeviceMuid, requestId, "{\"resource\":\"X-Patch\"}", 1, 1,
            "{\"volume\":" + std::to_string(20 + requestId) + "}");
    }

    VERIFY_IS_TRUE(WaitFor([&]()
    {
        std::lock_guard<std::mutex> guard(lock);
        return held.size() == 4;
    }, 3000), L"all four are with the application");

    {
        std::lock_guard<std::mutex> guard(lock);

        for (size_t i = held.size(); i > 0; i--)
        {
            // The application keeps the value itself, so each Set is answered on its own.
            VERIFY_IS_TRUE(held[i - 1].TrySetResponse(200, L"", false));
            deferrals[i - 1].Complete();
        }
    }

    for (uint8_t requestId = 1; requestId <= 4; requestId++)
    {
        VERIFY_ARE_EQUAL(SetReplyStatus(*rig->Fake, requestId), 200);
    }

    rig->Responder.PropertySetRequested(token);

    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, 5));

    // Four Gets in one batch.
    std::vector<MidiMessage64> packets{};

    for (uint8_t requestId = 6; requestId <= 9; requestId++)
    {
        AppendPackets(packets, MidiCapabilityInquiryTestResponder::PackSystemExclusive(
            rig->Fake->Endpoint.PropertyChunkPayload(0x34, rig->DeviceMuid, requestId, "{\"resource\":\"X-Patch\"}", 1, 1, "")));
    }

    rig->Fake->Endpoint.SendPackets(packets);

    for (uint8_t requestId = 6; requestId <= 9; requestId++)
    {
        auto const reply = WaitForGetReply(*rig->Fake, requestId);
        VERIFY_ARE_EQUAL(StatusOf(reply), 200);

        json::JsonObject value{ nullptr };
        VERIFY_IS_TRUE(json::JsonObject::TryParse(winrt::to_hstring(TextOf(reply.Body())), value));
        VERIFY_ARE_EQUAL(value.GetNamedNumber(L"volume", 0), 10.0);
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceStopsReplyOnNak()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateLargeReplyRig(L"CI Reply Nak Device", 0x0234575);

    // M2-103-UM section 12.1.2: a NAK naming the request ends the reply.
    auto const result = ChunksAfter(*rig, 5, [&]()
    {
        std::vector<MidiMessage64> nak{};
        AppendPackets(nak, NakPackets(*rig, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry, 5));
        return nak;
    }());

    VERIFY_IS_TRUE(result.first < result.second, L"the reply stopped");

    // A new request after it is answered in full.
    auto const next = ChunksAfter(*rig, 6, {});
    VERIFY_ARE_EQUAL(next.first, (size_t)next.second);
    VERIFY_ARE_EQUAL(TextFieldOf(BodyOf(GetRepliesTo(*rig->Fake, 6))).size(), LargeTextLength);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceStopsReplyOnTerminate()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateLargeReplyRig(L"CI Reply Terminate Device", 0x0234576);

    // M2-103-UM section 12.2.3: Notify with status 144 ends the transaction.
    auto const terminated = ChunksAfter(*rig, 5, NotifyPackets(*rig, 5, 144));
    VERIFY_IS_TRUE(terminated.first < terminated.second, L"144 stopped the reply");

    // So does 408.
    auto const timedOut = ChunksAfter(*rig, 6, NotifyPackets(*rig, 6, 408));
    VERIFY_IS_TRUE(timedOut.first < timedOut.second, L"408 stopped the reply");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceNakForAnotherRequestDoesNotStopReply()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateLargeReplyRig(L"CI Reply Other Nak Device", 0x0234577);

    std::vector<MidiMessage64> others{};

    // Another Request ID, another message type, and a Notify that doesn't end anything.
    AppendPackets(others, NakPackets(*rig, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry, 9));
    AppendPackets(others, NakPackets(*rig, MidiCapabilityInquiryMessageType::PropertySetDataInquiry, 5));
    AppendPackets(others, NotifyPackets(*rig, 9, 144));
    AppendPackets(others, NotifyPackets(*rig, 5, 200));

    auto const result = ChunksAfter(*rig, 5, others);

    VERIFY_ARE_EQUAL(result.first, (size_t)result.second);

    auto const chunks = GetRepliesTo(*rig->Fake, 5);
    VERIFY_IS_TRUE(IsWhole(chunks));
    VERIFY_ARE_EQUAL(TextFieldOf(BodyOf(chunks)).size(), LargeTextLength);
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceConcurrentRepliesStayWhole()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Concurrent Replies Device", 0x0234578);

    auto const large = LargeText(LargeTextLength);
    rig->Responder.SetResource(L"X-Big", L"", winrt::hstring{ large });

    // Enough requests at once for every update to go out while the replies do.
    ReportRequestLimit(*rig->Fake, rig->DeviceMuid, 4);

    VERIFY_IS_FALSE(StartSubscription(*rig->Fake, rig->DeviceMuid, 1, "X-Patch").empty());

    // A subscribed resource whose updates take many chunks.
    std::wstring patch{ L"{\"volume\":10,\"text\":\"" };
    patch.append(8000, L'b');
    patch.append(L"\"}");
    rig->Responder.SetResource(L"X-Patch", L"", winrt::hstring{ patch });

    auto const updateCount = [&]()
    {
        return MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry).size();
    };

    auto const updatesBefore = WaitUntilQuiet(updateCount);

    // Two large Gets and a Set read back to back, while the application sends two updates.
    std::vector<MidiMessage64> packets{};

    for (uint8_t requestId = 10; requestId <= 11; requestId++)
    {
        AppendPackets(packets, MidiCapabilityInquiryTestResponder::PackSystemExclusive(
            rig->Fake->Endpoint.PropertyChunkPayload(0x34, rig->DeviceMuid, requestId, "{\"resource\":\"X-Big\"}", 1, 1, "")));
    }

    AppendPackets(packets, MidiCapabilityInquiryTestResponder::PackSystemExclusive(
        rig->Fake->Endpoint.PropertyChunkPayload(0x36, rig->DeviceMuid, 12, "{\"resource\":\"X-Patch\",\"setPartial\":true}", 1, 1, "{\"/volume\":10}")));

    rig->Fake->Endpoint.SendPackets(packets);

    VERIFY_ARE_EQUAL(rig->Responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);
    VERIFY_ARE_EQUAL(rig->Responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    VERIFY_ARE_EQUAL(SetReplyStatus(*rig->Fake, 12), 200);

    WaitUntilQuiet([&]()
    {
        return GetRepliesTo(*rig->Fake, 10).size() + GetRepliesTo(*rig->Fake, 11).size() + updateCount();
    });

    for (uint8_t requestId = 10; requestId <= 11; requestId++)
    {
        auto const chunks = GetRepliesTo(*rig->Fake, requestId);

        LOG_OUTPUT(L"Get %u: %zu chunks", requestId, chunks.size());
        VERIFY_IS_TRUE(IsWhole(chunks), L"every chunk of the Get reply, in order");
        VERIFY_ARE_EQUAL(TextFieldOf(BodyOf(chunks)).size(), LargeTextLength);
    }

    // Updates, by Request ID, sent after the Gets and the Set arrived.
    std::map<uint8_t, std::vector<MidiCapabilityInquiryMessage>> updates{};

    auto const all = MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry);

    for (size_t i = updatesBefore; i < all.size(); i++)
    {
        updates[all[i].RequestId()].push_back(all[i]);
    }

    LOG_OUTPUT(L"%zu updates", updates.size());
    VERIFY_IS_TRUE(updates.size() >= 2, L"both notifications are sent");

    for (auto const& update : updates)
    {
        VERIFY_IS_TRUE(IsWhole(update.second), L"every chunk of the update, in order");

        json::JsonObject value{ nullptr };
        VERIFY_IS_TRUE(json::JsonObject::TryParse(winrt::to_hstring(BodyOf(update.second)), value));
        VERIFY_ARE_EQUAL(value.GetNamedString(L"text", L"").size(), (uint32_t)8000);
    }
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceReassemblesEachGroupSeparately()
{
    if (IsGapClosureDisabled()) return;

    // One block across groups 1 and 2 (indexes 0 and 1).
    auto const device = CreateVirtualDevice(L"CI Group Reassembly Device", { MakeBlock(0, 0, 2, 0x02) });
    auto responder = device->Device.CapabilityInquiry();

    responder.SetResource(L"X-Patch", L"", L"{\"a\":1}");
    responder.IsEnabled(true);

    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator fake(device->ClientConnection, 0x0234579);

    auto const discovery = MidiCapabilityInquiryTestResponder::PackSystemExclusive(DiscoveryPayload(0x0234579), 0);

    std::vector<MidiMessage64> capabilities{};
    AppendPackets(capabilities, MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesInquiry(
        0, MidiGroup((uint8_t)1), fake.Endpoint.Muid(), deviceMuid, 4, 0x02));

    VERIFY_IS_TRUE(discovery.size() > 1);
    VERIFY_IS_TRUE(capabilities.size() > 1);

    // M2-104-UM: system exclusive streams on different groups are separate. These two arrive a
    // packet at a time, taking turns.
    std::vector<MidiMessage64> packets{};

    for (size_t i = 0; i < discovery.size() || i < capabilities.size(); i++)
    {
        if (i < discovery.size()) packets.push_back(discovery[i]);
        if (i < capabilities.size()) packets.push_back(capabilities[i]);
    }

    fake.Endpoint.SendPackets(packets);

    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(fake, MidiCapabilityInquiryMessageType::DiscoveryReply).empty(); }, 3000),
        L"the Discovery on group 1 is answered");
    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(fake, MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiryReply).empty(); }, 3000),
        L"the inquiry on group 2 is answered");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceSetReplyFitsThePeer()
{
    if (IsGapClosureDisabled()) return;

    auto const rig = CreateSetRig(L"CI Set Reply Size Device", 0x0234580);

    // The initiator takes 512 bytes, the least any device may declare.
    rig->Fake->Endpoint.SendRawSystemExclusive(DiscoveryPayload(0x0234580));
    VERIFY_IS_TRUE(WaitFor([&]() { return !MessagesTo(*rig->Fake, MidiCapabilityInquiryMessageType::DiscoveryReply).empty(); }, 3000));

    // The longest message that fits in one 512 byte reply.
    auto const fits = [](size_t const length)
    {
        json::JsonObject header{};
        header.SetNamedValue(L"status", json::JsonValue::CreateNumberValue(405));
        header.SetNamedValue(L"message", json::JsonValue::CreateStringValue(winrt::hstring{ std::wstring(length, L'a') }));

        return MidiCapabilityInquiryMessageBuilder::GetPropertyChunkCount(header, 0, 512) != 0;
    };

    size_t longest{ 0 };

    while (longest < 512 && fits(longest + 1))
    {
        longest++;
    }

    LOG_OUTPUT(L"Longest message that fits: %zu", longest);
    VERIFY_IS_TRUE(longest > 0 && longest < 512);

    std::mutex lock{};
    std::vector<bool> returns{};
    std::wstring message{};

    auto const token = rig->Responder.PropertySetRequested([&](auto&&, MidiPropertySetRequestedEventArgs const& args)
    {
        std::lock_guard<std::mutex> guard(lock);
        returns.push_back(args.TrySetResponse(405, winrt::hstring{ message }, false));
    });

    struct Case
    {
        size_t Length;
        bool Accepted;
    };

    Case const cases[]
    {
        { longest, true },
        { longest + 1, false },
        { 512, false },
    };

    uint8_t requestId{ 1 };

    for (auto const& item : cases)
    {
        {
            std::lock_guard<std::mutex> guard(lock);
            message = std::wstring(item.Length, L'a');
            returns.clear();
        }

        rig->Fake->Endpoint.SendPropertyChunk(0x36, rig->DeviceMuid, requestId, "{\"resource\":\"X-Patch\"}", 1, 1, "{\"volume\":20}");

        auto const reply = WaitForSetReply(*rig->Fake, requestId);
        VERIFY_IS_NOT_NULL(reply, L"a reply is always sent");
        VERIFY_ARE_EQUAL(StatusOf(reply), item.Accepted ? 405 : 500);

        if (item.Accepted)
        {
            VERIFY_ARE_EQUAL(reply.Header().GetNamedString(L"message", L"").size(), (uint32_t)item.Length);
        }

        {
            std::lock_guard<std::mutex> guard(lock);
            VERIFY_IS_TRUE(returns == std::vector<bool>({ item.Accepted }));
        }

        requestId++;
    }

    VERIFY_IS_TRUE(StoredPatchIsUnchanged(*rig, requestId));

    rig->Responder.PropertySetRequested(token);
}

void MidiCapabilityInquirySessionTests::TestSessionGetAllProfilesRefreshesBlocks()
{
    if (IsGapClosureDisabled()) return;

    // One block across groups 1 and 2 (indexes 0 and 1). The device's own responder stays off,
    // and a test responder on its side of the connection answers instead.
    auto const device = CreateVirtualDevice(L"CI Profile Block Device", { MakeBlock(0, 0, 2, 0x02) });

    constexpr uint32_t deviceMuid{ 0x0135792 };

    auto session = MidiCapabilityInquirySession::Create(device->ClientConnection);
    session.ResponseTimeoutMilliseconds(1000);

    auto const sessionMuid = session.SourceMuid().AsCombined28BitValue();

    auto const profileReply = [&](uint8_t const deviceId, bool const withProfile)
    {
        auto bytes = CiHeader(deviceId, 0x21, 0x02, deviceMuid, sessionMuid);

        bytes.insert(bytes.end(), { static_cast<uint8_t>(withProfile ? 1 : 0), 0x00 });

        if (withProfile)
        {
            bytes.insert(bytes.end(), { 0x7E, 0x21, 0x00, 0x01, 0x01 });
        }

        bytes.insert(bytes.end(), { 0x00, 0x00 });

        return bytes;
    };

    MidiCapabilityInquiryTestResponder deviceSide{};
    deviceSide.AnswerDiscovery(false);
    deviceSide.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() == MidiCapabilityInquiryMessageType::ProfileInquiry && message.DeviceId() == 0x7F)
        {
            // A channel on each group of the block, then the block itself.
            deviceSide.SendRawSystemExclusive(profileReply(0x00, true), 0);
            deviceSide.SendRawSystemExclusive(profileReply(0x00, true), 1);
            deviceSide.SendRawSystemExclusive(profileReply(0x7F, false), 0);
        }

        return true;
    });
    deviceSide.Start(device->DeviceConnection, deviceMuid);

    // A Discovery Reply nobody asked for, naming block 0. The session never ran Discovery, so it
    // hasn't read the endpoint's blocks yet.
    auto reply = CiHeader(0x7F, 0x71, 0x02, deviceMuid, sessionMuid);
    reply.insert(reply.end(), { 0x00, 0x00, 0x41, 0x0B, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00 });
    reply.push_back(0x0C);
    reply.insert(reply.end(), { 0x00, 0x04, 0x00, 0x00 });
    reply.push_back(0x00);
    reply.push_back(0x00);

    deviceSide.SendRawSystemExclusive(reply, 0);

    VERIFY_IS_TRUE(WaitFor([&]()
    {
        try
        {
            return session.GetResponder(MidiUniqueId(deviceMuid)) != nullptr;
        }
        catch (...)
        {
            return false;
        }
    }, 3000), L"the session knows the responder");

    auto const all = session.GetAllProfilesAsync(MidiUniqueId(deviceMuid)).get();

    deviceSide.Stop();

    VERIFY_ARE_EQUAL((int)all.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(all.Replies().Size(), (uint32_t)3, L"the reply from group 2 is kept");

    bool sawSecondGroup{ false };

    for (auto const& item : all.Replies())
    {
        if (item.Group() != nullptr && item.Group().Index() == 1)
        {
            sawSecondGroup = true;
        }
    }

    VERIFY_IS_TRUE(sawSecondGroup);

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceHoldsUpdatesPastTheInitiatorsLimit()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateSubscribableDevice(L"CI Held Update Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    // This initiator never says how many requests at once it takes, so it gets one at a time.
    FakeInitiator owner(device->ClientConnection, 0x0234581);

    VERIFY_IS_FALSE(StartSubscription(owner, deviceMuid, 1, "X-Patch").empty());

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);
    VERIFY_IS_TRUE(WaitFor([&]() { return UpdatesTo(owner).size() == 1; }, 3000));

    // M2-103-UM section 5.3: these wait until the first is answered. They still count as told.
    responder.SetResource(L"X-Patch", L"", L"{\"a\":2}");
    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    responder.SetResource(L"X-Patch", L"", L"{\"a\":3}");
    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    Sleep(500);
    VERIFY_ARE_EQUAL(UpdatesTo(owner).size(), (size_t)1, L"nothing more until the first is answered");

    owner.Endpoint.SendPropertyChunk(0x39, deviceMuid, UpdatesTo(owner).front().RequestId(), "{\"status\":200}", 1, 1, "");

    VERIFY_IS_TRUE(WaitFor([&]() { return UpdatesTo(owner).size() == 2; }, 3000), L"the held update goes out");

    // Both changes go out as one update, with the newest data.
    auto const held = UpdatesTo(owner).back();

    VERIFY_ARE_EQUAL(held.Header().GetNamedString(L"command", L""), winrt::hstring{ L"full" });
    VERIFY_ARE_EQUAL(BodyOf({ held }), std::string{ "{\"a\":3}" });

    Sleep(500);
    VERIFY_ARE_EQUAL(UpdatesTo(owner).size(), (size_t)2, L"one update for both changes");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceFollowsTheInitiatorsRequestLimit()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateSubscribableDevice(L"CI Request Limit Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator owner(device->ClientConnection, 0x0234582);

    ReportRequestLimit(owner, deviceMuid, 2);

    VERIFY_IS_FALSE(StartSubscription(owner, deviceMuid, 1, "X-Patch").empty());

    for (uint32_t i = 0; i < 3; i++)
    {
        VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);
    }

    Sleep(500);
    VERIFY_ARE_EQUAL(UpdatesTo(owner).size(), (size_t)2, L"two at once, and the third waits");

    // A NAK answers an update too.
    auto const refused = UpdatesTo(owner).front().RequestId();

    owner.Endpoint.SendAcknowledgment(
        true, deviceMuid, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry, 0x20, 0,
        { refused, 0, 0, 0, 0 });

    VERIFY_IS_TRUE(WaitFor([&]() { return UpdatesTo(owner).size() == 3; }, 3000), L"the held update goes out");

    auto const updates = UpdatesTo(owner);
    VERIFY_ARE_NOT_EQUAL(updates[2].RequestId(), updates[1].RequestId(), L"not with the ID still waiting for an answer");
}

void MidiCapabilityInquirySessionTests::TestVirtualDeviceHeldEndTakesThePlaceOfAnUpdate()
{
    if (IsGapClosureDisabled()) return;

    auto const device = CreateSubscribableDevice(L"CI Held End Device", L"{\"a\":1}");
    auto responder = device->Device.CapabilityInquiry();
    auto const deviceMuid = responder.GetMuid(0);

    FakeInitiator owner(device->ClientConnection, 0x0234583);

    auto const subscribeId = StartSubscription(owner, deviceMuid, 1, "X-Patch");
    VERIFY_IS_FALSE(subscribeId.empty());

    // An update the initiator never answers, and one held behind it.
    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);
    VERIFY_IS_TRUE(WaitFor([&]() { return UpdatesTo(owner).size() == 1; }, 3000));

    auto const firstArrived = GetTickCount64();

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged(L"X-Patch", L""), (uint32_t)1);

    // Removing the resource ends the subscription, so the end replaces the held update.
    VERIFY_IS_TRUE(responder.RemoveResource(L"X-Patch", L""));

    // It goes out once the device stops waiting for an answer to the first update.
    VERIFY_IS_TRUE(WaitFor([&]() { return UpdatesTo(owner).size() >= 2; }, 6000), L"the end goes out");
    VERIFY_IS_TRUE(GetTickCount64() - firstArrived >= 3000, L"not before the device stops waiting");

    auto const end = UpdatesTo(owner).back();

    VERIFY_ARE_EQUAL(end.Header().GetNamedString(L"command", L""), winrt::hstring{ L"end" });
    VERIFY_ARE_EQUAL(end.Header().GetNamedString(L"subscribeId", L""), subscribeId);

    Sleep(500);
    VERIFY_ARE_EQUAL(UpdatesTo(owner).size(), (size_t)2, L"no update after the end");
}
