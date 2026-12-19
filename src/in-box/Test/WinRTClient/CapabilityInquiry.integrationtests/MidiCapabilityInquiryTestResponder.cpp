// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"

using namespace winrt::Windows::Devices::Midi2;
using namespace winrt::Windows::Devices::Midi2::CapabilityInquiry;
using namespace winrt::Windows::Devices::Midi2::Enumeration;

namespace json = winrt::Windows::Data::Json;

namespace
{
    winrt::Windows::Foundation::Collections::IVector<uint8_t> ToByteVector(std::string const& text)
    {
        auto bytes = winrt::single_threaded_vector<uint8_t>();

        for (auto const character : text)
        {
            bytes.Append(static_cast<uint8_t>(character));
        }

        return bytes;
    }

    std::string ToNarrowString(winrt::hstring const& text)
    {
        std::string narrow{};

        for (auto const character : std::wstring_view{ text })
        {
            narrow.push_back(static_cast<char>(character));
        }

        return narrow;
    }
}


void MidiCapabilityInquiryTestResponder::Start(
    MidiEndpointConnection const& connection,
    uint32_t muid)
{
    m_connection = connection;
    m_muid = MidiUniqueId(muid);
    m_stopped = false;

    m_token = m_connection.MessageReceived(
        { this, &MidiCapabilityInquiryTestResponder::OnMessageReceived });
}

void MidiCapabilityInquiryTestResponder::Stop()
{
    m_stopped = true;

    if (m_connection != nullptr && m_token.value != 0)
    {
        m_connection.MessageReceived(m_token);
        m_token = {};
    }

    while (m_callbacksInFlight > 0)
    {
        Sleep(1);
    }

    std::vector<std::thread> deferred{};

    {
        std::lock_guard<std::mutex> guard(m_deferredLock);
        deferred.swap(m_deferred);
    }

    for (auto& thread : deferred)
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }

    m_connection = nullptr;
}

void MidiCapabilityInquiryTestResponder::SetMessageHook(MessageHook const& hook)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_messageHook = hook;
}

std::vector<MidiCapabilityInquiryMessage> MidiCapabilityInquiryTestResponder::ReceivedMessages() const
{
    std::lock_guard<std::mutex> guard(m_lock);
    return m_receivedMessages;
}

std::vector<uint8_t> MidiCapabilityInquiryTestResponder::ReceivedGroups() const
{
    std::lock_guard<std::mutex> guard(m_lock);
    return m_receivedGroups;
}

void MidiCapabilityInquiryTestResponder::Defer(uint32_t delayMilliseconds, std::function<void()> const& action)
{
    std::lock_guard<std::mutex> guard(m_deferredLock);

    m_deferred.emplace_back([this, delayMilliseconds, action]()
    {
        Sleep(delayMilliseconds);

        if (!m_stopped)
        {
            action();
        }
    });
}

void MidiCapabilityInquiryTestResponder::SendPropertyChunk(
    uint8_t messageType,
    MidiUniqueId const& destination,
    uint8_t requestId,
    std::string const& headerJson,
    uint16_t chunkCount,
    uint16_t thisChunk,
    std::string const& data,
    uint8_t deviceId,
    uint8_t messageVersion)
{
    SendRawSystemExclusive(PropertyChunkPayload(
        messageType, destination, requestId, headerJson, chunkCount, thisChunk, data, deviceId, messageVersion));
}

std::vector<uint8_t> MidiCapabilityInquiryTestResponder::PropertyChunkPayload(
    uint8_t messageType,
    MidiUniqueId const& destination,
    uint8_t requestId,
    std::string const& headerJson,
    uint16_t chunkCount,
    uint16_t thisChunk,
    std::string const& data,
    uint8_t deviceId,
    uint8_t messageVersion) const
{
    std::vector<uint8_t> payload{ 0x7E, static_cast<uint8_t>(deviceId & 0x7F), 0x0D, messageType, static_cast<uint8_t>(messageVersion & 0x7F) };

    auto const appendMuid = [&payload](uint32_t muid)
    {
        payload.push_back(static_cast<uint8_t>(muid & 0x7F));
        payload.push_back(static_cast<uint8_t>((muid >> 7) & 0x7F));
        payload.push_back(static_cast<uint8_t>((muid >> 14) & 0x7F));
        payload.push_back(static_cast<uint8_t>((muid >> 21) & 0x7F));
    };

    auto const append14 = [&payload](size_t value)
    {
        payload.push_back(static_cast<uint8_t>(value & 0x7F));
        payload.push_back(static_cast<uint8_t>((value >> 7) & 0x7F));
    };

    appendMuid(m_muid == nullptr ? 0 : m_muid.AsCombined28BitValue());
    appendMuid(destination == nullptr ? 0 : destination.AsCombined28BitValue());

    payload.push_back(requestId & 0x7F);

    append14(headerJson.size());
    for (auto const character : headerJson) { payload.push_back(static_cast<uint8_t>(character) & 0x7F); }

    append14(chunkCount);
    append14(thisChunk);

    append14(data.size());
    for (auto const character : data) { payload.push_back(static_cast<uint8_t>(character) & 0x7F); }

    return payload;
}

