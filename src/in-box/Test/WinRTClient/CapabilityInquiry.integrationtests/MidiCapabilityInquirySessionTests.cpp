// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "MidiCiDrumNoteMapQuery.h"
#include "MidiCiProgramListQuery.h"
#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include <future>

using namespace winrt::Windows::Devices::Midi2;
using namespace winrt::Windows::Devices::Midi2::CapabilityInquiry;
using namespace winrt::Windows::Devices::Midi2::Diagnostics;

#include "..\LoopbackStressHelpers.h"

namespace json = winrt::Windows::Data::Json;

namespace
{
    // The two ends of a diagnostic loopback. What goes into one comes out of the other, which is
    // what lets an initiator and a device be tested together without any hardware.
    struct LoopbackPair
    {
        MidiSession Session{ nullptr };
        MidiEndpointConnection Initiator{ nullptr };
        MidiEndpointConnection Device{ nullptr };

        ~LoopbackPair()
        {
            if (Session != nullptr)
            {
                Session.Close();
            }
        }
    };

    std::unique_ptr<LoopbackPair> CreateLoopbackPair(std::wstring const& name)
    {
        VERIFY_IS_TRUE(MidiApi::EnsureServiceAvailable());

        auto pair = std::make_unique<LoopbackPair>();

        pair->Session = MidiSession::Create(winrt::hstring{ name });
        VERIFY_IS_NOT_NULL(pair->Session);

        pair->Initiator = pair->Session.CreateEndpointConnection(
            MidiDiagnostics::DiagnosticsLoopbackAEndpointDeviceId());
        VERIFY_IS_NOT_NULL(pair->Initiator);

        pair->Device = pair->Session.CreateEndpointConnection(
            MidiDiagnostics::DiagnosticsLoopbackBEndpointDeviceId());
        VERIFY_IS_NOT_NULL(pair->Device);

        return pair;
    }

    // Everything the tests do needs a discovered responder first, because a responder is how the
    // session learns the identifier to address and the size to chunk against.
    MidiCapabilityInquiryResponder DiscoverOne(
        MidiCapabilityInquirySession const& session,
        MidiCapabilityInquiryTestResponder& responder)
    {
        auto const found = session.DiscoverAsync().get();

        VERIFY_ARE_EQUAL(found.Size(), (uint32_t)1);
        VERIFY_ARE_EQUAL(
            found.GetAt(0).Muid().AsCombined28BitValue(),
            responder.Muid().AsCombined28BitValue());

        return found.GetAt(0);
    }

    std::string MakeLongJsonArray(size_t entryCount)
    {
        std::string body{ "[" };

        for (size_t i = 0; i < entryCount; i++)
        {
            if (i > 0)
            {
                body += ",";
            }

            body += "{\"title\":\"Entry ";
            body += std::to_string(i);
            body += "\",\"bankPC\":[0,0,";
            body += std::to_string(i % 128);
            body += "]}";
        }

        body += "]";

        return body;
    }
}


void MidiCapabilityInquirySessionTests::TestDiscoveryFindsAResponder()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Discovery");

    MidiCapabilityInquiryTestResponder responder{};
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    VERIFY_IS_NOT_NULL(session);

    // The identifier is drawn fresh for the session, and must never be the broadcast value or one
    // of the reserved ones.
    VERIFY_IS_NOT_NULL(session.SourceMuid());
    VERIFY_IS_FALSE(session.SourceMuid().IsBroadcast());
    VERIFY_IS_FALSE(session.SourceMuid().IsReserved());

    auto const found = DiscoverOne(session, responder);

    VERIFY_IS_TRUE(found.SupportsPropertyExchange());
    VERIFY_IS_TRUE(found.SupportsProfiles());
    VERIFY_IS_FALSE(found.SupportsProcessInquiry());

    VERIFY_ARE_EQUAL(found.ReceivableMaximumSystemExclusiveSize(), (uint32_t)512);

    VERIFY_IS_NOT_NULL(found.Identity());
    VERIFY_ARE_EQUAL(found.Identity().SystemExclusiveId().at(2), (uint8_t)0x41);

    // Asking again must not produce a second copy of the same device.
    session.DiscoverAsync().get();
    VERIFY_ARE_EQUAL(session.GetResponders().Size(), (uint32_t)1);

    VERIFY_IS_NOT_NULL(session.GetResponder(found.Muid()));

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestDiscoveryFindsNothingWhenNobodyAnswers()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Discovery Silent");

    MidiCapabilityInquiryTestResponder responder{};
    responder.AnswerDiscovery(false);
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(500);

    auto const found = session.DiscoverAsync().get();

    // A cable with nothing on it is an ordinary outcome, not a failure.
    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)0);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestGetPropertyDataReturnsTheResource()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Get Property");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("DeviceInfo", "{\"manufacturer\":\"Contoso\",\"model\":\"Test Keyboard\"}");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"DeviceInfo"));

    auto const response = session.GetPropertyDataAsync(found.Muid(), header).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(response.ResourceStatus(), 200);
    VERIFY_ARE_EQUAL(response.ChunkCount(), (uint16_t)1);

    VERIFY_IS_NOT_NULL(response.BodyAsJson());
    VERIFY_ARE_EQUAL(
        response.BodyAsJson().GetObject().GetNamedString(L"manufacturer"),
        winrt::hstring{ L"Contoso" });

    session.Close();
    responder.Stop();
}

// An application that answers capability inquiry as well as asking it must be able to say what it
// actually answers. These used to be fixed inside DiscoverAsync, so every session claimed property
// exchange and profiles whether or not the application implemented either.
void MidiCapabilityInquirySessionTests::TestDeclaredCapabilitiesAreWhatGoesOnTheWire()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Declared Capabilities");

    MidiCapabilityInquiryTestResponder responder{};
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    // What a session declares when the application says nothing, which is what it always used to
    // declare. Property exchange plus profile configuration, and the specification's minimum size.
    {
        auto session = MidiCapabilityInquirySession::Create(pair->Initiator);

        VERIFY_ARE_EQUAL(
            (uint32_t)session.SupportedCategories(),
            (uint32_t)(MidiCapabilityInquiryCategories::PropertyExchange |
                       MidiCapabilityInquiryCategories::ProfileConfiguration));

        VERIFY_ARE_EQUAL(
            session.ReceivableMaximumSystemExclusiveSize(),
            MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize());

        (void)session.DiscoverAsync().get();

        VERIFY_ARE_EQUAL(responder.LastInitiatorCategories(), (uint8_t)0x0C,
            L"the default declaration is unchanged");
        VERIFY_ARE_EQUAL(
            responder.LastInitiatorReceivableSize(),
            MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize());

        session.Close();
    }

    // An application that answers nothing says so, which is the case this exists for.
    {
        auto session = MidiCapabilityInquirySession::Create(pair->Initiator);

        session.SupportedCategories(MidiCapabilityInquiryCategories::None);
        session.ReceivableMaximumSystemExclusiveSize(4096);

        (void)session.DiscoverAsync().get();

        VERIFY_ARE_EQUAL(responder.LastInitiatorCategories(), (uint8_t)0x00,
            L"a session that answers nothing declares nothing");
        VERIFY_ARE_EQUAL(responder.LastInitiatorReceivableSize(), (uint32_t)4096);

        session.Close();
    }

    // One category on its own, so a passing test cannot be the default sneaking through.
    {
        auto session = MidiCapabilityInquirySession::Create(pair->Initiator);

        session.SupportedCategories(MidiCapabilityInquiryCategories::ProfileConfiguration);

        // Below the minimum every profile and property exchange device has to accept, so it is
        // raised rather than declared as something the device could not honor.
        session.ReceivableMaximumSystemExclusiveSize(16);

        (void)session.DiscoverAsync().get();

        VERIFY_ARE_EQUAL(responder.LastInitiatorCategories(), (uint8_t)0x04);
        VERIFY_ARE_EQUAL(
            responder.LastInitiatorReceivableSize(),
            MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize(),
            L"a size below the minimum is raised to it");

        session.Close();
    }

    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestPropertyExchangeCapabilitiesComeFirst()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Capabilities First");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("DeviceInfo", "{\"manufacturer\":\"Contoso\"}");
    responder.SetResource("ChannelList", "[]");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    // Nothing has asked for a property yet, so the responder has said nothing about its limits.
    VERIFY_ARE_EQUAL(found.MaximumSimultaneousPropertyRequests(), (uint8_t)0);

    VERIFY_IS_NOT_NULL(session.GetDeviceInfoAsync(found.Muid()).get());

    // The test responder replies with four.
    VERIFY_ARE_EQUAL(
        session.GetResponder(found.Muid()).MaximumSimultaneousPropertyRequests(), (uint8_t)4);

    auto const log = responder.MessageLog();

    size_t capabilitiesInquiries{ 0 };
    size_t firstCapabilitiesInquiry{ log.size() };
    size_t firstPropertyGet{ log.size() };

    for (size_t i = 0; i < log.size(); i++)
    {
        if (log[i] == MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry)
        {
            capabilitiesInquiries++;

            if (firstCapabilitiesInquiry == log.size())
            {
                firstCapabilitiesInquiry = i;
            }
        }
        else if (log[i] == MidiCapabilityInquiryMessageType::PropertyGetDataInquiry &&
                 firstPropertyGet == log.size())
        {
            firstPropertyGet = i;
        }
    }

    VERIFY_ARE_EQUAL(capabilitiesInquiries, (size_t)1);
    VERIFY_IS_LESS_THAN(firstCapabilitiesInquiry, firstPropertyGet);

    // Asking for a second resource must not repeat the capabilities transaction.
    VERIFY_IS_NOT_NULL(session.GetChannelListAsync(found.Muid()).get());

    auto const secondLog = responder.MessageLog();

    capabilitiesInquiries = 0;

    for (auto const messageType : secondLog)
    {
        if (messageType == MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry)
        {
            capabilitiesInquiries++;
        }
    }

    VERIFY_ARE_EQUAL(capabilitiesInquiries, (size_t)1);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestLargeResourceIsReassembledFromChunks()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Chunked");

    // Long enough that a device with the smallest legal buffer must break it up.
    auto const body = MakeLongJsonArray(200);

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ProgramList", body);
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(4000);

    auto const found = DiscoverOne(session, responder);

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"ProgramList"));

    auto const response = session.GetPropertyDataAsync(found.Muid(), header).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);

    // This is the whole point of the test: it has to have taken several chunks, or it proves
    // nothing about reassembly.
    VERIFY_IS_GREATER_THAN(response.ChunkCount(), (uint16_t)1);

    VERIFY_ARE_EQUAL(response.Body().Size(), (uint32_t)body.size());

    VERIFY_IS_NOT_NULL(response.BodyAsJson());
    VERIFY_ARE_EQUAL(response.BodyAsJson().GetArray().Size(), (uint32_t)200);
    VERIFY_ARE_EQUAL(
        response.BodyAsJson().GetArray().GetObjectAt(199).GetNamedString(L"title"),
        winrt::hstring{ L"Entry 199" });

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestSilenceIsReportedAsNoResponse()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI No Response");

    MidiCapabilityInquiryTestResponder responder{};
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    // A device may simply not implement a resource, and is allowed to say nothing at all.
    responder.AnswerNothing(true);
    session.ResponseTimeoutMilliseconds(400);

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"SomethingElse"));

    auto const start = std::chrono::steady_clock::now();
    auto const response = session.GetPropertyDataAsync(found.Muid(), header).get();
    auto const elapsed = std::chrono::steady_clock::now() - start;

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NoResponse);

    // It has to actually give up, not hang, and not return before the device had a chance.
    VERIFY_IS_GREATER_THAN_OR_EQUAL(
        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), (int64_t)350);

    VERIFY_IS_LESS_THAN(
        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), (int64_t)5000);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestNegativeAcknowledgmentIsReported()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Nak");

    MidiCapabilityInquiryTestResponder responder{};
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    responder.AnswerWithNak(true);

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"DeviceInfo"));

    auto const response = session.GetPropertyDataAsync(found.Muid(), header).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(response.NakStatusCode(), (uint8_t)0x01);

    // The specification asks that the device's own words be shown to the person using the app, so
    // they have to survive as far as the caller.
    VERIFY_ARE_EQUAL(response.NakStatusMessage(), winrt::hstring{ L"Not available" });

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestDecliningStatusIsReported()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Declined");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("DeviceInfo", "{}");
    responder.SetResourceStatus(404);
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    json::JsonObject header{};
    header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"DeviceInfo"));

    auto const response = session.GetPropertyDataAsync(found.Muid(), header).get();

    // A reply which arrived and said no is not the same as no reply, and the header status is how
    // a device says no without sending a negative acknowledgment.
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(response.ResourceStatus(), 404);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestNamedResourcesAreParsed()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Named Resources");

    MidiCapabilityInquiryTestResponder responder{};

    responder.SetResource("ResourceList",
        "[{\"resource\":\"DeviceInfo\"},"
        "{\"resource\":\"ChannelList\"},"
        "{\"resource\":\"ProgramList\",\"canPaginate\":true}]");

    responder.SetResource("DeviceInfo",
        "{\"manufacturerId\":[0,0,65],\"manufacturer\":\"Contoso\",\"model\":\"Test Keyboard\"}");

    responder.SetResource("ChannelList",
        "[{\"title\":\"Part 1\",\"channel\":1,"
        "\"programTitle\":\"Piano\","
        "\"links\":[{\"resource\":\"ProgramList\",\"resId\":\"main\"}]}]");

    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    auto const resources = session.GetResourceListAsync(found.Muid()).get();

    VERIFY_IS_NOT_NULL(resources);
    VERIFY_ARE_EQUAL(resources.Entries().Size(), (uint32_t)3);
    VERIFY_IS_TRUE(resources.SupportsResource(L"ProgramList"));
    VERIFY_IS_FALSE(resources.SupportsResource(L"StateList"));

    auto const deviceInfo = session.GetDeviceInfoAsync(found.Muid()).get();

    VERIFY_IS_NOT_NULL(deviceInfo);
    VERIFY_ARE_EQUAL(deviceInfo.Manufacturer(), winrt::hstring{ L"Contoso" });
    VERIFY_ARE_EQUAL(deviceInfo.Model(), winrt::hstring{ L"Test Keyboard" });

    auto const channels = session.GetChannelListAsync(found.Muid()).get();

    VERIFY_IS_NOT_NULL(channels);
    VERIFY_ARE_EQUAL(channels.Entries().Size(), (uint32_t)1);

    // The link from a channel to its program list is how an application knows what to ask for next.
    VERIFY_ARE_EQUAL(channels.GetProgramListLinks().Size(), (uint32_t)1);
    VERIFY_ARE_EQUAL(
        channels.GetProgramListLinks().GetAt(0).ResourceId(),
        winrt::hstring{ L"main" });

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestSubscriptionDeliversUpdates()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Subscribe");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ChannelList", "[{\"title\":\"Part 1\",\"channel\":1}]");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    wil::unique_event updated{ wil::EventOptions::ManualReset };

    winrt::hstring seenCommand{};
    winrt::hstring seenBody{};

    auto const token = session.PropertySubscriptionUpdated(
        [&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
        {
            seenCommand = args.Command();

            if (args.Update() != nullptr)
            {
                seenBody = args.Update().BodyAsText();
            }

            updated.SetEvent();
        });

    auto const subscription = session.SubscribeAsync(found.Muid(), L"ChannelList", L"").get();

    VERIFY_IS_NOT_NULL(subscription);
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(subscription.ResourceStatus(), 200);
    VERIFY_IS_TRUE(subscription.IsActive());
    VERIFY_IS_FALSE(subscription.SubscribeId().empty());
    VERIFY_ARE_EQUAL(subscription.Resource(), winrt::hstring{ L"ChannelList" });

    VERIFY_ARE_EQUAL(session.GetSubscriptions().Size(), (uint32_t)1);
    VERIFY_ARE_EQUAL(responder.SubscriptionCount(), (uint32_t)1);

    // Now the device changes and tells everyone who asked.
    responder.SetResource("ChannelList", "[{\"title\":\"Part 1\",\"channel\":1,\"programTitle\":\"Strings\"}]");

    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged("ChannelList"), (uint32_t)1);

    VERIFY_IS_TRUE(updated.wait(5000), L"a subscription update arrives");

    VERIFY_ARE_EQUAL(seenCommand, winrt::hstring{ L"full" });
    VERIFY_IS_TRUE(std::wstring{ seenBody }.find(L"Strings") != std::wstring::npos,
        L"the update carries the new value, not the old one");

    session.PropertySubscriptionUpdated(token);
    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestSubscriptionRefusalIsReported()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Subscribe Refused");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ChannelList", "[]");
    responder.AcceptSubscriptions(false);
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    auto const subscription = session.SubscribeAsync(found.Muid(), L"ChannelList", L"").get();

    // The device answered, so this is not a failure to communicate. It said no, and 405 is how.
    VERIFY_IS_NOT_NULL(subscription);
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(subscription.ResourceStatus(), 405);
    VERIFY_IS_FALSE(subscription.IsActive());
    VERIFY_IS_TRUE(subscription.SubscribeId().empty());

    VERIFY_ARE_EQUAL(session.GetSubscriptions().Size(), (uint32_t)0);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestUnsubscribeStopsUpdates()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Unsubscribe");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ChannelList", "[]");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    auto const subscription = session.SubscribeAsync(found.Muid(), L"ChannelList", L"").get();

    VERIFY_IS_TRUE(subscription.IsActive());
    VERIFY_ARE_EQUAL(responder.SubscriptionCount(), (uint32_t)1);

    VERIFY_IS_TRUE(session.UnsubscribeAsync(subscription).get());

    VERIFY_IS_FALSE(subscription.IsActive());
    VERIFY_ARE_EQUAL(session.GetSubscriptions().Size(), (uint32_t)0);

    // The device has to have let go too, or it keeps sending to a subscriber that stopped
    // listening. This is what proves the end reached it rather than being dropped locally.
    VERIFY_ARE_EQUAL(responder.SubscriptionCount(), (uint32_t)0);
    VERIFY_ARE_EQUAL(responder.NotifyResourceChanged("ChannelList"), (uint32_t)0);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestResponderCanEndASubscription()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Responder Ends");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ChannelList", "[]");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    wil::unique_event ended{ wil::EventOptions::ManualReset };

    bool sawEnded{ false };

    auto const token = session.PropertySubscriptionUpdated(
        [&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
        {
            sawEnded = args.IsSubscriptionEnded();
            ended.SetEvent();
        });

    auto const subscription = session.SubscribeAsync(found.Muid(), L"ChannelList", L"").get();

    VERIFY_IS_TRUE(subscription.IsActive());

    VERIFY_ARE_EQUAL(responder.EndAllSubscriptions(), (uint32_t)1);

    VERIFY_IS_TRUE(ended.wait(5000), L"the end reaches the initiator");

    VERIFY_IS_TRUE(sawEnded);
    VERIFY_IS_FALSE(subscription.IsActive());
    VERIFY_ARE_EQUAL(session.GetSubscriptions().Size(), (uint32_t)0);

    session.PropertySubscriptionUpdated(token);
    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestVersion11ResponderIsFoundAndUsable()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Version 1.1");

    // Most shipping capability inquiry hardware is version 1.1, and its Discovery Reply stops two
    // bytes short of a current one. Dropping it would make every such device invisible.
    MidiCapabilityInquiryTestResponder responder{};
    responder.AnswerAsVersion11(true);
    responder.SetResource("DeviceInfo", "{\"manufacturer\":\"KORG\",\"model\":\"wavestate\"}");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    VERIFY_IS_NOT_NULL(found);
    VERIFY_ARE_EQUAL(found.MessageVersion(), (uint8_t)0x01);
    VERIFY_IS_TRUE(found.SupportsPropertyExchange());

    // The identity still has to come through, because that is what names the device on screen.
    VERIFY_IS_NOT_NULL(found.Identity());
    VERIFY_ARE_EQUAL(found.Identity().SystemExclusiveId().at(0), (uint8_t)0x42);
    VERIFY_ARE_EQUAL(found.Identity().DeviceFamilyLsb(), (uint8_t)0x5B);
    VERIFY_ARE_EQUAL(found.Identity().DeviceFamilyModelNumberLsb(), (uint8_t)0x05);

    // Fields that only exist from version 1.2 read as zero rather than as garbage.
    VERIFY_ARE_EQUAL(found.OutputPathId(), (uint8_t)0);
    VERIFY_ARE_EQUAL(found.FunctionBlockNumber(), (uint8_t)0);

    // And it must be usable, not merely listed.
    auto const deviceInfo = session.GetDeviceInfoAsync(found.Muid()).get();

    VERIFY_IS_NOT_NULL(deviceInfo);
    VERIFY_ARE_EQUAL(deviceInfo.Model(), winrt::hstring{ L"wavestate" });

    // The capabilities inquiry grew two bytes in 1.2 and this responder drops anything that is not
    // the 1.1 length, which is what a real 1.1 device was measured doing. Getting the declared
    // limit back is what proves we addressed it in its own version.
    VERIFY_ARE_EQUAL(
        session.GetResponder(found.Muid()).MaximumSimultaneousPropertyRequests(), (uint8_t)4);

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestInvalidateMuidForgetsTheResponder()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Invalidate");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ChannelList", "[]");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    wil::unique_event ended{ wil::EventOptions::ManualReset };

    auto const token = session.PropertySubscriptionUpdated(
        [&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
        {
            if (args.IsSubscriptionEnded())
            {
                ended.SetEvent();
            }
        });

    auto const subscription = session.SubscribeAsync(found.Muid(), L"ChannelList", L"").get();

    VERIFY_IS_TRUE(subscription.IsActive());
    VERIFY_ARE_EQUAL(session.GetResponders().Size(), (uint32_t)1);

    // A device sends this when it is switched off or unplugged.
    responder.SendInvalidateMuid();

    VERIFY_IS_TRUE(ended.wait(5000), L"the subscription is reported as ended");

    VERIFY_IS_FALSE(subscription.IsActive());
    VERIFY_ARE_EQUAL(session.GetSubscriptions().Size(), (uint32_t)0);

    // The responder itself goes too, or an application keeps offering a device that is gone.
    VERIFY_ARE_EQUAL(session.GetResponders().Size(), (uint32_t)0);
    VERIFY_IS_NULL(session.GetResponder(found.Muid()));

    session.PropertySubscriptionUpdated(token);
    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestProgramListPagesUntilItIsComplete()
{    auto const pair = CreateLoopbackPair(L"TAEF CI Paging");

    // More entries than one page holds, so the session has to ask more than once.
    std::vector<std::string> entries{};

    for (size_t i = 0; i < 250; i++)
    {
        entries.push_back(
            "{\"title\":\"Program " + std::to_string(i) + "\",\"bankPC\":[0,0," + std::to_string(i % 128) + "]}");
    }

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetPagedEntries(entries);
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(4000);

    auto const found = DiscoverOne(session, responder);

    auto const programs = session.GetProgramListAsync(found.Muid(), L"main").get();

    VERIFY_IS_NOT_NULL(programs);

    // The whole list, not the first page of it.
    VERIFY_ARE_EQUAL(programs.Entries().Size(), (uint32_t)250);
    VERIFY_ARE_EQUAL(programs.TotalCount(), (uint32_t)250);
    VERIFY_IS_FALSE(programs.HasMoreEntries());

    VERIFY_ARE_EQUAL(programs.Entries().GetAt(0).Title(), winrt::hstring{ L"Program 0" });
    VERIFY_ARE_EQUAL(programs.Entries().GetAt(249).Title(), winrt::hstring{ L"Program 249" });

    // It also has to have actually paged, or this is testing nothing.
    VERIFY_IS_GREATER_THAN(responder.RequestCount(), (uint32_t)1);

    // One page on its own still works, for an application which would rather page itself.
    auto const page = session.GetProgramListPageAsync(found.Muid(), L"main", 100, 10).get();

    VERIFY_IS_NOT_NULL(page);
    VERIFY_ARE_EQUAL(page.Entries().Size(), (uint32_t)10);
    VERIFY_ARE_EQUAL(page.Offset(), (uint32_t)100);
    VERIFY_ARE_EQUAL(page.TotalCount(), (uint32_t)250);
    VERIFY_IS_TRUE(page.HasMoreEntries());
    VERIFY_ARE_EQUAL(page.NextOffset(), (uint32_t)110);
    VERIFY_ARE_EQUAL(page.Entries().GetAt(0).Title(), winrt::hstring{ L"Program 100" });

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestSharedQueriesRespectSessionTimeout()
{
    using namespace std::chrono_literals;
    auto const pair = CreateLoopbackPair(L"TAEF CI Shared Queries");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ResourceList", R"([{"resource":"ProgramList"}])");
    responder.SetResource("ProgramList", MakeLongJsonArray(1));
    responder.SetProfiles({ MidiProfileId::CreateStandardDefined(0x20, 0x03, 0x01, 0x01) }, {});
    responder.Start(pair->Device, 0x0123456);
    VERIFY_IS_TRUE(pair->Initiator.Open());
    VERIFY_IS_TRUE(pair->Device.Open());

    auto const session = MidiCapabilityInquirySession::Create(pair->Initiator);
    VERIFY_IS_NOT_NULL(session);

    // Keyboard borrows the same session for both queries. The first query also discovers the device.
    session.ResponseTimeoutMilliseconds(500);
    auto const programs = std::make_shared<std::promise<midiapp::ProgramListResult>>();
    auto programResult = programs->get_future();
    auto const programQuery = midiapp::MidiCiProgramListQuery::Start(session, 9,
        [programs](auto result, auto) { programs->set_value(result); }, nullptr);

    VERIFY_IS_NOT_NULL(programQuery.get());
    VERIFY_ARE_EQUAL(500u, session.ResponseTimeoutMilliseconds());
    VERIFY_IS_TRUE(programResult.wait_for(8s) == std::future_status::ready);
    VERIFY_IS_TRUE(programResult.get() == midiapp::ProgramListResult::Success);
    VERIFY_ARE_EQUAL(500u, session.ResponseTimeoutMilliseconds());

    // The responder lists the profile but doesn't answer the optional Details inquiry. Even
    // this request, sent by the app rather than the SDK, must allow more than two seconds.
    session.ResponseTimeoutMilliseconds(3200);
    auto const drums = std::make_shared<std::promise<midiapp::DrumNoteMap>>();
    auto drumResult = drums->get_future();
    auto const start = std::chrono::steady_clock::now();
    auto const drumQuery = midiapp::MidiCiDrumNoteMapQuery::Start(session, pair->Initiator, 9,
        [drums](auto map) { drums->set_value(map); });

    VERIFY_IS_NOT_NULL(drumQuery.get());
    VERIFY_IS_TRUE(drumResult.wait_for(8s) == std::future_status::ready);
    VERIFY_IS_TRUE(std::chrono::steady_clock::now() - start >= 3150ms);
    auto const map = drumResult.get();
    VERIFY_IS_TRUE(map.Offered);
    VERIFY_IS_FALSE(map.DetailsKnown);
    VERIFY_IS_TRUE(map.ShowsName(36));
    VERIFY_ARE_EQUAL(3200u, session.ResponseTimeoutMilliseconds());
    VERIFY_IS_TRUE(session.IsOpen());

    responder.Stop();
    session.Close();
}

void MidiCapabilityInquirySessionTests::TestSharedDrumQueryCancelsPendingDetails()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Cancel Drum Query");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetProfiles({ MidiProfileId::CreateStandardDefined(0x20, 0x03, 0x01, 0x01) }, {});
    responder.Start(pair->Device, 0x0123456);
    VERIFY_IS_TRUE(pair->Initiator.Open());
    VERIFY_IS_TRUE(pair->Device.Open());

    auto const session = MidiCapabilityInquirySession::Create(pair->Initiator);
    VERIFY_IS_NOT_NULL(session);
    session.ResponseTimeoutMilliseconds(500);
    DiscoverOne(session, responder);

    session.ResponseTimeoutMilliseconds(30000);
    auto const completed = std::make_shared<std::atomic<bool>>(false);
    auto query = midiapp::MidiCiDrumNoteMapQuery::Start(session, pair->Initiator, 9,
        [completed](auto) { completed->store(true); });
    VERIFY_IS_NOT_NULL(query.get());

    auto const asked = LoopbackStress::WaitFor([&]()
        {
            auto const log = responder.MessageLog();
            return std::find(log.begin(), log.end(), MidiCapabilityInquiryMessageType::ProfileDetailsInquiry) != log.end();
        }, 5000);

    // Cancel must release the worker, not just suppress its callback for the next 30 seconds.
    std::weak_ptr<midiapp::MidiCiDrumNoteMapQuery> pending = query;
    query->Cancel();
    query.reset();
    VERIFY_IS_TRUE(asked);
    VERIFY_IS_TRUE(LoopbackStress::WaitFor([&]() { return pending.expired(); }, 1500));
    VERIFY_IS_FALSE(completed->load());
    VERIFY_ARE_EQUAL(30000u, session.ResponseTimeoutMilliseconds());
    VERIFY_IS_TRUE(session.IsOpen());

    responder.Stop();
    session.Close();
}

void MidiCapabilityInquirySessionTests::TestProfileInquiryReturnsBothLists()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Profiles");

    auto const enabledProfile = MidiProfileId::CreateStandardDefined(0x01, 0x01, 0x01, 0x01);
    auto const disabledProfile = MidiProfileId::CreateManufacturerSpecific(0x41, 0x00, 0x00, 0x12, 0x34);

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetProfiles({ enabledProfile }, { disabledProfile });
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    auto const response = session.GetProfilesAsync(found.Muid(), 0x7F).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(response.DeviceId(), (uint8_t)0x7F);

    VERIFY_ARE_EQUAL(response.EnabledProfiles().Size(), (uint32_t)1);
    VERIFY_IS_TRUE(response.EnabledProfiles().GetAt(0).IsSameProfileAs(enabledProfile));

    VERIFY_ARE_EQUAL(response.DisabledProfiles().Size(), (uint32_t)1);
    VERIFY_IS_TRUE(response.DisabledProfiles().GetAt(0).IsSameProfileAs(disabledProfile));

    // Asking a device to turn a profile on is a send, not a request: the device answers with a
    // broadcast report, if it answers at all.
    VERIFY_IS_TRUE(session.SendSetProfileOn(found.Muid(), 0x7F, disabledProfile, 0));
    VERIFY_IS_TRUE(session.SendSetProfileOff(found.Muid(), 0x7F, enabledProfile));

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestUnsolicitedProfileReportRaisesAnEvent()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Profile Report");

    MidiCapabilityInquiryTestResponder responder{};
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);

    wil::unique_event_nothrow reportReceived;
    reportReceived.create();

    MidiProfileId reportedProfile{ nullptr };
    uint16_t reportedChannels{ 0 };

    session.ProfileStateChanged([&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
        {
            if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::ProfileEnabledReport)
            {
                reportedProfile = args.Message().ProfileId();
                reportedChannels = args.Message().ProfileChannelCount();

                reportReceived.SetEvent();
            }
        });

    auto const profileId = MidiProfileId::CreateStandardDefined(0x02, 0x03, 0x01, 0x01);

    responder.SendProfileEnabledReport(profileId, 4);

    VERIFY_IS_TRUE(reportReceived.wait(3000));

    // A report is broadcast and arrives without anything having been asked for, which is the whole
    // reason this is an event rather than a reply.
    VERIFY_IS_NOT_NULL(reportedProfile);
    VERIFY_IS_TRUE(reportedProfile.IsSameProfileAs(profileId));
    VERIFY_ARE_EQUAL(reportedChannels, (uint16_t)4);

    session.Close();
    responder.Stop();
}