void MidiCapabilityInquiryTestResponder::SendAcknowledgment(
    bool negative,
    MidiUniqueId const& destination,
    MidiCapabilityInquiryMessageType originalType,
    uint8_t statusCode,
    uint8_t statusData,
    std::vector<uint8_t> const& details)
{
    auto detailBytes = winrt::single_threaded_vector<uint8_t>();

    for (auto const value : details)
    {
        detailBytes.Append(value);
    }

    if (negative)
    {
        Send(MidiCapabilityInquiryMessageBuilder::BuildNak(
            0, MidiGroup((uint8_t)0), 0x7F, m_muid, destination, originalType,
            statusCode, statusData, detailBytes, L""));
    }
    else
    {
        Send(MidiCapabilityInquiryMessageBuilder::BuildAck(
            0, MidiGroup((uint8_t)0), 0x7F, m_muid, destination, originalType,
            statusCode, statusData, detailBytes, L""));
    }
}

void MidiCapabilityInquiryTestResponder::SetResource(std::string const& resource, std::string const& body)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_resources[resource] = body;
}

void MidiCapabilityInquiryTestResponder::SetReplyHeader(std::string const& headerJson)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_replyHeader = headerJson;
}

std::vector<std::wstring> MidiCapabilityInquiryTestResponder::SubscriptionHeaderTexts() const
{
    std::lock_guard<std::mutex> guard(m_lock);
    return m_subscriptionHeaderTexts;
}

void MidiCapabilityInquiryTestResponder::SetPagedEntries(std::vector<std::string> const& entries)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_pagedEntries = entries;
}

void MidiCapabilityInquiryTestResponder::SetProfiles(
    std::vector<MidiProfileId> const& enabled,
    std::vector<MidiProfileId> const& disabled)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_enabledProfiles = enabled;
    m_disabledProfiles = disabled;
}

std::vector<MidiCapabilityInquiryMessageType> MidiCapabilityInquiryTestResponder::MessageLog() const
{
    std::lock_guard<std::mutex> guard(m_lock);
    return m_messageLog;
}

void MidiCapabilityInquiryTestResponder::Send(
    winrt::Windows::Foundation::Collections::IVector<MidiMessage64> const& messages)
{
    if (m_connection == nullptr || messages == nullptr)
    {
        return;
    }

    auto packets = winrt::single_threaded_vector<IMidiUniversalPacket>();

    for (auto const& message : messages)
    {
        packets.Append(message);
    }

    m_connection.SendMultipleMessagesPacketList(packets);
}

void MidiCapabilityInquiryTestResponder::SendRawSystemExclusive(std::vector<uint8_t> const& payload, uint8_t group)
{
    if (m_connection == nullptr || payload.empty())
    {
        return;
    }

    SendPackets(PackSystemExclusive(payload, group));
}

std::vector<MidiMessage64> MidiCapabilityInquiryTestResponder::PackSystemExclusive(
    std::vector<uint8_t> const& payload,
    uint8_t group)
{
    std::vector<MidiMessage64> packets{};

    for (size_t offset = 0; offset < payload.size(); offset += 6)
    {
        auto const count = static_cast<uint8_t>((std::min)(size_t{ 6 }, payload.size() - offset));

        const bool isFirst = (offset == 0);
        const bool isLast = (offset + count >= payload.size());
        const uint8_t status = (isFirst && isLast) ? 0 : isFirst ? 1 : isLast ? 3 : 2;

        uint8_t bytes[6]{};

        for (uint8_t i = 0; i < count; i++)
        {
            bytes[i] = payload[offset + i];
        }

        uint32_t const word0 =
            (0x3u << 28) |
            (static_cast<uint32_t>(group & 0x0F) << 24) |
            (static_cast<uint32_t>(status) << 20) |
            (static_cast<uint32_t>(count) << 16) |
            (static_cast<uint32_t>(bytes[0]) << 8) |
            bytes[1];

        uint32_t const word1 =
            (static_cast<uint32_t>(bytes[2]) << 24) |
            (static_cast<uint32_t>(bytes[3]) << 16) |
            (static_cast<uint32_t>(bytes[4]) << 8) |
            bytes[5];

        packets.push_back(MidiMessage64(0, word0, word1));
    }

    return packets;
}