namespace
{
    // Every test of behavior that the servicing gate covers starts with this.
    bool GapClosureIsEnabled()
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
            return false;
        }

        return true;
    }

    MidiPropertyExchangeResponse GetWithReplyHeader(
        MidiCapabilityInquirySession const& session,
        MidiCapabilityInquiryTestResponder& responder,
        MidiUniqueId const& muid,
        std::string const& replyHeader)
    {
        responder.SetReplyHeader(replyHeader);

        json::JsonObject header{};
        header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"X-Patch"));

        auto const response = session.GetPropertyDataAsync(muid, header).get();
        VERIFY_IS_NOT_NULL(response);

        return response;
    }
}

void MidiCapabilityInquirySessionTests::TestReplyStatusClassesAreReported()
{
    if (!GapClosureIsEnabled()) return;

    auto const pair = CreateLoopbackPair(L"TAEF CI Status Classes");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("X-Patch", "{\"a\":1}");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(2000);
    auto const found = DiscoverOne(session, responder);

    // M2-103-UM Table 15: 201 accepts the request, so it's a success too.
    auto const accepted = GetWithReplyHeader(session, responder, found.Muid(), "{\"status\":201}");
    VERIFY_ARE_EQUAL((int)accepted.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(accepted.ResourceStatus(), 201);

    // 341 is defined but isn't success, and the device's own message comes with it.
    auto const retry = GetWithReplyHeader(session, responder, found.Muid(), "{\"status\":341,\"message\":\"Try again\"}");
    VERIFY_ARE_EQUAL((int)retry.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(retry.ResourceStatus(), 341);
    VERIFY_ARE_EQUAL(retry.NakStatusMessage(), winrt::hstring{ L"Try again" });

    // A 200-range code the spec doesn't define isn't treated as success.
    auto const undefined = GetWithReplyHeader(session, responder, found.Muid(), "{\"status\":202}");
    VERIFY_ARE_EQUAL((int)undefined.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(undefined.ResourceStatus(), 202);

    // A reply has to say how the request went. Without a status it isn't a valid reply.
    for (auto const& header : { std::string{ "{}" }, std::string{ "{\"status\":\"200\"}" }, std::string{ "{\"status\":200.5}" } })
    {
        auto const invalid = GetWithReplyHeader(session, responder, found.Muid(), header);
        VERIFY_ARE_EQUAL((int)invalid.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);
    }

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestMcoded7ReplyIsDecoded()
{
    if (!GapClosureIsEnabled()) return;

    auto const pair = CreateLoopbackPair(L"TAEF CI Mcoded7 Reply");

    // UTF-8 JSON, which only an eight bit encoding can carry as it is.
    std::string const json{ "{\"name\":\"Caf\xC3\xA9\"}" };

    auto data = winrt::single_threaded_vector<uint8_t>();

    for (auto const character : json)
    {
        data.Append(static_cast<uint8_t>(character));
    }

    winrt::Windows::Foundation::Collections::IVectorView<uint8_t> encoded{ nullptr };
    VERIFY_IS_TRUE(MidiPropertyExchangeCodec::TryEncodeMcoded7(data, encoded));

    std::string encodedText{};

    for (auto const value : encoded)
    {
        encodedText.push_back(static_cast<char>(value));
    }

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("X-Patch", encodedText);
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(2000);
    auto const found = DiscoverOne(session, responder);

    auto const response = GetWithReplyHeader(session, responder, found.Muid(),
        "{\"status\":200,\"mutualEncoding\":\"Mcoded7\",\"cacheTime\":30}");

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);

    // The raw bytes are what arrived. The text and JSON are decoded once, after reassembly.
    VERIFY_ARE_EQUAL(response.Body().Size(), encoded.Size());
    VERIFY_ARE_EQUAL(response.BodyAsText(), winrt::hstring{ L"{\"name\":\"Caf\u00E9\"}" });
    VERIFY_IS_NOT_NULL(response.BodyAsJson());
    VERIFY_ARE_EQUAL(response.BodyAsJson().GetObject().GetNamedString(L"name"), winrt::hstring{ L"Caf\u00E9" });

    VERIFY_ARE_EQUAL(response.MediaType(), winrt::hstring{ L"application/json" });
    VERIFY_IS_NOT_NULL(response.CacheTime());
    VERIFY_ARE_EQUAL(response.CacheTime().Value(), (uint64_t)30);

    // An encoding this doesn't decode leaves only the bytes.
    auto const compressed = GetWithReplyHeader(session, responder, found.Muid(),
        "{\"status\":200,\"mutualEncoding\":\"zlib+Mcoded7\"}");

    VERIFY_ARE_EQUAL((int)compressed.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(compressed.Body().Size(), encoded.Size());
    VERIFY_IS_TRUE(compressed.BodyAsText().empty());
    VERIFY_IS_NULL(compressed.BodyAsJson());
    VERIFY_IS_NULL(compressed.CacheTime());

    // So does a media type that isn't text.
    responder.SetResource("X-Patch", "{\"a\":1}");

    auto const binary = GetWithReplyHeader(session, responder, found.Muid(),
        "{\"status\":200,\"mediaType\":\"application/octet-stream\"}");

    VERIFY_ARE_EQUAL(binary.MediaType(), winrt::hstring{ L"application/octet-stream" });
    VERIFY_ARE_EQUAL(binary.Body().Size(), (uint32_t)7);
    VERIFY_IS_TRUE(binary.BodyAsText().empty());
    VERIFY_IS_NULL(binary.BodyAsJson());

    // A plain reply gets the default media type.
    auto const plain = GetWithReplyHeader(session, responder, found.Muid(), "{\"status\":200}");

    VERIFY_ARE_EQUAL(plain.MediaType(), winrt::hstring{ L"application/json" });
    VERIFY_ARE_EQUAL(plain.BodyAsText(), winrt::hstring{ L"{\"a\":1}" });
    VERIFY_IS_NOT_NULL(plain.BodyAsJson());

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestMixedCaseMediaTypeIsText()
{
    if (!GapClosureIsEnabled()) return;

    auto const pair = CreateLoopbackPair(L"TAEF CI Mixed Case Media Type");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("X-Patch", "{\"a\":1}");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(2000);
    auto const found = DiscoverOne(session, responder);

    // Media types ignore case (RFC 6838 section 4.2), so these are still JSON and text.
    auto const json = GetWithReplyHeader(session, responder, found.Muid(),
        "{\"status\":200,\"mediaType\":\"Application/JSON\"}");

    VERIFY_ARE_EQUAL((int)json.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(json.MediaType(), winrt::hstring{ L"Application/JSON" });
    VERIFY_ARE_EQUAL(json.BodyAsText(), winrt::hstring{ L"{\"a\":1}" });
    VERIFY_IS_NOT_NULL(json.BodyAsJson());

    auto const text = GetWithReplyHeader(session, responder, found.Muid(),
        "{\"status\":200,\"mediaType\":\"Text/Plain\"}");

    VERIFY_ARE_EQUAL(text.BodyAsText(), winrt::hstring{ L"{\"a\":1}" });
    VERIFY_IS_NULL(text.BodyAsJson());

    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestSessionReportsExtendedTransactions()
{
    auto const pair = CreateLoopbackPair(L"TAEF CI Extended Transactions");
    pair->Initiator.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);

    // Supported exactly when the servicing gate is on.
    VERIFY_ARE_EQUAL(session.SupportsExtendedTransactions(), Feature_Servicing_MIDICIApiGapClosure::IsEnabled());

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestSubscriptionHeadersPutCommandFirst()
{
    if (!GapClosureIsEnabled()) return;

    auto const pair = CreateLoopbackPair(L"TAEF CI Subscribe Header Order");

    MidiCapabilityInquiryTestResponder responder{};
    responder.SetResource("ChannelList", "[]");
    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    auto const found = DiscoverOne(session, responder);

    auto const subscription = session.SubscribeAsync(found.Muid(), L"ChannelList", L"").get();
    VERIFY_IS_TRUE(subscription.IsActive());

    VERIFY_IS_TRUE(session.UnsubscribeAsync(subscription).get());

    auto const texts = responder.SubscriptionHeaderTexts();

    VERIFY_ARE_EQUAL(texts.size(), (size_t)2);

    // M2-103-UM section 7.1.1: command is the first property in a subscription header.
    for (auto const& text : texts)
    {
        LOG_OUTPUT(L"%s", text.c_str());
        VERIFY_IS_TRUE(text.rfind(L"{\"command\":", 0) == 0);
    }

    VERIFY_IS_TRUE(texts[0].find(L"\"start\"") != std::wstring::npos);
    VERIFY_IS_TRUE(texts[1].find(L"\"end\"") != std::wstring::npos);

    session.Close();
    responder.Stop();
}

// ---------------------------------------------------------------- transactions and timing

namespace
{
    bool GapClosureEnabled()
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
            return false;
        }

        return true;
    }

    // The ends of a loopback, a fake device on one end and a session on the other, with the
    // device already discovered. Discovery waits out the whole timeout, so it runs with a short
    // one and the test sets its own afterward.
    struct TransactionRig
    {
        std::unique_ptr<LoopbackPair> Pair{};
        MidiCapabilityInquiryTestResponder Responder{};
        MidiCapabilityInquirySession Session{ nullptr };
        MidiCapabilityInquiryResponder Found{ nullptr };

        ~TransactionRig()
        {
            if (Session != nullptr)
            {
                Session.Close();
            }

            Responder.Stop();
        }
    };

    std::unique_ptr<TransactionRig> CreateTransactionRig(std::wstring const& name)
    {
        auto rig = std::make_unique<TransactionRig>();

        rig->Pair = CreateLoopbackPair(name);
        rig->Responder.SetResource("DeviceInfo", "{\"manufacturer\":\"Contoso\"}");
        rig->Responder.Start(rig->Pair->Device, 0x0123456);

        rig->Pair->Initiator.Open();
        rig->Pair->Device.Open();

        rig->Session = MidiCapabilityInquirySession::Create(rig->Pair->Initiator);
        VERIFY_IS_NOT_NULL(rig->Session);

        rig->Session.ResponseTimeoutMilliseconds(400);
        rig->Found = DiscoverOne(rig->Session, rig->Responder);

        return rig;
    }

    json::JsonObject ResourceHeader(wchar_t const* resource)
    {
        json::JsonObject header{};
        header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(resource));
        return header;
    }

    void SendGetReply(
        MidiCapabilityInquiryTestResponder& responder,
        MidiUniqueId const& destination,
        uint8_t requestId)
    {
        responder.SendPropertyChunk(0x35, destination, requestId, "{\"status\":200}", 1, 1, "{\"manufacturer\":\"Contoso\"}");
    }

    bool WaitUntil(std::function<bool()> const& condition, uint32_t milliseconds)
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

    int64_t MillisecondsSince(std::chrono::steady_clock::time_point const start)
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    }

    std::vector<MidiCapabilityInquiryMessage> MessagesOfType(
        MidiCapabilityInquiryTestResponder const& responder,
        MidiCapabilityInquiryMessageType const type)
    {
        std::vector<MidiCapabilityInquiryMessage> matching{};

        for (auto const& message : responder.ReceivedMessages())
        {
            if (message.MessageType() == type)
            {
                matching.push_back(message);
            }
        }

        return matching;
    }

    MidiPropertySubscription SubscribeWithId(
        TransactionRig& rig,
        wchar_t const* resource,
        std::string const& assignedId)
    {
        rig.Responder.SetMessageHook([&rig, assignedId](MidiCapabilityInquiryMessage const& message)
        {
            if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry ||
                message.Header() == nullptr ||
                message.Header().GetNamedString(L"command", L"") != L"start")
            {
                return false;
            }

            rig.Responder.SendPropertyChunk(
                0x39, message.SourceMuid(), message.RequestId(),
                "{\"status\":200,\"subscribeId\":\"" + assignedId + "\"}", 1, 1, "");

            return true;
        });

        auto subscription = rig.Session.SubscribeAsync(rig.Found.Muid(), resource, L"").get();

        rig.Responder.SetMessageHook(nullptr);

        return subscription;
    }
}

void MidiCapabilityInquirySessionTests::TestResponseTimeoutDefaultsToSpecification()
{
    if (!GapClosureEnabled()) return;

    auto const pair = CreateLoopbackPair(L"TAEF CI Timeout Default");
    pair->Initiator.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    VERIFY_IS_NOT_NULL(session);

    // M2-103-UM gives a device 3 seconds, and the cable needs time on top of that.
    VERIFY_ARE_EQUAL(session.ResponseTimeoutMilliseconds(), (uint32_t)3500);

    session.ResponseTimeoutMilliseconds(700);
    VERIFY_ARE_EQUAL(session.ResponseTimeoutMilliseconds(), (uint32_t)700);

    session.ResponseTimeoutMilliseconds(0);
    VERIFY_ARE_EQUAL(session.ResponseTimeoutMilliseconds(), (uint32_t)1);

    session.Close();
}

void MidiCapabilityInquirySessionTests::TestTimeoutWaitAcknowledgmentExtendsTheWait()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Timeout Wait");
    auto& responder = rig->Responder;

    std::atomic<bool> matchingAck{ true };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertyGetDataInquiry)
        {
            return false;
        }

        auto const source = message.SourceMuid();
        auto const requestId = message.RequestId();

        // Ten units of 100 ms: one second more than the 400 ms the session would otherwise wait.
        responder.SendAcknowledgment(false, source, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry,
            0x10, 10, { static_cast<uint8_t>(matchingAck ? requestId : (requestId ^ 0x01)) });

        responder.Defer(900, [&responder, source, requestId]() { SendGetReply(responder, source, requestId); });

        return true;
    });

    auto start = std::chrono::steady_clock::now();
    auto response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    LOG_OUTPUT(L"Extended reply took %lld ms", MillisecondsSince(start));
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);

    // An ACK naming another request leaves this one on its own timeout.
    matchingAck = false;

    start = std::chrono::steady_clock::now();
    response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    LOG_OUTPUT(L"Unmatched ACK wait took %lld ms", MillisecondsSince(start));
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NoResponse);
    VERIFY_IS_LESS_THAN(MillisecondsSince(start), (int64_t)850);

    Sleep(700);
}

void MidiCapabilityInquirySessionTests::TestLegacyNotifyEndsOrExtendsTheWait()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Legacy Notify");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(1500);

    std::atomic<int> notifyStatus{ 144 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertyGetDataInquiry)
        {
            return false;
        }

        auto const source = message.SourceMuid();
        auto const requestId = message.RequestId();
        auto const status = notifyStatus.load();

        if (status == 100)
        {
            // Still working: the reply comes after the first interval has run out.
            responder.Defer(1000, [&responder, source, requestId]()
            {
                responder.SendPropertyChunk(0x3F, source, requestId, "{\"status\":100}", 1, 1, "");
            });

            responder.Defer(2000, [&responder, source, requestId]() { SendGetReply(responder, source, requestId); });
        }
        else
        {
            responder.SendPropertyChunk(0x3F, source, requestId,
                "{\"status\":" + std::to_string(status) + "}", 1, 1, "");
        }

        return true;
    });

    auto start = std::chrono::steady_clock::now();
    auto response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_ARE_EQUAL(response.ResourceStatus(), 144);
    VERIFY_IS_LESS_THAN(MillisecondsSince(start), (int64_t)1000);

    notifyStatus = 408;

    start = std::chrono::steady_clock::now();
    response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NoResponse);
    VERIFY_IS_LESS_THAN(MillisecondsSince(start), (int64_t)1000);

    notifyStatus = 100;

    start = std::chrono::steady_clock::now();
    response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    LOG_OUTPUT(L"Notify 100 reply took %lld ms", MillisecondsSince(start));
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
}

void MidiCapabilityInquirySessionTests::TestNakForAnotherMessageIsIgnored()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Nak Other Message");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(1500);

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertyGetDataInquiry)
        {
            return false;
        }

        auto const source = message.SourceMuid();
        auto const requestId = message.RequestId();

        // Same Request ID, but it answers a Set, so it isn't about this Get.
        responder.SendAcknowledgment(true, source, MidiCapabilityInquiryMessageType::PropertySetDataInquiry,
            0x20, 0, { requestId });

        responder.Defer(200, [&responder, source, requestId]() { SendGetReply(responder, source, requestId); });

        return true;
    });

    auto const response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
}

void MidiCapabilityInquirySessionTests::TestChunkGapEndsTheReply()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Chunk Gap");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(1500);

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertyGetDataInquiry)
        {
            return false;
        }

        responder.SendPropertyChunk(0x35, message.SourceMuid(), message.RequestId(), "{\"status\":200}", 3, 1, "[1,");
        responder.SendPropertyChunk(0x35, message.SourceMuid(), message.RequestId(), "", 3, 3, "3]");

        return true;
    });

    auto const response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);

    // M2-101-UM: a receiver that sees chunks out of order says so with NAK 0x21.
    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        for (auto const& nak : MessagesOfType(responder, MidiCapabilityInquiryMessageType::Nak))
        {
            if (nak.StatusCode() == 0x21 &&
                nak.OriginalMessageType() == MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply)
            {
                return true;
            }
        }

        return false;
    }, 2000), L"the session sends NAK 0x21");
}

void MidiCapabilityInquirySessionTests::TestChunkZeroEndsTheReplyAsIncomplete()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Chunk Zero");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(1500);

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertyGetDataInquiry)
        {
            return false;
        }

        responder.SendPropertyChunk(0x35, message.SourceMuid(), message.RequestId(), "{\"status\":200}", 2, 1, "[1,");
        responder.SendPropertyChunk(0x35, message.SourceMuid(), message.RequestId(), "", 2, 0, "");

        return true;
    });

    auto const response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);
    VERIFY_IS_TRUE(response.BodyAsText().empty());

    // Chunk 0 isn't an ordering error, so it doesn't earn a NAK.
    Sleep(200);
    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::Nak).size(), (size_t)0);
}

void MidiCapabilityInquirySessionTests::TestCapabilitiesInquiryIsSharedByConcurrentRequests()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Shared Capabilities");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(2000);
    responder.SetCapabilitiesReplyDelay(300);

    std::atomic<bool> capabilitiesAnswered{ false };
    std::atomic<uint32_t> requestsTooEarly{ 0 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() == MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry)
        {
            responder.Defer(290, [&]() { capabilitiesAnswered = true; });
        }
        else if (message.MessageType() == MidiCapabilityInquiryMessageType::PropertyGetDataInquiry &&
            !capabilitiesAnswered)
        {
            requestsTooEarly++;
        }

        return false;
    });

    auto first = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo"));
    auto second = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo"));

    VERIFY_ARE_EQUAL((int)first.get().Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL((int)second.get().Status(), (int)MidiCapabilityInquiryStatus::Success);

    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry).size(), (size_t)1);
    VERIFY_ARE_EQUAL(requestsTooEarly.load(), (uint32_t)0, L"no request goes out before the capabilities reply");
}