void MidiCapabilityInquiryTestResponder::SendPackets(std::vector<MidiMessage64> const& packets)
{
    if (m_connection == nullptr || packets.empty())
    {
        return;
    }

    auto list = winrt::single_threaded_vector<IMidiUniversalPacket>();

    for (auto const& packet : packets)
    {
        list.Append(packet);
    }

    m_connection.SendMultipleMessagesPacketList(list);
}

void MidiCapabilityInquiryTestResponder::SendInvalidateMuid()
{
    std::vector<uint8_t> payload{ 0x7E, 0x7F, 0x0D, 0x7E, 0x01 };

    auto const appendMuid = [&payload](uint32_t muid)
    {
        payload.push_back(static_cast<uint8_t>(muid & 0x7F));
        payload.push_back(static_cast<uint8_t>((muid >> 7) & 0x7F));
        payload.push_back(static_cast<uint8_t>((muid >> 14) & 0x7F));
        payload.push_back(static_cast<uint8_t>((muid >> 21) & 0x7F));
    };

    appendMuid(m_muid == nullptr ? 0 : m_muid.AsCombined28BitValue());
    appendMuid(0x0FFFFFFF);
    appendMuid(m_muid == nullptr ? 0 : m_muid.AsCombined28BitValue());

    SendRawSystemExclusive(payload);
}

void MidiCapabilityInquiryTestResponder::OnMessageReceived(
    winrt::Windows::Foundation::IInspectable const& /*sender*/,
    MidiMessageReceivedEventArgs const& args)
{
    m_callbacksInFlight++;
    auto const leave = wil::scope_exit([&]() noexcept { m_callbacksInFlight--; });

    if (m_stopped)
    {
        return;
    }

    uint32_t word0{};
    uint32_t word1{};
    uint32_t word2{};
    uint32_t word3{};

    if (args.FillWords(word0, word1, word2, word3) != 2)
    {
        return;
    }

    if (((word0 >> 28) & 0x0F) != 0x03)
    {
        return;
    }

    auto const status = static_cast<uint8_t>((word0 >> 20) & 0x0F);
    auto const byteCount = static_cast<uint8_t>((word0 >> 16) & 0x0F);

    if (byteCount > 6)
    {
        return;
    }

    const uint8_t bytes[6]
    {
        static_cast<uint8_t>((word0 >> 8) & 0x7F),
        static_cast<uint8_t>(word0 & 0x7F),
        static_cast<uint8_t>((word1 >> 24) & 0x7F),
        static_cast<uint8_t>((word1 >> 16) & 0x7F),
        static_cast<uint8_t>((word1 >> 8) & 0x7F),
        static_cast<uint8_t>(word1 & 0x7F),
    };

    std::vector<uint8_t> completed{};

    {
        std::lock_guard<std::mutex> guard(m_lock);

        if (status == 0x0 || status == 0x1)
        {
            m_incoming.clear();
            m_incomingIsOpen = true;
        }
        else if (!m_incomingIsOpen)
        {
            return;
        }

        for (uint8_t i = 0; i < byteCount; i++)
        {
            m_incoming.push_back(bytes[i]);
        }

        if (status == 0x0 || status == 0x3)
        {
            completed.swap(m_incoming);
            m_incomingIsOpen = false;
        }
    }

    if (completed.empty())
    {
        return;
    }

    auto data = winrt::single_threaded_vector<uint8_t>();

    for (auto const value : completed)
    {
        data.Append(value);
    }

    if (!MidiCapabilityInquiryMessage::IsCapabilityInquiryData(data))
    {
        return;
    }

    auto const message = MidiCapabilityInquiryMessage::FromSystemExclusiveData(data);

    if (message != nullptr && message.IsValid())
    {
        HandleMessage(message, static_cast<uint8_t>((word0 >> 24) & 0x0F));
    }
}

void MidiCapabilityInquiryTestResponder::HandleMessage(MidiCapabilityInquiryMessage const& message, uint8_t const receivedGroup)
{
    // Our own replies come back around the loopback, so anything we sent is ignored here.
    if (message.SourceMuid() != nullptr && m_muid != nullptr &&
        message.SourceMuid().AsCombined28BitValue() == m_muid.AsCombined28BitValue())
    {
        return;
    }

    auto const group = MidiGroup((uint8_t)0);

    MessageHook hook{};

    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_messageLog.push_back(message.MessageType());
        m_receivedMessages.push_back(message);
        m_receivedGroups.push_back(receivedGroup);
        hook = m_messageHook;
    }

    if (hook && hook(message))
    {
        return;
    }

    switch (message.MessageType())
    {
    case MidiCapabilityInquiryMessageType::Discovery:
    {
        // Payload offsets from M2-101-UM: manufacturer at 13, then family, model and revision,
        // which puts the capability categories at 24 and the receivable size right after it.
        auto const data = message.Data();

        if (data != nullptr && data.Size() >= 29)
        {
            m_lastInitiatorCategories = data.GetAt(24);

            m_lastInitiatorReceivableSize =
                static_cast<uint32_t>(data.GetAt(25) & 0x7F) |
                (static_cast<uint32_t>(data.GetAt(26) & 0x7F) << 7) |
                (static_cast<uint32_t>(data.GetAt(27) & 0x7F) << 14) |
                (static_cast<uint32_t>(data.GetAt(28) & 0x7F) << 21);
        }

        if (!m_answerDiscovery)
        {
            return;
        }

        if (m_answerAsVersion11)
        {
            // Built by hand because the builder only produces the current version. Stops after the
            // receivable size: no output path id, no function block number.
            std::vector<uint8_t> payload{ 0x7E, 0x7F, 0x0D, 0x71, 0x01 };

            auto const appendMuid = [&payload](uint32_t muid)
            {
                payload.push_back(static_cast<uint8_t>(muid & 0x7F));
                payload.push_back(static_cast<uint8_t>((muid >> 7) & 0x7F));
                payload.push_back(static_cast<uint8_t>((muid >> 14) & 0x7F));
                payload.push_back(static_cast<uint8_t>((muid >> 21) & 0x7F));
            };

            appendMuid(m_muid == nullptr ? 0 : m_muid.AsCombined28BitValue());
            appendMuid(message.SourceMuid() == nullptr ? 0 : message.SourceMuid().AsCombined28BitValue());

            payload.insert(payload.end(), { 0x42, 0x00, 0x00 });    // manufacturer
            payload.insert(payload.end(), { 0x5B, 0x01 });          // family
            payload.insert(payload.end(), { 0x05, 0x00 });          // model
            payload.insert(payload.end(), { 0x01, 0x00, 0x00, 0x00 });

            payload.push_back(0x08);                                // property exchange only

            appendMuid(m_maximumSystemExclusiveSize);

            VERIFY_ARE_EQUAL(payload.size(), (size_t)29);

            SendRawSystemExclusive(payload);

            break;
        }

        auto const identity = MidiDeclaredDeviceIdentity(
            0x00, 0x00, 0x41,
            0x0B, 0x00,
            0x01, 0x00,
            0x01, 0x00, 0x00, 0x00);

        Send(MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
            0,
            group,
            m_muid,
            message.SourceMuid(),
            identity,
            MidiCapabilityInquiryCategories::PropertyExchange |
                MidiCapabilityInquiryCategories::ProfileConfiguration,
            m_maximumSystemExclusiveSize,
            message.OutputPathId(),
            0));

        break;
    }

    case MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry:
        // A 1.1 device reads a fixed fourteen bytes and drops anything longer, which is what a
        // real one was measured doing. Being strict here is the only way a test can tell that we
        // addressed it in its own version.
        if (m_answerAsVersion11 &&
            message.Data() != nullptr && message.Data().Size() != 14)
        {
            return;
        }

        if (m_capabilitiesReplyDelay > 0)
        {
            auto const source = message.SourceMuid();
            auto const version = message.SourceVersion();

            Defer(m_capabilitiesReplyDelay, [this, group, source, version]()
            {
                Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesReply(
                    0, group, m_muid, source, m_simultaneousRequests, version));
            });

            break;
        }

        Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesReply(
            0, group, m_muid, message.SourceMuid(), m_simultaneousRequests, message.SourceVersion()));
        break;

    case MidiCapabilityInquiryMessageType::PropertyGetDataInquiry:
        m_requestCount++;
        HandlePropertyGet(message);
        break;

    case MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry:
        HandleSubscription(message);
        break;

    case MidiCapabilityInquiryMessageType::ProfileInquiry:
    {
        std::lock_guard<std::mutex> guard(m_lock);

        auto enabled = winrt::single_threaded_vector<MidiProfileId>();
        auto disabled = winrt::single_threaded_vector<MidiProfileId>();

        for (auto const& profileId : m_enabledProfiles) { enabled.Append(profileId); }
        for (auto const& profileId : m_disabledProfiles) { disabled.Append(profileId); }

        Send(MidiCapabilityInquiryMessageBuilder::BuildProfileInquiryReply(
            0, group, message.DeviceId(), m_muid, message.SourceMuid(), enabled, disabled));

        break;
    }

    default:
        break;
    }
}