void MidiCapabilityInquirySessionTests::TestPeerRequestLimitIsRespected()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Request Limit");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(2000);
    responder.SetSimultaneousRequests(1);

    std::atomic<int32_t> inFlight{ 0 };
    std::atomic<int32_t> mostInFlight{ 0 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::PropertyGetDataInquiry)
        {
            return false;
        }

        auto const now = ++inFlight;
        auto seen = mostInFlight.load();

        while (now > seen && !mostInFlight.compare_exchange_weak(seen, now)) {}

        auto const source = message.SourceMuid();
        auto const requestId = message.RequestId();

        responder.Defer(150, [&responder, &inFlight, source, requestId]()
        {
            inFlight--;
            SendGetReply(responder, source, requestId);
        });

        return true;
    });

    std::vector<winrt::Windows::Foundation::IAsyncOperation<MidiPropertyExchangeResponse>> operations{};

    for (int i = 0; i < 3; i++)
    {
        operations.push_back(rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")));
    }

    for (auto const& operation : operations)
    {
        VERIFY_ARE_EQUAL((int)operation.get().Status(), (int)MidiCapabilityInquiryStatus::Success);
    }

    VERIFY_ARE_EQUAL(mostInFlight.load(), 1, L"the device said it can take one request at a time");
}

void MidiCapabilityInquirySessionTests::TestFlowControlRequestIsRefusedBeforeSending()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Flow Control");

    auto header = ResourceHeader(L"DeviceInfo");
    header.SetNamedValue(L"flowControl", json::JsonValue::CreateBooleanValue(true));

    auto const response = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), header).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Failed);

    Sleep(200);
    VERIFY_ARE_EQUAL(MessagesOfType(rig->Responder, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry).size(), (size_t)0);
}

void MidiCapabilityInquirySessionTests::TestCloseCancelsAWaitingRequest()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Close Cancels");

    rig->Session.ResponseTimeoutMilliseconds(5000);
    rig->Responder.AnswerNothing(true);

    auto const start = std::chrono::steady_clock::now();
    auto operation = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo"));

    Sleep(300);
    rig->Session.Close();

    auto const response = operation.get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Canceled);
    VERIFY_IS_LESS_THAN(MillisecondsSince(start), (int64_t)2000);
}

void MidiCapabilityInquirySessionTests::TestSubscriptionNeedsAUsableId()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Subscribe Bad Id");

    auto const subscription = SubscribeWithId(*rig, L"ChannelList", "a b");

    VERIFY_IS_NOT_NULL(subscription);
    VERIFY_ARE_NOT_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_FALSE(subscription.IsActive());
    VERIFY_ARE_EQUAL(rig->Session.GetSubscriptions().Size(), (uint32_t)0);
}

void MidiCapabilityInquirySessionTests::TestDuplicateSubscribeIdDoesNotReplace()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Subscribe Duplicate Id");

    auto const first = SubscribeWithId(*rig, L"ChannelList", "dup");
    VERIFY_ARE_EQUAL((int)first.Status(), (int)MidiCapabilityInquiryStatus::Success);

    auto const second = SubscribeWithId(*rig, L"ProgramList", "dup");
    VERIFY_ARE_NOT_EQUAL((int)second.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_FALSE(second.IsActive());

    auto const held = rig->Session.GetSubscriptions();
    VERIFY_ARE_EQUAL(held.Size(), (uint32_t)1);
    VERIFY_ARE_EQUAL(held.GetAt(0).Resource(), winrt::hstring{ L"ChannelList" });
    VERIFY_IS_TRUE(first.IsActive());
}

void MidiCapabilityInquirySessionTests::TestUnsubscribeSaysWhoEndedIt()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Unsubscribe EndedBy");

    auto const subscription = rig->Session.SubscribeAsync(rig->Found.Muid(), L"ChannelList", L"").get();
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);

    VERIFY_IS_TRUE(rig->Session.UnsubscribeAsync(subscription).get());

    auto const texts = rig->Responder.SubscriptionHeaderTexts();
    VERIFY_ARE_EQUAL(texts.size(), (size_t)2);

    LOG_OUTPUT(L"%s", texts[1].c_str());
    VERIFY_IS_TRUE(texts[1].find(L"\"endedBy\":\"initiator\"") != std::wstring::npos);
}

void MidiCapabilityInquirySessionTests::TestNotifyCommandIsRefreshedOnRequest()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Notify Command");
    auto& responder = rig->Responder;

    rig->Session.ResponseTimeoutMilliseconds(1500);
    responder.SetResource("ChannelList", "[{\"title\":\"Part 1\",\"channel\":1}]");

    auto const subscription = rig->Session.SubscribeAsync(rig->Found.Muid(), L"ChannelList", L"").get();
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);

    std::mutex lock;
    std::vector<std::pair<winrt::hstring, winrt::hstring>> seen{};

    auto const token = rig->Session.PropertySubscriptionUpdated(
        [&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
        {
            std::lock_guard<std::mutex> guard(lock);
            seen.emplace_back(args.Command(), args.Update() == nullptr ? winrt::hstring{} : args.Update().BodyAsText());
        });

    auto const notify = "{\"command\":\"notify\",\"subscribeId\":\"" + winrt::to_string(subscription.SubscribeId()) + "\"}";
    auto const seenCount = [&]() { std::lock_guard<std::mutex> guard(lock); return seen.size(); };

    // By default the app is told, and decides for itself whether to fetch the data.
    VERIFY_IS_FALSE(rig->Session.AutoRefreshSubscriptions());

    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 9, notify, 1, 1, "");
    VERIFY_IS_TRUE(WaitUntil([&]() { return seenCount() == 1; }, 2000));

    {
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_ARE_EQUAL(seen[0].first, winrt::hstring{ L"notify" });
        VERIFY_IS_TRUE(seen[0].second.empty());
    }

    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry).size(), (size_t)0);

    // With auto refresh, the session fetches the resource and hands over the result.
    rig->Session.AutoRefreshSubscriptions(true);
    VERIFY_IS_TRUE(rig->Session.AutoRefreshSubscriptions());

    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 10, notify, 1, 1, "");
    VERIFY_IS_TRUE(WaitUntil([&]() { return seenCount() == 2; }, 3000));

    {
        std::lock_guard<std::mutex> guard(lock);
        VERIFY_ARE_EQUAL(seen[1].first, winrt::hstring{ L"notify" });
        VERIFY_IS_TRUE(std::wstring{ seen[1].second }.find(L"Part 1") != std::wstring::npos);
    }

    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry).size(), (size_t)1);
    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply).size(), (size_t)2);

    rig->Session.PropertySubscriptionUpdated(token);
}

void MidiCapabilityInquirySessionTests::TestUnclaimedSubscriptionCanBeHandledManually()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Unclaimed Subscription");
    auto& responder = rig->Responder;

    VERIFY_IS_FALSE(rig->Session.HandleUnclaimedSubscriptionsManually());
    rig->Session.HandleUnclaimedSubscriptionsManually(true);
    VERIFY_IS_TRUE(rig->Session.HandleUnclaimedSubscriptionsManually());

    std::atomic<uint32_t> delivered{ 0 };

    auto const token = rig->Session.MessageReceived(
        [&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
        {
            if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry)
            {
                delivered++;
            }
        });

    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 4,
        "{\"command\":\"full\",\"subscribeId\":\"zz\"}", 1, 1, "[]");

    VERIFY_IS_TRUE(WaitUntil([&]() { return delivered.load() == 1; }, 2000));

    Sleep(200);
    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply).size(), (size_t)0,
        L"the app answers, not the session");

    rig->Session.MessageReceived(token);
}

void MidiCapabilityInquirySessionTests::TestIncompleteUpdateIsAnsweredAndDropped()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Incomplete Update");
    auto& responder = rig->Responder;

    auto const subscription = rig->Session.SubscribeAsync(rig->Found.Muid(), L"ChannelList", L"").get();
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);

    std::atomic<uint32_t> updates{ 0 };
    auto const token = rig->Session.PropertySubscriptionUpdated([&](auto&&, auto&&) { updates++; });

    auto const header = "{\"command\":\"full\",\"subscribeId\":\"" + winrt::to_string(subscription.SubscribeId()) + "\"}";

    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 6, header, 2, 1, "[1,");
    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 6, "", 2, 0, "");

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        for (auto const& reply : MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply))
        {
            if (reply.RequestId() == 6 && reply.Header() != nullptr &&
                reply.Header().GetNamedNumber(L"status", 0) == 342)
            {
                return true;
            }
        }

        return false;
    }, 2000), L"the session answers 342");

    Sleep(100);
    VERIFY_ARE_EQUAL(updates.load(), (uint32_t)0);

    rig->Session.PropertySubscriptionUpdated(token);
}

// ---------------------------------------------------------------- discovery, MUIDs and fallback NAKs

namespace
{
    constexpr uint32_t RawBroadcastMuid{ 0x0FFFFFFF };

    uint32_t ValueOf(MidiUniqueId const& muid)
    {
        return muid == nullptr ? 0 : muid.AsCombined28BitValue();
    }

    void AppendRawMuid(std::vector<uint8_t>& bytes, uint32_t const muid)
    {
        bytes.push_back(static_cast<uint8_t>(muid & 0x7F));
        bytes.push_back(static_cast<uint8_t>((muid >> 7) & 0x7F));
        bytes.push_back(static_cast<uint8_t>((muid >> 14) & 0x7F));
        bytes.push_back(static_cast<uint8_t>((muid >> 21) & 0x7F));
    }

    std::vector<uint8_t> RawCiHeader(
        uint8_t const messageType,
        uint8_t const version,
        uint32_t const source,
        uint32_t const destination)
    {
        std::vector<uint8_t> bytes{ 0x7E, 0x7F, 0x0D, messageType, version };

        AppendRawMuid(bytes, source);
        AppendRawMuid(bytes, destination);

        return bytes;
    }

    std::vector<uint8_t> BytesOf(winrt::Windows::Foundation::Collections::IVector<uint8_t> const& data)
    {
        std::vector<uint8_t> bytes{};

        if (data != nullptr)
        {
            for (auto const value : data)
            {
                bytes.push_back(value);
            }
        }

        return bytes;
    }

    struct MuidRecord
    {
        uint32_t Invalidated{ 0 };
        uint32_t Replacement{ 0 };
        bool IsLocal{ false };
        bool HasFunctionBlock{ false };
        uint8_t FunctionBlock{ 0 };
    };

    struct MuidEvents
    {
        std::mutex Lock{};
        std::vector<MuidRecord> Records{};

        void Add(MidiMuidInvalidatedEventArgs const& args)
        {
            MuidRecord record{};

            record.Invalidated = ValueOf(args.InvalidatedMuid());
            record.Replacement = ValueOf(args.ReplacementMuid());
            record.IsLocal = args.IsLocal();
            record.HasFunctionBlock = args.FunctionBlockNumber() != nullptr;
            record.FunctionBlock = record.HasFunctionBlock ? args.FunctionBlockNumber().Value() : 0;

            std::lock_guard<std::mutex> guard(Lock);
            Records.push_back(record);
        }

        std::vector<MuidRecord> Snapshot()
        {
            std::lock_guard<std::mutex> guard(Lock);
            return Records;
        }
    };

    std::vector<MidiCapabilityInquiryMessage> NaksAbout(
        MidiCapabilityInquiryTestResponder const& responder,
        MidiCapabilityInquiryMessageType const originalType)
    {
        std::vector<MidiCapabilityInquiryMessage> matching{};

        for (auto const& nak : MessagesOfType(responder, MidiCapabilityInquiryMessageType::Nak))
        {
            if (nak.OriginalMessageType() == originalType)
            {
                matching.push_back(nak);
            }
        }

        return matching;
    }

    bool InvalidateMuidArrivedFor(MidiCapabilityInquiryTestResponder const& responder, uint32_t const target)
    {
        for (auto const& message : MessagesOfType(responder, MidiCapabilityInquiryMessageType::InvalidateMuid))
        {
            if (ValueOf(message.TargetMuid()) == target)
            {
                return true;
            }
        }

        return false;
    }

    // Holds back every Get, so the session has a request waiting.
    void SilenceGets(MidiCapabilityInquiryTestResponder& responder)
    {
        responder.SetMessageHook([](MidiCapabilityInquiryMessage const& message)
        {
            return message.MessageType() == MidiCapabilityInquiryMessageType::PropertyGetDataInquiry;
        });
    }
}