void MidiCapabilityInquiryTestResponder::HandleSubscription(MidiCapabilityInquiryMessage const& message)
{
    if (m_answerNothing)
    {
        return;
    }

    auto const group = MidiGroup((uint8_t)0);
    auto const header = message.Header();

    std::string command{};
    std::string resourceName{};
    std::string subscribeId{};

    if (header != nullptr)
    {
        command = ToNarrowString(header.GetNamedString(L"command", L""));
        resourceName = ToNarrowString(header.GetNamedString(L"resource", L""));
        subscribeId = ToNarrowString(header.GetNamedString(L"subscribeId", L""));
    }

    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_subscriptionHeaderTexts.emplace_back(message.HeaderText().c_str());
    }

    int32_t status{ 400 };
    std::string assigned{};

    if (command == "start")
    {
        if (!m_acceptSubscriptions)
        {
            status = 405;
        }
        else
        {
            std::lock_guard<std::mutex> guard(m_lock);

            assigned = "s" + std::to_string(m_nextSubscribeId++);

            TestSubscription added{};
            added.InitiatorMuid = message.SourceMuid();
            added.Resource = resourceName;

            m_subscriptions[assigned] = added;

            status = 200;
        }
    }
    else if (command == "end")
    {
        std::lock_guard<std::mutex> guard(m_lock);

        m_subscriptions.erase(subscribeId);

        status = 200;
    }

    json::JsonObject replyHeader{};

    replyHeader.SetNamedValue(L"status", json::JsonValue::CreateNumberValue(status));

    if (!assigned.empty())
    {
        replyHeader.SetNamedValue(
            L"subscribeId", json::JsonValue::CreateStringValue(winrt::to_hstring(assigned)));
    }

    Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
        0,
        group,
        MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply,
        m_muid,
        message.SourceMuid(),
        message.RequestId(),
        replyHeader,
        nullptr,
        m_maximumSystemExclusiveSize));
}

uint32_t MidiCapabilityInquiryTestResponder::NotifyResourceChanged(std::string const& resource)
{
    auto const group = MidiGroup((uint8_t)0);

    std::vector<std::pair<std::string, TestSubscription>> targets{};
    std::string body{ "[]" };

    {
        std::lock_guard<std::mutex> guard(m_lock);

        for (auto const& entry : m_subscriptions)
        {
            if (entry.second.Resource == resource)
            {
                targets.emplace_back(entry.first, entry.second);
            }
        }

        auto const found = m_resources.find(resource);

        if (found != m_resources.end())
        {
            body = found->second;
        }
    }

    for (auto const& target : targets)
    {
        json::JsonObject header{};

        header.SetNamedValue(
            L"subscribeId", json::JsonValue::CreateStringValue(winrt::to_hstring(target.first)));
        header.SetNamedValue(L"command", json::JsonValue::CreateStringValue(L"full"));

        auto data = winrt::single_threaded_vector<uint8_t>();

        for (auto const character : body)
        {
            data.Append(static_cast<uint8_t>(character));
        }

        Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
            0,
            group,
            MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
            m_muid,
            target.second.InitiatorMuid,
            m_nextRequestId++,
            header,
            data,
            m_maximumSystemExclusiveSize));
    }

    return static_cast<uint32_t>(targets.size());
}