void MidiCapabilityInquirySessionTests::TestSessionAnswersDiscoveryOnlyWhenAsked()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Answers Discovery");
    auto& responder = rig->Responder;

    VERIFY_IS_FALSE(rig->Session.RespondToDiscovery(), L"off by default");

    auto const identity = Enumeration::MidiDeclaredDeviceIdentity(
        0x00, 0x00, 0x41, 0x0B, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00);

    auto const discovery = MidiCapabilityInquiryMessageBuilder::BuildDiscovery(
        0, MidiGroup((uint8_t)0), responder.Muid(), identity,
        MidiCapabilityInquiryCategories::PropertyExchange, 512, 5);

    responder.Send(discovery);
    Sleep(300);

    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::DiscoveryReply).size(), (size_t)0);

    rig->Session.RespondToDiscovery(true);
    VERIFY_IS_TRUE(rig->Session.RespondToDiscovery());

    responder.Send(discovery);

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        return !MessagesOfType(responder, MidiCapabilityInquiryMessageType::DiscoveryReply).empty();
    }, 2000), L"the session answers");

    auto const reply = MessagesOfType(responder, MidiCapabilityInquiryMessageType::DiscoveryReply)[0];
    auto const data = BytesOf(reply.Data());

    VERIFY_ARE_EQUAL(ValueOf(reply.SourceMuid()), ValueOf(rig->Session.SourceMuid()));
    VERIFY_ARE_EQUAL(ValueOf(reply.DestinationMuid()), ValueOf(responder.Muid()));
    VERIFY_IS_TRUE(data.size() > 30);
    VERIFY_ARE_EQUAL(data[29], (uint8_t)5, L"the reply echoes the output path");
    VERIFY_ARE_EQUAL(data[24], static_cast<uint8_t>(rig->Session.SupportedCategories()), L"the session's declared categories");
    VERIFY_ARE_EQUAL(data[30], (uint8_t)0x7F, L"a session is not a function block");
}

void MidiCapabilityInquirySessionTests::TestSessionNaksUnansweredInquiries()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Fallback Nak");
    auto& responder = rig->Responder;

    auto const self = ValueOf(rig->Session.SourceMuid());
    auto const device = ValueOf(responder.Muid());

    // Profile Inquiry, which a session never answers.
    auto const inquiry = RawCiHeader(0x20, 0x02, device, self);

    VERIFY_IS_FALSE(rig->Session.NakUnansweredInquiries(), L"off by default");

    responder.SendRawSystemExclusive(inquiry);
    Sleep(300);
    VERIFY_ARE_EQUAL(NaksAbout(responder, MidiCapabilityInquiryMessageType::ProfileInquiry).size(), (size_t)0);

    rig->Session.NakUnansweredInquiries(true);

    std::atomic<uint32_t> raised{ 0 };
    std::atomic<bool> claim{ true };

    auto const token = rig->Session.UnansweredInquiryReceived([&](auto&&, MidiUnansweredInquiryReceivedEventArgs const& args)
    {
        if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::ProfileInquiry)
        {
            raised++;
            args.Handled(claim.load());
        }
    });

    // The app claims it, so no NAK.
    responder.SendRawSystemExclusive(inquiry);
    VERIFY_IS_TRUE(WaitUntil([&]() { return raised.load() >= 1; }, 2000), L"the app is asked first");
    Sleep(300);
    VERIFY_ARE_EQUAL(NaksAbout(responder, MidiCapabilityInquiryMessageType::ProfileInquiry).size(), (size_t)0);

    // The app doesn't claim it, so one NAK 01.
    claim = false;
    responder.SendRawSystemExclusive(inquiry);

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        return !NaksAbout(responder, MidiCapabilityInquiryMessageType::ProfileInquiry).empty();
    }, 2000), L"the session NAKs what nobody claimed");

    auto const nak = NaksAbout(responder, MidiCapabilityInquiryMessageType::ProfileInquiry)[0];
    VERIFY_ARE_EQUAL(nak.StatusCode(), (uint8_t)0x01);
    VERIFY_ARE_EQUAL(ValueOf(nak.DestinationMuid()), device);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)2);

    // A broadcast inquiry, and a NAK about nothing the session sent, are never answered.
    responder.SendRawSystemExclusive(RawCiHeader(0x20, 0x02, device, RawBroadcastMuid));
    responder.SendAcknowledgment(true, rig->Session.SourceMuid(), MidiCapabilityInquiryMessageType::ProfileInquiry, 0x01, 0, { 0, 0, 0, 0, 0 });
    Sleep(400);

    VERIFY_ARE_EQUAL(MessagesOfType(responder, MidiCapabilityInquiryMessageType::Nak).size(), (size_t)1);
    VERIFY_ARE_EQUAL(raised.load(), (uint32_t)2);

    rig->Session.UnansweredInquiryReceived(token);
}

void MidiCapabilityInquirySessionTests::TestSessionNaksReservedVersionBits()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Reserved Version");
    auto& responder = rig->Responder;

    // Bit 4 of the version byte is reserved.
    responder.SendRawSystemExclusive(RawCiHeader(0x20, 0x12, ValueOf(responder.Muid()), ValueOf(rig->Session.SourceMuid())));

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        return !NaksAbout(responder, MidiCapabilityInquiryMessageType::ProfileInquiry).empty();
    }, 2000), L"the session NAKs a version it can't read");

    auto const nak = NaksAbout(responder, MidiCapabilityInquiryMessageType::ProfileInquiry)[0];
    VERIFY_ARE_EQUAL(nak.StatusCode(), (uint8_t)0x02);
    VERIFY_ARE_EQUAL(nak.SourceVersion(), (uint8_t)0x02, L"in the session's own format");
}

void MidiCapabilityInquirySessionTests::TestSessionTakesANewMuidWhenInvalidated()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Invalidated");
    auto& responder = rig->Responder;

    auto const subscription = rig->Session.SubscribeAsync(rig->Found.Muid(), L"ChannelList", L"").get();
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);

    std::atomic<bool> ended{ false };
    auto const updateToken = rig->Session.PropertySubscriptionUpdated([&](auto&&, MidiPropertySubscriptionUpdatedEventArgs const& args)
    {
        if (args.IsSubscriptionEnded())
        {
            ended = true;
        }
    });

    MuidEvents events{};
    auto const muidToken = rig->Session.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { events.Add(args); });

    SilenceGets(responder);
    rig->Session.ResponseTimeoutMilliseconds(5000);

    auto pending = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo"));

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        return !MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry).empty();
    }, 2000));

    auto const old = ValueOf(rig->Session.SourceMuid());

    responder.Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
        0, MidiGroup((uint8_t)0), responder.Muid(), rig->Session.SourceMuid()));

    auto const start = std::chrono::steady_clock::now();
    auto const response = pending.get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Canceled, L"work under the old MUID ends");
    VERIFY_IS_LESS_THAN(MillisecondsSince(start), (int64_t)3000);

    VERIFY_IS_TRUE(WaitUntil([&]() { return !events.Snapshot().empty(); }, 2000));

    auto const record = events.Snapshot()[0];
    auto const current = ValueOf(rig->Session.SourceMuid());

    VERIFY_ARE_EQUAL(record.Invalidated, old);
    VERIFY_IS_TRUE(record.IsLocal);
    VERIFY_ARE_NOT_EQUAL(current, old, L"a new MUID");
    VERIFY_ARE_EQUAL(record.Replacement, current);
    VERIFY_IS_FALSE(record.HasFunctionBlock, L"a session isn't a function block");
    VERIFY_IS_TRUE(WaitUntil([&]() { return ended.load(); }, 2000), L"the subscription ends");

    // The session carries on under its new MUID.
    responder.SetMessageHook(nullptr);
    auto const again = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo")).get();
    VERIFY_ARE_EQUAL((int)again.Status(), (int)MidiCapabilityInquiryStatus::Success);

    rig->Session.MuidInvalidated(muidToken);
    rig->Session.PropertySubscriptionUpdated(updateToken);
}

void MidiCapabilityInquirySessionTests::TestSessionSendInvalidateMuidTakesANewMuid()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Withdraws Muid");
    auto& responder = rig->Responder;

    MuidEvents events{};
    auto const token = rig->Session.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { events.Add(args); });

    auto const old = ValueOf(rig->Session.SourceMuid());

    VERIFY_IS_TRUE(rig->Session.SendInvalidateMuid());

    VERIFY_IS_TRUE(WaitUntil([&]() { return InvalidateMuidArrivedFor(responder, old); }, 2000), L"the old MUID is withdrawn");
    VERIFY_ARE_NOT_EQUAL(ValueOf(rig->Session.SourceMuid()), old);

    VERIFY_IS_TRUE(WaitUntil([&]() { return !events.Snapshot().empty(); }, 2000));
    VERIFY_IS_TRUE(events.Snapshot()[0].IsLocal);
    VERIFY_ARE_EQUAL(events.Snapshot()[0].Replacement, ValueOf(rig->Session.SourceMuid()));

    rig->Session.MuidInvalidated(token);
}

void MidiCapabilityInquirySessionTests::TestSessionPeerInvalidationCancelsItsRequests()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Peer Invalidated");
    auto& responder = rig->Responder;

    MuidEvents events{};
    auto const token = rig->Session.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { events.Add(args); });

    SilenceGets(responder);
    rig->Session.ResponseTimeoutMilliseconds(5000);

    auto pending = rig->Session.GetPropertyDataAsync(rig->Found.Muid(), ResourceHeader(L"DeviceInfo"));

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        return !MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertyGetDataInquiry).empty();
    }, 2000));

    auto const session = ValueOf(rig->Session.SourceMuid());

    responder.SendInvalidateMuid();

    VERIFY_ARE_EQUAL((int)pending.get().Status(), (int)MidiCapabilityInquiryStatus::Canceled);

    VERIFY_IS_TRUE(WaitUntil([&]() { return !events.Snapshot().empty(); }, 2000), L"the app is told");

    auto const record = events.Snapshot()[0];

    VERIFY_ARE_EQUAL(record.Invalidated, ValueOf(responder.Muid()));
    VERIFY_IS_FALSE(record.IsLocal);
    VERIFY_ARE_EQUAL(record.Replacement, (uint32_t)0, L"nobody knows the device's next MUID");
    VERIFY_IS_TRUE(record.HasFunctionBlock, L"the device's reply named its block");
    VERIFY_ARE_EQUAL(record.FunctionBlock, (uint8_t)0);
    VERIFY_ARE_EQUAL(ValueOf(rig->Session.SourceMuid()), session, L"the session keeps its own MUID");

    rig->Session.MuidInvalidated(token);
}

void MidiCapabilityInquirySessionTests::TestSessionInvalidatesDuplicateDiscoveryReplies()
{
    if (!GapClosureEnabled()) return;

    auto const pair = CreateLoopbackPair(L"TAEF CI Session Duplicate Muid");

    MidiCapabilityInquiryTestResponder responder{};

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::Discovery)
        {
            return false;
        }

        // Two devices that picked the same MUID, with different identities.
        for (uint8_t model = 1; model <= 2; model++)
        {
            responder.Send(MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
                0, MidiGroup((uint8_t)0), responder.Muid(), message.SourceMuid(),
                Enumeration::MidiDeclaredDeviceIdentity(0x00, 0x00, 0x41, 0x0B, 0x00, model, 0x00, 0x01, 0x00, 0x00, 0x00),
                MidiCapabilityInquiryCategories::PropertyExchange, 512, message.OutputPathId(), 0));
        }

        return true;
    });

    responder.Start(pair->Device, 0x0123456);

    pair->Initiator.Open();
    pair->Device.Open();

    auto session = MidiCapabilityInquirySession::Create(pair->Initiator);
    session.ResponseTimeoutMilliseconds(500);

    MuidEvents events{};
    auto const token = session.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { events.Add(args); });

    auto const found = session.DiscoverAsync().get();

    VERIFY_ARE_EQUAL(found.Size(), (uint32_t)0, L"neither device is kept");
    VERIFY_IS_TRUE(WaitUntil([&]() { return InvalidateMuidArrivedFor(responder, 0x0123456); }, 2000), L"both are told to take new MUIDs");

    VERIFY_IS_TRUE(WaitUntil([&]() { return !events.Snapshot().empty(); }, 2000));
    VERIFY_ARE_EQUAL(events.Snapshot()[0].Invalidated, (uint32_t)0x0123456);
    VERIFY_IS_FALSE(events.Snapshot()[0].IsLocal);

    session.MuidInvalidated(token);
    session.Close();
    responder.Stop();
}

void MidiCapabilityInquirySessionTests::TestSessionIgnoresItsOwnEchoButNotACollision()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Echo");
    auto& responder = rig->Responder;

    MuidEvents events{};
    auto const token = rig->Session.MuidInvalidated([&](auto&&, MidiMuidInvalidatedEventArgs const& args) { events.Add(args); });

    auto const discoveries = MessagesOfType(responder, MidiCapabilityInquiryMessageType::Discovery);
    VERIFY_IS_FALSE(discoveries.empty());

    auto const sent = BytesOf(discoveries.back().Data());
    auto const old = ValueOf(rig->Session.SourceMuid());

    // A loop in the wiring hands the session its own Discovery back, byte for byte.
    responder.SendRawSystemExclusive(sent);
    Sleep(300);

    VERIFY_ARE_EQUAL(ValueOf(rig->Session.SourceMuid()), old, L"an exact echo isn't a collision");
    VERIFY_ARE_EQUAL(events.Snapshot().size(), (size_t)0);

    // The same MUID with a different identity is another device.
    auto different = sent;
    different[15] = static_cast<uint8_t>((different[15] + 1) & 0x7F);
    responder.SendRawSystemExclusive(different);

    VERIFY_IS_TRUE(WaitUntil([&]() { return ValueOf(rig->Session.SourceMuid()) != old; }, 2000), L"a collision means a new MUID");
    VERIFY_IS_TRUE(WaitUntil([&]() { return InvalidateMuidArrivedFor(responder, old); }, 2000), L"the old MUID is withdrawn");
    VERIFY_IS_TRUE(WaitUntil([&]() { return !events.Snapshot().empty(); }, 2000));
    VERIFY_IS_TRUE(events.Snapshot()[0].IsLocal);
    VERIFY_ARE_EQUAL(events.Snapshot()[0].Invalidated, old);

    rig->Session.MuidInvalidated(token);
}

void MidiCapabilityInquirySessionTests::TestSessionGetsEndpointProductInstanceId()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Product Instance Id");
    auto& responder = rig->Responder;

    // 0 answers, 1 NAKs, 2 answers with an id that isn't printable, 3 says nothing.
    std::atomic<int> mode{ 0 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::EndpointInquiry)
        {
            return false;
        }

        auto const source = message.SourceMuid();

        switch (mode.load())
        {
        case 0:
            responder.Send(MidiCapabilityInquiryMessageBuilder::BuildEndpointReply(
                0, MidiGroup((uint8_t)0), responder.Muid(), source, 0,
                winrt::single_threaded_vector<uint8_t>({ 'W', 'O', 'P', 'R', '-', '4', '2' })));
            break;

        case 1:
            responder.SendAcknowledgment(true, source, MidiCapabilityInquiryMessageType::EndpointInquiry, 0x00, 0, { 0, 0, 0, 0, 0 });
            break;

        case 2:
        {
            auto bytes = RawCiHeader(0x73, 0x02, ValueOf(responder.Muid()), ValueOf(source));
            bytes.insert(bytes.end(), { 0x00, 0x03, 0x00, 'A', 0x07, 'B' });
            responder.SendRawSystemExclusive(bytes);
            break;
        }

        default:
            break;
        }

        return true;
    });

    auto const answered = rig->Session.GetEndpointProductInstanceIdAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)answered.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(std::wstring{ answered.ProductInstanceId() }, std::wstring{ L"WOPR-42" });
    VERIFY_ARE_EQUAL(ValueOf(answered.ResponderMuid()), ValueOf(rig->Found.Muid()));

    mode = 1;
    auto const refused = rig->Session.GetEndpointProductInstanceIdAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)refused.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_IS_NOT_NULL(refused.Nak());

    mode = 2;
    auto const invalid = rig->Session.GetEndpointProductInstanceIdAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)invalid.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse);
    VERIFY_IS_TRUE(invalid.ProductInstanceId().empty());

    mode = 3;
    auto const silent = rig->Session.GetEndpointProductInstanceIdAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)silent.Status(), (int)MidiCapabilityInquiryStatus::NoResponse);

    auto const nobody = rig->Session.GetEndpointProductInstanceIdAsync(nullptr).get();
    VERIFY_ARE_EQUAL((int)nobody.Status(), (int)MidiCapabilityInquiryStatus::Failed);
}

void MidiCapabilityInquirySessionTests::TestSessionDropsTransfersLargerThanDeclared()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Session Bounded Transfer");
    auto& responder = rig->Responder;

    auto const declared = rig->Session.ReceivableMaximumSystemExclusiveSize();
    VERIFY_IS_LESS_THAN(declared, (uint32_t)1000);

    std::mutex lock{};
    std::vector<uint32_t> lengths{};

    auto const token = rig->Session.MessageReceived([&](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
    {
        if (args.Message().MessageType() == MidiCapabilityInquiryMessageType::ProfileSpecificData)
        {
            std::lock_guard<std::mutex> guard(lock);
            lengths.push_back(args.Message().Data().Size());
        }
    });

    // Profile Specific Data carries any amount of data, which makes it an easy way to send a
    // large message the session would otherwise accept.
    auto const profileData = [&](uint32_t const dataLength)
    {
        auto bytes = RawCiHeader(0x2F, 0x02, ValueOf(responder.Muid()), ValueOf(rig->Session.SourceMuid()));
        bytes.insert(bytes.end(), { 0x7E, 0x01, 0x02, 0x03, 0x04 });
        AppendRawMuid(bytes, dataLength);
        bytes.insert(bytes.end(), dataLength, (uint8_t)0x11);
        return bytes;
    };

    responder.SendRawSystemExclusive(profileData(1000));
    responder.SendRawSystemExclusive(profileData(10));

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        std::lock_guard<std::mutex> guard(lock);
        return !lengths.empty();
    }, 2000), L"the small one arrives");

    Sleep(300);
    rig->Session.MessageReceived(token);

    std::lock_guard<std::mutex> guard(lock);
    VERIFY_ARE_EQUAL(lengths.size(), (size_t)1, L"the large one is dropped");
    VERIFY_IS_LESS_THAN(lengths[0], declared);
}

void MidiCapabilityInquirySessionTests::TestOutOfOrderUpdateIsRejected()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Out Of Order Update");
    auto& responder = rig->Responder;

    auto const subscription = rig->Session.SubscribeAsync(rig->Found.Muid(), L"ChannelList", L"").get();
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);

    std::atomic<uint32_t> updates{ 0 };
    auto const token = rig->Session.PropertySubscriptionUpdated([&](auto&&, auto&&) { updates++; });

    auto const header = "{\"command\":\"full\",\"subscribeId\":\"" + winrt::to_string(subscription.SubscribeId()) + "\"}";

    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 7, header, 3, 1, "[1,");
    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 7, "", 3, 3, "3]");

    VERIFY_IS_TRUE(WaitUntil([&]()
    {
        for (auto const& nak : MessagesOfType(responder, MidiCapabilityInquiryMessageType::Nak))
        {
            if (nak.StatusCode() == 0x21 &&
                nak.OriginalMessageType() == MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry)
            {
                return true;
            }
        }

        return false;
    }, 2000), L"the session sends NAK 0x21");

    Sleep(100);
    VERIFY_ARE_EQUAL(updates.load(), (uint32_t)0);

    rig->Session.PropertySubscriptionUpdated(token);
}

// ---------------------------------------------------------------- profiles

namespace
{
    std::vector<uint8_t> RawProfileHeader(
        uint8_t const deviceId,
        uint8_t const messageType,
        uint32_t const source,
        uint32_t const destination)
    {
        std::vector<uint8_t> bytes{ 0x7E, deviceId, 0x0D, messageType, 0x02 };

        AppendRawMuid(bytes, source);
        AppendRawMuid(bytes, destination);

        return bytes;
    }

    void AppendProfileList(std::vector<uint8_t>& bytes, std::vector<std::vector<uint8_t>> const& ids)
    {
        bytes.push_back(static_cast<uint8_t>(ids.size() & 0x7F));
        bytes.push_back(static_cast<uint8_t>((ids.size() >> 7) & 0x7F));

        for (auto const& id : ids)
        {
            bytes.insert(bytes.end(), id.begin(), id.end());
        }
    }

    std::vector<uint8_t> RawProfileInquiryReply(
        uint8_t const deviceId,
        uint32_t const source,
        uint32_t const destination,
        std::vector<std::vector<uint8_t>> const& enabled,
        std::vector<std::vector<uint8_t>> const& disabled)
    {
        auto bytes = RawProfileHeader(deviceId, 0x21, source, destination);

        AppendProfileList(bytes, enabled);
        AppendProfileList(bytes, disabled);

        return bytes;
    }

    std::vector<uint8_t> RawProfileReport(
        uint8_t const messageType,
        uint8_t const deviceId,
        uint32_t const source,
        std::vector<uint8_t> const& id,
        uint16_t const channelCount)
    {
        auto bytes = RawProfileHeader(deviceId, messageType, source, RawBroadcastMuid);

        bytes.insert(bytes.end(), id.begin(), id.end());
        bytes.push_back(static_cast<uint8_t>(channelCount & 0x7F));
        bytes.push_back(static_cast<uint8_t>((channelCount >> 7) & 0x7F));

        return bytes;
    }

    std::vector<uint8_t> RawProfileDetailsReply(
        uint8_t const deviceId,
        uint32_t const source,
        uint32_t const destination,
        std::vector<uint8_t> const& id,
        uint8_t const target,
        std::vector<uint8_t> const& data)
    {
        auto bytes = RawProfileHeader(deviceId, 0x29, source, destination);

        bytes.insert(bytes.end(), id.begin(), id.end());
        bytes.push_back(target);
        bytes.push_back(static_cast<uint8_t>(data.size() & 0x7F));
        bytes.push_back(static_cast<uint8_t>((data.size() >> 7) & 0x7F));
        bytes.insert(bytes.end(), data.begin(), data.end());

        return bytes;
    }

    std::vector<uint8_t> const SessionDefaultCc{ 0x7E, 0x21, 0x00, 0x01, 0x01 };
    std::vector<uint8_t> const SessionDefaultCcHighest{ 0x7E, 0x21, 0x00, 0x01, 0x7F };

    MidiProfileId SessionProfileIdOf(std::vector<uint8_t> const& bytes)
    {
        return MidiProfileId(bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);
    }

    std::vector<uint8_t> SessionIdBytesOf(MidiProfileId const& id)
    {
        if (id == nullptr)
        {
            return {};
        }

        return { id.IdByte1(), id.IdByte2(), id.IdByte3(), id.IdByte4(), id.IdByte5() };
    }
}

void MidiCapabilityInquirySessionTests::TestSessionGetProfilesIgnoresNakForAnotherMessage()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Profile Nak Other Message");
    auto& responder = rig->Responder;

    responder.SetProfiles({ SessionProfileIdOf(SessionDefaultCc) }, {});
    rig->Session.ResponseTimeoutMilliseconds(1500);

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() == MidiCapabilityInquiryMessageType::ProfileInquiry)
        {
            // About a property exchange message, so it isn't an answer to this inquiry. The real
            // reply follows.
            responder.SendAcknowledgment(true, message.SourceMuid(), MidiCapabilityInquiryMessageType::PropertyGetDataInquiry, 0x00, 0, {});
        }

        return false;
    });

    auto const response = rig->Session.GetProfilesAsync(rig->Found.Muid(), 0x7F).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(response.EnabledProfiles().Size(), (uint32_t)1);
    VERIFY_IS_NOT_NULL(response.Group(), L"the reply says which group it arrived on");
    VERIFY_ARE_EQUAL(response.Group().Index(), (uint8_t)0);
}