uint32_t MidiCapabilityInquiryTestResponder::EndAllSubscriptions()
{
    auto const group = MidiGroup((uint8_t)0);

    std::map<std::string, TestSubscription> held{};

    {
        std::lock_guard<std::mutex> guard(m_lock);
        held.swap(m_subscriptions);
    }

    for (auto const& entry : held)
    {
        json::JsonObject header{};

        header.SetNamedValue(
            L"subscribeId", json::JsonValue::CreateStringValue(winrt::to_hstring(entry.first)));
        header.SetNamedValue(L"command", json::JsonValue::CreateStringValue(L"end"));

        Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
            0,
            group,
            MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
            m_muid,
            entry.second.InitiatorMuid,
            m_nextRequestId++,
            header,
            nullptr,
            m_maximumSystemExclusiveSize));
    }

    return static_cast<uint32_t>(held.size());
}

uint32_t MidiCapabilityInquiryTestResponder::SubscriptionCount() const
{
    std::lock_guard<std::mutex> guard(m_lock);

    return static_cast<uint32_t>(m_subscriptions.size());
}

void MidiCapabilityInquiryTestResponder::HandlePropertyGet(MidiCapabilityInquiryMessage const& message)
{
    if (m_answerNothing)
    {
        return;
    }

    auto const group = MidiGroup((uint8_t)0);

    if (m_answerWithNak)
    {
        auto details = winrt::single_threaded_vector<uint8_t>();

        details.Append(message.RequestId());
        details.Append(1);

        Send(MidiCapabilityInquiryMessageBuilder::BuildNak(
            0,
            group,
            0x7F,
            m_muid,
            message.SourceMuid(),
            MidiCapabilityInquiryMessageType::PropertyGetDataInquiry,
            0x01,
            0x00,
            details,
            L"Not available"));

        return;
    }

    auto const header = message.Header();

    std::string resourceName{};
    int32_t offset{ -1 };
    int32_t limit{ -1 };

    if (header != nullptr)
    {
        if (header.HasKey(L"resource"))
        {
            resourceName = ToNarrowString(header.GetNamedString(L"resource", L""));
        }

        if (header.HasKey(L"offset"))
        {
            offset = static_cast<int32_t>(header.GetNamedNumber(L"offset", 0));
        }

        if (header.HasKey(L"limit"))
        {
            limit = static_cast<int32_t>(header.GetNamedNumber(L"limit", 0));
        }
    }

    std::string body{};
    int32_t totalCount{ -1 };
    std::string replyHeaderOverride{};

    {
        std::lock_guard<std::mutex> guard(m_lock);

        replyHeaderOverride = m_replyHeader;

        if (!m_pagedEntries.empty() && offset >= 0 && limit > 0)
        {
            // Slice the list the way a device with a long list would.
            totalCount = static_cast<int32_t>(m_pagedEntries.size());

            body = "[";

            for (int32_t i = offset; i < offset + limit && i < totalCount; i++)
            {
                if (i > offset)
                {
                    body += ",";
                }

                body += m_pagedEntries[i];
            }

            body += "]";
        }
        else
        {
            auto const entry = m_resources.find(resourceName);

            body = entry == m_resources.end() ? std::string{ "[]" } : entry->second;
        }
    }

    json::JsonObject replyHeader{};

    replyHeader.SetNamedValue(
        L"status", json::JsonValue::CreateNumberValue(m_resourceStatus.load()));

    if (totalCount >= 0)
    {
        replyHeader.SetNamedValue(
            L"totalCount", json::JsonValue::CreateNumberValue(totalCount));
    }

    if (!replyHeaderOverride.empty())
    {
        replyHeader = json::JsonObject::Parse(winrt::to_hstring(replyHeaderOverride));
    }

    Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
        0,
        group,
        MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply,
        m_muid,
        message.SourceMuid(),
        message.RequestId(),
        replyHeader,
        ToByteVector(body),
        m_maximumSystemExclusiveSize));
}

void MidiCapabilityInquiryTestResponder::SendProfileEnabledReport(
    MidiProfileId const& profileId,
    uint16_t channelCount)
{
    Send(MidiCapabilityInquiryMessageBuilder::BuildProfileEnabledReport(
        0, MidiGroup((uint8_t)0), 0x7F, m_muid, profileId, channelCount));
}