void MidiCapabilityInquirySessionTests::TestSessionGetAllProfilesNeedsTheBlockReply()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI All Profiles");
    auto& responder = rig->Responder;
    auto const self = ValueOf(responder.Muid());

    rig->Session.ResponseTimeoutMilliseconds(500);

    std::atomic<int> mode{ 0 };
    std::atomic<bool> blockReplySent{ false };
    std::atomic<int> directSawBlockDone{ -1 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::ProfileInquiry)
        {
            return false;
        }

        auto const source = ValueOf(message.SourceMuid());

        if (message.DeviceId() != 0x7F)
        {
            directSawBlockDone = blockReplySent.load() ? 1 : 0;
            responder.SendRawSystemExclusive(RawProfileInquiryReply(message.DeviceId(), self, source, { SessionDefaultCc }, {}), 0);
            return true;
        }

        switch (mode.load())
        {
        case 0:
            // A channel, then the block a little later.
            responder.SendRawSystemExclusive(RawProfileInquiryReply(0x00, self, source, { SessionDefaultCc }, {}), 0);
            responder.Defer(300, [&responder, self, source, &blockReplySent]()
            {
                responder.SendRawSystemExclusive(RawProfileInquiryReply(0x7F, self, source, {}, {}), 0);
                blockReplySent = true;
            });
            break;

        case 1:
            // The block never answers.
            responder.SendRawSystemExclusive(RawProfileInquiryReply(0x00, self, source, { SessionDefaultCc }, {}), 0);
            break;

        case 2:
            break;

        case 3:
            responder.SendAcknowledgment(true, message.SourceMuid(), MidiCapabilityInquiryMessageType::ProfileInquiry, 0x00, 0, {});
            break;
        }

        return true;
    });

    auto pending = rig->Session.GetAllProfilesAsync(rig->Found.Muid());

    // A direct inquiry waits until the whole block has answered.
    Sleep(50);
    auto const direct = rig->Session.GetProfilesAsync(rig->Found.Muid(), 0x00).get();
    auto const all = pending.get();

    VERIFY_ARE_EQUAL((int)all.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(ValueOf(all.ResponderMuid()), self);
    VERIFY_ARE_EQUAL(all.Replies().Size(), (uint32_t)2);
    VERIFY_ARE_EQUAL(all.Replies().GetAt(0).DeviceId(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(all.Replies().GetAt(0).EnabledProfiles().Size(), (uint32_t)1);
    VERIFY_ARE_EQUAL(all.Replies().GetAt(0).Group().Index(), (uint8_t)0);
    VERIFY_ARE_EQUAL(all.Replies().GetAt(1).DeviceId(), (uint8_t)0x7F);

    VERIFY_ARE_EQUAL((int)direct.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_ARE_EQUAL(directSawBlockDone.load(), 1, L"the direct inquiry was sent after the block's last reply");

    mode = 1;
    auto response = rig->Session.GetAllProfilesAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::InvalidResponse, L"no final block reply");
    VERIFY_ARE_EQUAL(response.Replies().Size(), (uint32_t)0, L"an incomplete list isn't published");

    mode = 2;
    response = rig->Session.GetAllProfilesAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NoResponse);

    mode = 3;
    response = rig->Session.GetAllProfilesAsync(rig->Found.Muid()).get();
    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_IS_NOT_NULL(response.Nak());
}

void MidiCapabilityInquirySessionTests::TestSessionProfileChangeWaitsForTheReport()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Profile Change");
    auto& responder = rig->Responder;
    auto const self = ValueOf(responder.Muid());

    rig->Session.ResponseTimeoutMilliseconds(600);

    std::atomic<uint32_t> stateChanges{ 0 };
    auto const token = rig->Session.ProfileStateChanged([&](auto&&, auto&&) { stateChanges++; });

    std::atomic<int> mode{ 0 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        auto const type = message.MessageType();

        if (type != MidiCapabilityInquiryMessageType::SetProfileOn && type != MidiCapabilityInquiryMessageType::SetProfileOff)
        {
            return false;
        }

        auto const deviceId = message.DeviceId();

        switch (mode.load())
        {
        case 0:
            // Another channel's report first, then this one's, at the level the device has.
            responder.SendRawSystemExclusive(RawProfileReport(0x24, static_cast<uint8_t>(deviceId + 1), self, SessionDefaultCc, 1), 0);
            responder.Defer(100, [&responder, self, deviceId]()
            {
                responder.SendRawSystemExclusive(RawProfileReport(0x24, deviceId, self, SessionDefaultCc, 1), 0);
            });
            break;

        case 1:
            // Refused: still on.
            responder.SendRawSystemExclusive(RawProfileReport(0x24, deviceId, self, SessionDefaultCc, 1), 0);
            break;

        case 2:
            responder.SendAcknowledgment(true, message.SourceMuid(), type, 0x04, 0, {});
            break;

        default:
            break;
        }

        return true;
    });

    auto const address = MidiProfileAddress::CreateChannel(0, MidiGroup(static_cast<uint8_t>(0)), MidiChannel(static_cast<uint8_t>(3)));

    auto response = rig->Session.SetProfileOnAsync(rig->Found.Muid(), address, SessionProfileIdOf(SessionDefaultCcHighest), 1).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_TRUE(response.RequestedStateReached());
    VERIFY_IS_NOT_NULL(response.Report());
    VERIFY_ARE_EQUAL(response.Report().DeviceId(), (uint8_t)3);
    VERIFY_IS_TRUE(SessionIdBytesOf(response.Report().ProfileId()) == SessionDefaultCc, L"the actual level");
    VERIFY_ARE_EQUAL(response.Report().ProfileChannelCount(), (uint16_t)1);
    VERIFY_IS_TRUE(response.Address().IsSameAddressAs(address));
    VERIFY_ARE_EQUAL(ValueOf(response.ResponderMuid()), self);

    VERIFY_IS_TRUE(WaitUntil([&]() { return stateChanges.load() >= 2; }, 1000), L"the reports are still raised as events");

    mode = 1;
    response = rig->Session.SetProfileOffAsync(rig->Found.Muid(), address, SessionProfileIdOf(SessionDefaultCc)).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_FALSE(response.RequestedStateReached());
    VERIFY_ARE_EQUAL((int)response.Report().MessageType(), (int)MidiCapabilityInquiryMessageType::ProfileEnabledReport);

    mode = 2;
    response = rig->Session.SetProfileOnAsync(rig->Found.Muid(), address, SessionProfileIdOf(SessionDefaultCc), 1).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NegativeAcknowledgment);
    VERIFY_IS_NULL(response.Report());
    VERIFY_ARE_EQUAL(response.Nak().StatusCode(), (uint8_t)0x04);
    VERIFY_IS_FALSE(response.RequestedStateReached());

    mode = 3;
    response = rig->Session.SetProfileOffAsync(rig->Found.Muid(), address, SessionProfileIdOf(SessionDefaultCc)).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::NoResponse, L"silence isn't a Disabled report");
    VERIFY_IS_NULL(response.Report());

    rig->Session.ProfileStateChanged(token);
}

void MidiCapabilityInquirySessionTests::TestSessionGetsProfileDetails()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Profile Details");
    auto& responder = rig->Responder;
    auto const self = ValueOf(responder.Muid());

    rig->Session.ResponseTimeoutMilliseconds(600);

    std::vector<uint8_t> const otherLevel{ 0x7E, 0x21, 0x00, 0x01, 0x02 };

    responder.SetMessageHook([&](MidiCapabilityInquiryMessage const& message)
    {
        if (message.MessageType() != MidiCapabilityInquiryMessageType::ProfileDetailsInquiry)
        {
            return false;
        }

        auto const source = ValueOf(message.SourceMuid());
        auto const deviceId = message.DeviceId();

        // Another level and another target aren't this answer.
        responder.SendRawSystemExclusive(RawProfileDetailsReply(deviceId, self, source, otherLevel, 0x00, { 0x01, 0x00, 0x01, 0x00 }), 0);
        responder.SendRawSystemExclusive(RawProfileDetailsReply(deviceId, self, source, SessionDefaultCc, 0x01, { 0x05 }), 0);
        responder.SendRawSystemExclusive(RawProfileDetailsReply(deviceId, self, source, SessionDefaultCc, 0x00, { 0x01, 0x00, 0x02, 0x00 }), 0);

        return true;
    });

    auto const address = MidiProfileAddress::CreateChannel(0, MidiGroup(static_cast<uint8_t>(0)), MidiChannel(static_cast<uint8_t>(2)));
    auto const response = rig->Session.GetProfileDetailsAsync(rig->Found.Muid(), address, SessionProfileIdOf(SessionDefaultCc), 0x00).get();

    VERIFY_ARE_EQUAL((int)response.Status(), (int)MidiCapabilityInquiryStatus::Success);
    VERIFY_IS_TRUE(SessionIdBytesOf(response.ProfileId()) == SessionDefaultCc);
    VERIFY_ARE_EQUAL(response.InquiryTarget(), (uint8_t)0x00);
    VERIFY_ARE_EQUAL(response.TargetData().Size(), (uint32_t)4);
    VERIFY_ARE_EQUAL(response.TargetData().GetAt(2), (uint8_t)0x02);
    VERIFY_IS_TRUE(response.Address().IsSameAddressAs(address));
}

void MidiCapabilityInquirySessionTests::TestSessionProfileSpecificDataRespectsSizeLimits()
{
    if (!GapClosureEnabled()) return;

    // A peer that takes more than 512 bytes, so the broadcast limit is the one that applies.
    auto rig = std::make_unique<TransactionRig>();

    rig->Pair = CreateLoopbackPair(L"TAEF CI Profile Specific Data");
    rig->Responder.SetReceivableMaximumSystemExclusiveSize(1024);
    rig->Responder.Start(rig->Pair->Device, 0x0123456);

    rig->Pair->Initiator.Open();
    rig->Pair->Device.Open();

    rig->Session = MidiCapabilityInquirySession::Create(rig->Pair->Initiator);
    rig->Session.ResponseTimeoutMilliseconds(400);
    rig->Found = DiscoverOne(rig->Session, rig->Responder);

    auto const address = MidiProfileAddress::CreateChannel(0, MidiGroup(static_cast<uint8_t>(0)), MidiChannel(static_cast<uint8_t>(0)));
    auto const id = SessionProfileIdOf(SessionDefaultCc);

    // 2 framing bytes, a 13 byte header, the ID and a four byte length.
    uint32_t const overhead{ 2 + 13 + 5 + 4 };

    auto data = [](uint32_t const count, uint8_t const value = 0x11)
    {
        return winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>(count, value));
    };

    auto const broadcast = MidiUniqueId::CreateBroadcast();

    VERIFY_IS_TRUE(rig->Session.SendProfileSpecificData(broadcast, address, id, data(512 - overhead)));
    VERIFY_IS_FALSE(rig->Session.SendProfileSpecificData(broadcast, address, id, data(512 - overhead + 1)));

    VERIFY_IS_TRUE(rig->Session.SendProfileSpecificData(rig->Found.Muid(), address, id, data(1024 - overhead)));
    VERIFY_IS_FALSE(rig->Session.SendProfileSpecificData(rig->Found.Muid(), address, id, data(1024 - overhead + 1)));

    VERIFY_IS_FALSE(rig->Session.SendProfileSpecificData(rig->Found.Muid(), address, id, data(4, 0x80)), L"data is seven bit");

    VERIFY_IS_TRUE(WaitUntil([&]() { return MessagesOfType(rig->Responder, MidiCapabilityInquiryMessageType::ProfileSpecificData).size() >= 2; }, 2000));
    Sleep(200);

    auto const received = MessagesOfType(rig->Responder, MidiCapabilityInquiryMessageType::ProfileSpecificData);
    VERIFY_ARE_EQUAL(received.size(), (size_t)2);
    VERIFY_ARE_EQUAL(received[1].ProfileData().Size(), 1024 - overhead);
}

void MidiCapabilityInquirySessionTests::TestSessionStalledUpdatesAreExpired()
{
    if (!GapClosureEnabled()) return;

    auto const rig = CreateTransactionRig(L"TAEF CI Stalled Updates");
    auto& responder = rig->Responder;

    auto const subscription = rig->Session.SubscribeAsync(rig->Found.Muid(), L"ChannelList", L"").get();
    VERIFY_ARE_EQUAL((int)subscription.Status(), (int)MidiCapabilityInquiryStatus::Success);

    rig->Session.ResponseTimeoutMilliseconds(500);

    std::atomic<uint32_t> updates{ 0 };
    auto const token = rig->Session.PropertySubscriptionUpdated([&](auto&&, auto&&) { updates++; });

    auto const header = "{\"command\":\"full\",\"subscribeId\":\"" + winrt::to_string(subscription.SubscribeId()) + "\"}";

    auto const replyStatus = [&](uint8_t const requestId)
    {
        for (auto const& reply : MessagesOfType(responder, MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply))
        {
            if (reply.RequestId() == requestId && reply.Header() != nullptr)
            {
                return static_cast<int32_t>(reply.Header().GetNamedNumber(L"status", 0));
            }
        }

        return 0;
    };

    // The first chunk of 32 two-chunk updates, and never the second.
    for (uint8_t requestId = 1; requestId <= 32; requestId++)
    {
        responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), requestId, header, 2, 1, "[1,");
    }

    // M2-103-UM Table 38: 343 asks the device to try again later.
    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 33, header, 2, 1, "[1,");
    VERIFY_IS_TRUE(WaitUntil([&]() { return replyStatus(33) == 343; }, 2000), L"a full table answers 343");

    // Once the session has waited its timeout, the stalled updates no longer hold their slots.
    Sleep(800);

    responder.SendPropertyChunk(0x38, rig->Session.SourceMuid(), 40, header, 1, 1, "[]");
    VERIFY_IS_TRUE(WaitUntil([&]() { return updates.load() == 1; }, 2000), L"a new update is collected");
    VERIFY_ARE_NOT_EQUAL(replyStatus(40), 343);

    rig->Session.PropertySubscriptionUpdated(token);
}
