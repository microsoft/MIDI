// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiCapabilityInquirySession.h"

// Consumed here, so the implementation headers are needed as well as the projections.
#include "MidiUniqueId.h"
#include "MidiProfileId.h"
#include "MidiCapabilityInquiryMessage.h"
#include "MidiCapabilityInquiryMessageBuilder.h"
#include "MidiCapabilityInquiryResponder.h"
#include "MidiCapabilityInquiryMessageReceivedEventArgs.h"
#include "MidiPropertyExchangeResponse.h"
#include "MidiPropertySubscription.h"
#include "MidiPropertySubscriptionUpdatedEventArgs.h"
#include "MidiProfileInquiryResponse.h"
#include "MidiDeclaredDeviceIdentity.h"
#include "MidiGroup.h"
#include "MidiAllProfilesResponse.h"
#include "MidiProfileDetailsResponse.h"
#include "MidiEndpointProductInstanceIdResponse.h"
#include "MidiProfileChangeResponse.h"
#include "MidiProcessInquiryCapabilitiesResponse.h"
#include "MidiMessageReportResponse.h"
#include "MidiMuidInvalidatedEventArgs.h"
#include "MidiUnansweredInquiryReceivedEventArgs.h"

#include "MidiCiMessage.h"
#include "MidiCiPropertyData.h"
#include "MidiCiProfiles.h"

#include "WindowsMidiServicesAppSdkComExtensions.h"
#include "Feature_Servicing_MIDI2CapabilityInquiryWholeMessageSend.h"
#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include "CapabilityInquiry.MidiCapabilityInquirySession.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        // The resource names every device that implements property exchange is expected to know.
        constexpr std::wstring_view ResourceKey{ L"resource" };
        constexpr std::wstring_view ResourceIdKey{ L"resId" };
        constexpr std::wstring_view OffsetKey{ L"offset" };
        constexpr std::wstring_view LimitKey{ L"limit" };
        constexpr std::wstring_view StatusKey{ L"status" };
        constexpr std::wstring_view TotalCountKey{ L"totalCount" };
        constexpr std::wstring_view MutualEncodingKey{ L"mutualEncoding" };
        constexpr std::wstring_view MessageKey{ L"message" };
        constexpr std::wstring_view MediaTypeKey{ L"mediaType" };
        constexpr std::wstring_view CacheTimeKey{ L"cacheTime" };

        constexpr std::wstring_view EncodingAscii{ L"ASCII" };
        constexpr std::wstring_view EncodingMcoded7{ L"Mcoded7" };

        // How many Discovery and Discovery Reply payloads to remember for spotting a reflected copy.
        constexpr size_t RememberedDiscoveryPayloadCount{ 32 };

        // The high bits of a pending request's key, by kind, so kinds never share a key.
        constexpr uint64_t DirectProfileInquiryKeyTag{ 0x8000000000000000ull };
        constexpr uint64_t AllProfilesKeyTag{ 0x2000000000000000ull };
        constexpr uint64_t ProfileChangeKeyTag{ 0x1000000000000000ull };
        constexpr uint64_t ProfileDetailsKeyTag{ 0x0800000000000000ull };

        // Profile Specific Data: the 13 byte header, the profile ID and the four byte length,
        // plus F0 and F7.
        constexpr size_t ProfileSpecificDataOverhead{ 2 + 13 + 5 + 4 };

        // The system exclusive payload a list of seven bit packets carries, for the last message
        // in the list.
        std::vector<uint8_t> PayloadFromPackets(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages)
        {
            std::vector<uint8_t> payload{};

            if (messages == nullptr)
            {
                return payload;
            }

            for (auto const& message : messages)
            {
                auto const word0 = message.Word0();
                auto const word1 = message.Word1();

                auto const status = (word0 >> 20) & 0xF;
                auto const count = (word0 >> 16) & 0xF;

                if (status == 0 || status == 1)
                {
                    payload.clear();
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

                for (uint32_t i = 0; i < count && i < 6; i++)
                {
                    payload.push_back(bytes[i]);
                }
            }

            return payload;
        }
        constexpr std::wstring_view MediaTypeJson{ L"application/json" };

        constexpr std::wstring_view CommandKey{ L"command" };
        constexpr std::wstring_view SubscribeIdKey{ L"subscribeId" };

        constexpr std::wstring_view CommandStart{ L"start" };
        constexpr std::wstring_view CommandEnd{ L"end" };
        constexpr std::wstring_view CommandNotify{ L"notify" };

        constexpr std::wstring_view EndedByKey{ L"endedBy" };
        constexpr std::wstring_view EndedByInitiator{ L"initiator" };
        constexpr std::wstring_view FlowControlKey{ L"flowControl" };

        // M2-103-UM gives a device 3 seconds to answer. The extra half second covers the cable.
        constexpr uint32_t DefaultResponseTimeoutMilliseconds{ 3500 };

        // Requests waiting for a slot with one responder, and subscription transfers arriving at
        // once. Past these, a request fails and a transfer is dropped rather than growing without
        // bound.
        constexpr size_t MaximumWaitingTransactions{ 32 };
        constexpr size_t MaximumIncomingSubscriptionTransfers{ 32 };

        // Keys for requests made by RunPropertyTransaction, apart from every other key in the map.
        constexpr uint64_t TransactionKeyBase{ 0x4000000000000000ull };

        constexpr int32_t ResourceStatusIncomplete{ 342 };
        constexpr int32_t ResourceStatusTooLarge{ 413 };

        // A device chooses its own subscription identifiers, so two devices can hand out the same
        // one. The responder is part of the key to keep those apart.
        std::wstring SubscriptionKey(_In_ uint32_t const muid, _In_ winrt::hstring const& subscribeId)
        {
            return std::to_wstring(muid) + L"/" + std::wstring{ subscribeId };
        }

        constexpr std::wstring_view ResourceDeviceInfo{ L"DeviceInfo" };
        constexpr std::wstring_view ResourceResourceList{ L"ResourceList" };
        constexpr std::wstring_view ResourceChannelList{ L"ChannelList" };
        constexpr std::wstring_view ResourceProgramList{ L"ProgramList" };

        // Large enough that a modest list arrives in one request, small enough that the first page
        // of a workstation sized list comes back quickly.
        constexpr uint32_t DefaultPageSize = 100;

        // A device which keeps answering with entries but never reports a total would otherwise
        // page forever.
        constexpr uint32_t MaximumPages = 2000;

        // The status a device puts in a reply header when it answered the request.
        constexpr int32_t ResourceStatusOk = 200;

        // A coroutine's frame and owned arguments are allocated before its first statement.
        // This call must be synchronous so the caller's references never cross a suspension.
        template<typename Start>
        auto StartOperation(_In_ Start const& start) noexcept -> decltype(start())
        {
            try
            {
                return start();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        template<typename T>
        foundation::Collections::IVectorView<T> EmptySnapshot() noexcept
        {
            try
            {
                return winrt::single_threaded_vector<T>().GetView();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        template<typename Key, typename T>
        foundation::Collections::IVectorView<T> Snapshot(
            _Inout_ std::mutex& lock,
            _In_ std::map<Key, T> const& entries)
        {
            std::vector<T> items;
            {
                std::lock_guard<std::mutex> guard(lock);
                items.reserve(entries.size());
                for (auto const& entry : entries)
                {
                    items.push_back(entry.second);
                }
            }

            return winrt::single_threaded_vector<T>(std::move(items)).GetView();
        }

        ci::MidiPropertyExchangeResponse FailedPropertyResponse() noexcept
        {
            try
            {
                auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                return *failed;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        ci::MidiPropertyExchangeResponse PropertyResponseWithStatus(
            _In_ ci::MidiCapabilityInquiryStatus const status,
            _In_ ci::MidiUniqueId const& responderMuid,
            _In_ uint8_t const requestId) noexcept
        {
            try
            {
                auto response = winrt::make_self<MidiPropertyExchangeResponse>();
                response->InternalSetStatus(status);
                response->InternalSetResponderMuid(responderMuid);
                response->InternalSetRequestId(requestId);
                return *response;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        json::JsonObject MakeResourceHeader(
            _In_ std::wstring_view const resource,
            _In_ winrt::hstring const& resourceId) noexcept
        {
            try
            {
                json::JsonObject header{};

                header.SetNamedValue(
                    winrt::hstring{ ResourceKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ resource }));

                if (!resourceId.empty())
                {
                    header.SetNamedValue(
                        winrt::hstring{ ResourceIdKey },
                        json::JsonValue::CreateStringValue(resourceId));
                }

                return header;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        double SafeGetNamedNumber(
            _In_ json::JsonObject const& object,
            _In_ std::wstring_view const key,
            _In_ double const defaultValue) noexcept
        {
            try
            {
                if (object == nullptr)
                {
                    return defaultValue;
                }

                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return defaultValue;
                }

                auto const value = object.Lookup(name);

                // A device is free to send the wrong type. Treating that as absent keeps one bad
                // key from discarding an otherwise usable reply.
                if (value == nullptr || value.ValueType() != json::JsonValueType::Number)
                {
                    return defaultValue;
                }

                return value.GetNumber();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return defaultValue;
            }
        }

        // True only for a JSON number with no fraction that fits in the range given. Anything
        // else, including a number sent as a string, is treated as absent.
        bool TryGetNamedInteger(
            _In_ json::JsonObject const& object,
            _In_ std::wstring_view const key,
            _In_ double const minimum,
            _In_ double const maximum,
            _Out_ int64_t& value) noexcept
        {
            value = 0;

            try
            {
                if (object == nullptr)
                {
                    return false;
                }

                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return false;
                }

                auto const named = object.Lookup(name);

                if (named == nullptr || named.ValueType() != json::JsonValueType::Number)
                {
                    return false;
                }

                auto const number = named.GetNumber();

                if (!std::isfinite(number) || number < minimum || number > maximum || std::floor(number) != number)
                {
                    return false;
                }

                value = static_cast<int64_t>(number);
                return true;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }

        bool IsPropertyExchangeReply(_In_ ci::MidiCapabilityInquiryMessageType const messageType) noexcept
        {
            return messageType == ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply ||
                messageType == ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply ||
                messageType == ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply;
        }

        // Turns the Property Data into the bytes the media type describes. False when the encoding
        // isn't one this SDK decodes, or the data isn't valid for it.
        bool TryDecodePropertyData(
            _In_ std::wstring_view const encoding,
            _In_ std::vector<uint8_t> const& body,
            _Out_ std::vector<uint8_t>& decoded)
        {
            decoded.clear();

            if (encoding.empty() || encoding == EncodingAscii)
            {
                decoded = body;
                return true;
            }

            if (encoding == EncodingMcoded7)
            {
                decoded.resize(body.size());

                size_t decodedByteCount{ 0 };

                if (!native::DecodeMcoded7(body.data(), body.size(), decoded.data(), decoded.size(), decodedByteCount))
                {
                    decoded.clear();
                    return false;
                }

                decoded.resize(decodedByteCount);
                return true;
            }

            return false;
        }

        bool IsJsonMediaType(_In_ std::wstring_view const mediaType) noexcept
        {
            return native::MediaTypesMatch(mediaType.data(), mediaType.size(), MediaTypeJson.data(), MediaTypeJson.size());
        }

        // Media types ignore case (RFC 6838 section 4.2).
        bool IsTextMediaType(_In_ std::wstring_view const mediaType) noexcept
        {
            constexpr std::wstring_view textPrefix{ L"text/" };

            return IsJsonMediaType(mediaType) ||
                (mediaType.size() >= textPrefix.size() &&
                    native::MediaTypesMatch(mediaType.data(), textPrefix.size(), textPrefix.data(), textPrefix.size()));
        }

        winrt::hstring SafeGetNamedString(
            _In_ json::JsonObject const& object,
            _In_ std::wstring_view const key) noexcept
        {
            try
            {
                if (object == nullptr)
                {
                    return L"";
                }

                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return L"";
                }

                auto const value = object.Lookup(name);

                if (value == nullptr || value.ValueType() != json::JsonValueType::String)
                {
                    return L"";
                }

                return value.GetString();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return L"";
            }
        }

        // True when this packet is the last one of a message: anything that is not System
        // Exclusive 7, or a System Exclusive 7 packet that is complete in itself or an end.
        bool PacketEndsMessage(_In_ uint32_t const word0) noexcept
        {
            constexpr uint8_t SystemExclusive7MessageType{ 0x3 };
            constexpr uint8_t SystemExclusive7Complete{ 0x0 };
            constexpr uint8_t SystemExclusive7End{ 0x3 };

            if (internal::GetUmpMessageTypeFromFirstWord(word0) != SystemExclusive7MessageType)
            {
                return true;
            }

            auto const status = internal::GetStatusFromDataMessage64FirstWord(word0);

            return status == SystemExclusive7Complete || status == SystemExclusive7End;
        }

        // Sends whole messages in single calls. The service delivers each call without splitting
        // it, so another app sending to the same endpoint and group can't land in the middle of
        // a System Exclusive message. Calls break only between messages, unless one message is
        // too long for a single call, or the timestamp changes.
        bool SendWholeMessages(
            _In_ IMidiEndpointConnectionRaw* const raw,
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages)
        {
            constexpr size_t WordsPerPacket{ 2 };

            auto const maxWords = static_cast<size_t>(raw->GetSupportedMaxMidiWordsPerTransmission());

            if (maxWords < WordsPerPacket)
            {
                return false;
            }

            std::vector<uint32_t> words{};
            words.reserve((std::min)(static_cast<size_t>(messages.Size()) * WordsPerPacket, maxWords));

            // Where the message still being added began. Everything before it is whole messages.
            size_t unfinishedMessageStart{ 0 };
            uint64_t batchTimestamp{ 0 };

            auto sendFront = [&](size_t const wordCount) -> bool
            {
                if (FAILED(raw->SendMidiMessagesRaw(batchTimestamp, static_cast<UINT32>(wordCount), words.data())))
                {
                    return false;
                }

                words.erase(words.begin(), words.begin() + wordCount);
                unfinishedMessageStart = unfinishedMessageStart > wordCount ? unfinishedMessageStart - wordCount : 0;

                return true;
            };

            for (auto const& message : messages)
            {
                if (!words.empty() && message.Timestamp() != batchTimestamp)
                {
                    if (!sendFront(words.size()))
                    {
                        return false;
                    }
                }

                if (words.size() + WordsPerPacket > maxWords)
                {
                    // Send the whole messages and keep the unfinished one. When there are none,
                    // the one message is too long for a single call and goes in pieces.
                    if (!sendFront(unfinishedMessageStart > 0 ? unfinishedMessageStart : words.size()))
                    {
                        return false;
                    }
                }

                if (words.empty())
                {
                    batchTimestamp = message.Timestamp();
                }

                auto const word0 = message.Word0();

                words.push_back(word0);
                words.push_back(message.Word1());

                if (PacketEndsMessage(word0))
                {
                    unfinishedMessageStart = words.size();
                }
            }

            if (!words.empty())
            {
                return sendFront(words.size());
            }

            return true;
        }
    }


    _Use_decl_annotations_
    ci::MidiCapabilityInquirySession MidiCapabilityInquirySession::Create(
        midi2::MidiEndpointConnection const& connection) noexcept
    {
        return Create(connection, nullptr);
    }

    _Use_decl_annotations_
    ci::MidiCapabilityInquirySession MidiCapabilityInquirySession::Create(
        midi2::MidiEndpointConnection const& connection,
        midi2enum::MidiDeclaredDeviceIdentity const& identity) noexcept
    {
        try
        {
            if (connection == nullptr)
            {
                return nullptr;
            }

            auto session = winrt::make_self<MidiCapabilityInquirySession>();

            if (!session->InternalInitialize(connection, identity))
            {
                return nullptr;
            }

            return *session;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::InternalInitialize(
        midi2::MidiEndpointConnection const& connection,
        midi2enum::MidiDeclaredDeviceIdentity const& identity) noexcept
    {
        try
        {
            m_connection = connection;
            m_identity = identity;

            // A new identifier every time. The specification requires that one must not survive a
            // restart, so it must not be derived from anything stable about this machine.
            m_sourceMuid = ci::MidiUniqueId::CreateRandom();
            m_sourceMuidValue = m_sourceMuid == nullptr ? 0 : m_sourceMuid.AsCombined28BitValue();

            m_group = midi2::MidiGroup((uint8_t)0);

            // Weak, deliberately. The connection holds the handler and this session holds the
            // connection, so a strong reference here would be a cycle and an application that
            // forgot to close the session would leave it listening forever.
            m_messageReceivedToken = m_connection.MessageReceived(
                { get_weak(), &MidiCapabilityInquirySession::OnMessageReceived });

            m_isOpen = true;

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    void MidiCapabilityInquirySession::Close() noexcept
    {
        if (!m_isOpen.exchange(false))
        {
            return;
        }

        try
        {
            // A device holding a subscription would otherwise keep sending updates to an
            // identifier that is about to go away.
            EndAllSubscriptions();

            // Release the identifier before letting go of the connection, so anything that was
            // talking to this session knows to stop.
            SendInvalidateMuid();

            midi2::MidiEndpointConnection connection{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                connection = m_connection;
                m_connection = nullptr;
            }

            if (connection != nullptr && m_messageReceivedToken.value != 0)
            {
                connection.MessageReceived(m_messageReceivedToken);
                m_messageReceivedToken = {};
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // Anything still waiting has to come back rather than sit out its timeout.
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            std::lock_guard<std::mutex> guard(m_lock);

            for (auto& entry : m_pendingRequests)
            {
                if (!entry.second.IsComplete)
                {
                    entry.second.Outcome = TransactionOutcome::Canceled;
                    entry.second.IsComplete = true;
                }
            }

            m_incomingUpdates.clear();
            m_unclaimedTransfers.clear();
        }
        else
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_pendingRequests.clear();
            m_incomingUpdates.clear();
        }

        m_requestCompleted.notify_all();
    }

    midi2::MidiGroup MidiCapabilityInquirySession::Group() const noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        return m_group;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::Group(midi2::MidiGroup const& value) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);

        if (value != nullptr)
        {
            m_group = value;
        }
    }

    uint32_t MidiCapabilityInquirySession::ResponseTimeoutMilliseconds() const noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return m_responseTimeoutWasSet ? m_responseTimeoutMilliseconds.load() : DefaultResponseTimeoutMilliseconds;
        }
        else
        {
            return m_responseTimeoutMilliseconds;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ResponseTimeoutMilliseconds(uint32_t const value) noexcept
    {
        // A timeout of zero would give a device no chance at all to answer.
        m_responseTimeoutMilliseconds = value == 0 ? 1 : value;

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            m_responseTimeoutWasSet = true;
        }
        else
        {
            // Nothing else to record.
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ReceivableMaximumSystemExclusiveSize(uint32_t const value) noexcept
    {
        // Anything that implements profiles or property exchange has to accept at least the
        // minimum, so a smaller declaration would be claiming it cannot do what it does.
        auto const minimum = MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize();

        m_receivableMaximumSystemExclusiveSize = value < minimum ? minimum : value;
    }

    midi2enum::MidiDeclaredDeviceIdentity MidiCapabilityInquirySession::Identity() const noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        return m_identity;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::Identity(midi2enum::MidiDeclaredDeviceIdentity const& value) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_identity = value;
    }

    foundation::Collections::IVectorView<ci::MidiCapabilityInquiryResponder>
    MidiCapabilityInquirySession::GetResponders() noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return Snapshot(m_lock, m_responders);
            }
            else
            {
                auto responders = winrt::single_threaded_vector<ci::MidiCapabilityInquiryResponder>();

                try
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    for (auto const& entry : m_responders)
                    {
                        responders.Append(entry.second);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                return responders.GetView();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptySnapshot<ci::MidiCapabilityInquiryResponder>();
        }
    }

    _Use_decl_annotations_
    ci::MidiCapabilityInquiryResponder MidiCapabilityInquirySession::GetResponder(
        ci::MidiUniqueId const& muid) noexcept
    {
        try
        {
            if (muid == nullptr)
            {
                return nullptr;
            }

            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = m_responders.find(muid.AsCombined28BitValue());

            return entry == m_responders.end() ? nullptr : entry->second;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    uint8_t MidiCapabilityInquirySession::NextRequestId() noexcept
    {
        // Request ids are seven bit and zero is a legal value, but keeping away from it makes a
        // stray zero in a reply obvious rather than plausible.
        auto value = m_nextRequestId.fetch_add(1) & 0x7F;

        if (value == 0)
        {
            value = m_nextRequestId.fetch_add(1) & 0x7F;
        }

        return static_cast<uint8_t>(value);
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::Send(
        foundation::Collections::IVector<midi2::MidiMessage64> const& messages) noexcept
    {
        try
        {
            midi2::MidiEndpointConnection connection{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_lock);
                connection = m_connection;
            }

            // Deliberately not gated on IsOpen: closing withdraws the identifier, and that message
            // has to go out after the session has already stopped accepting new requests.
            if (connection == nullptr)
            {
                return false;
            }

            if (messages == nullptr || messages.Size() == 0)
            {
                return false;
            }

            if (Feature_Servicing_MIDI2CapabilityInquiryWholeMessageSend::IsEnabled())
            {
                auto const raw = connection.try_as<IMidiEndpointConnectionRaw>();

                if (raw == nullptr)
                {
                    return false;
                }

                return SendWholeMessages(raw.get(), messages);
            }
            else
            {
                auto packets = winrt::single_threaded_vector<midi2::IMidiUniversalPacket>();

                for (auto const& message : messages)
                {
                    packets.Append(message);
                }

                auto const result = connection.SendMultipleMessagesPacketList(packets);

                return midi2::MidiEndpointConnection::SendMessageSucceeded(result);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    uint8_t MidiCapabilityInquirySession::MessageVersionFor(uint32_t const muid) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            auto const responder = m_responders.find(muid);

            if (responder != m_responders.end() && responder->second.MessageVersion() != 0)
            {
                return responder->second.MessageVersion();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return native::MessageVersionCurrent;
    }

    _Use_decl_annotations_
    uint32_t MidiCapabilityInquirySession::MaximumSystemExclusiveSizeFor(uint32_t const muid) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);

        auto const entry = m_responders.find(muid);

        if (entry == m_responders.end())
        {
            return 0;
        }

        return entry->second.ReceivableMaximumSystemExclusiveSize();
    }


    // ---------------------------------------------------------------- receiving

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::OnMessageReceived(
        foundation::IInspectable const& /*sender*/,
        midi2::MidiMessageReceivedEventArgs const& args) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            HandleIncomingPacket(args);
        }
        else
        {
            try
            {
                if (!m_isOpen || args == nullptr)
                {
                    return;
                }

                uint32_t word0{};
                uint32_t word1{};
                uint32_t word2{};
                uint32_t word3{};

                auto const wordCount = args.FillWords(word0, word1, word2, word3);

                // Capability inquiry travels as seven bit system exclusive, which is always two words.
                if (wordCount != 2)
                {
                    return;
                }

                if (((word0 >> 28) & 0x0F) != 0x03)
                {
                    return;
                }

                auto const group = midi2::MidiGroup(static_cast<uint8_t>((word0 >> 24) & 0x0F));

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (m_group != nullptr && group.Index() != m_group.Index())
                    {
                        return;
                    }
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
                        // A start that arrives while another transfer is open means the previous one
                        // was abandoned. Keeping its bytes would corrupt this one.
                        m_incoming.clear();
                        m_incomingIsOpen = true;
                    }
                    else if (!m_incomingIsOpen)
                    {
                        // A continue or an end with no start. Nothing can be made of it.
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

                if (!completed.empty())
                {
                    HandleCompleteTransfer(completed, group, args.Timestamp());
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::HandleCompleteTransfer(
        std::vector<uint8_t> const& payload,
        midi2::MidiGroup const& group,
        internal::MidiTimestamp const timestamp) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            HandleCompleteTransferChecked(payload, group, timestamp);
        }
        else
        {
            try
            {
                auto data = winrt::single_threaded_vector<uint8_t>();

                for (auto const value : payload)
                {
                    data.Append(value);
                }

                if (!ci::MidiCapabilityInquiryMessage::IsCapabilityInquiryData(data))
                {
                    return;
                }

                auto const message = ci::MidiCapabilityInquiryMessage::FromSystemExclusiveData(data);

                if (message == nullptr || !message.IsValid())
                {
                    return;
                }

                // Traffic between two other devices on the same cable is not ours to interpret.
                auto const destination = message.DestinationMuid();

                if (destination != nullptr &&
                    !destination.IsBroadcast() &&
                    destination.AsCombined28BitValue() != m_sourceMuidValue)
                {
                    return;
                }

                if (message.MessageType() == ci::MidiCapabilityInquiryMessageType::DiscoveryReply ||
                    message.MessageType() == ci::MidiCapabilityInquiryMessageType::Discovery)
                {
                    RecordResponder(message);
                }

                // A device withdrawing its identifier is telling us it is gone. Holding on to it
                // leaves an application offering a responder that will never answer again, and a
                // subscription that looks live.
                if (message.MessageType() == ci::MidiCapabilityInquiryMessageType::InvalidateMuid)
                {
                    ForgetResponder(message.TargetMuid());
                }

                if (TryCompleteRequest(message))
                {
                    return;
                }

                // A subscription update is the one property exchange message a device starts, so it
                // matches nothing this session asked for and has to be reassembled separately.
                if (TryCollectSubscriptionUpdate(message))
                {
                    return;
                }

                auto const args = winrt::make<MidiCapabilityInquiryMessageReceivedEventArgs>(
                    message, group, timestamp);

                switch (message.MessageType())
                {
                case ci::MidiCapabilityInquiryMessageType::ProfileAddedReport:
                case ci::MidiCapabilityInquiryMessageType::ProfileRemovedReport:
                case ci::MidiCapabilityInquiryMessageType::ProfileEnabledReport:
                case ci::MidiCapabilityInquiryMessageType::ProfileDisabledReport:
                    m_profileStateChangedEvent(*this, args);
                    break;

                default:
                    break;
                }

                m_messageReceivedEvent(*this, args);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::HandleIncomingPacket(
        midi2::MidiMessageReceivedEventArgs const& args) noexcept
    {
        try
        {
            if (!m_isOpen || args == nullptr)
            {
                return;
            }

            uint32_t word0{};
            uint32_t word1{};
            uint32_t word2{};
            uint32_t word3{};

            auto const wordCount = args.FillWords(word0, word1, word2, word3);

            // Reports carry their state as ordinary messages, in receive order with their framing.
            if (m_reportCollections.load() != 0 && ((word0 >> 28) & 0x0F) != 0x03)
            {
                uint32_t const words[4]{ word0, word1, word2, word3 };
                CollectReportPacket(words, (std::min)(wordCount, static_cast<uint8_t>(4)), args.Timestamp());
            }

            // Capability inquiry travels as seven bit system exclusive, which is always two words.
            if (wordCount != 2)
            {
                return;
            }

            if (((word0 >> 28) & 0x0F) != 0x03)
            {
                return;
            }

            auto const groupIndex = static_cast<uint8_t>((word0 >> 24) & 0x0F);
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

            // What this session told devices it can receive. The F0 and F7 a MIDI 1.0 transfer
            // carries count against it, so they're counted here too.
            auto const limit = static_cast<size_t>(m_receivableMaximumSystemExclusiveSize.load());

            std::vector<uint8_t> completed{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                // The session's own group, or another group of a discovered responder's function
                // block. Which responder sent it is checked once the message is complete.
                bool const onSessionGroup = m_group == nullptr || m_group.Index() == groupIndex;

                if (!onSessionGroup && !GroupIsMemberLocked(groupIndex, std::nullopt))
                {
                    return;
                }

                auto& buffer = m_incomingByGroup[groupIndex];
                auto& isOpen = m_incomingOpenByGroup[groupIndex];

                if (status == 0x0 || status == 0x1)
                {
                    // A start that arrives while another transfer is open means the previous one
                    // was abandoned. Keeping its bytes would corrupt this one.
                    buffer.clear();
                    isOpen = true;
                }
                else if (!isOpen)
                {
                    // A continue or an end with no start, or the rest of a transfer that was
                    // already too large. Nothing can be made of it.
                    return;
                }

                if (buffer.size() + byteCount + 2 > limit)
                {
                    // Larger than this session said it can receive. The whole transfer is dropped.
                    buffer.clear();
                    buffer.shrink_to_fit();
                    isOpen = false;
                    return;
                }

                buffer.insert(buffer.end(), bytes, bytes + byteCount);

                if (status == 0x0 || status == 0x3)
                {
                    completed.swap(buffer);
                    isOpen = false;
                }
            }

            if (!completed.empty())
            {
                HandleCompleteTransferChecked(completed, midi2::MidiGroup(groupIndex), args.Timestamp());
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::GroupIsMemberLocked(
        uint8_t const group,
        std::optional<uint32_t> const muid) const noexcept
    {
        if (m_group == nullptr)
        {
            return false;
        }

        auto const sessionGroup = m_group.Index();

        auto const includes = [](DeclaredBlock const& block, uint8_t const index)
        {
            return index >= block.FirstGroup && index < block.FirstGroup + block.GroupCount;
        };

        // The responder's block has to cover the session's group as well, or the association
        // can't be trusted.
        auto const isMemberFor = [&](uint8_t const blockNumber)
        {
            for (auto const& block : m_declaredBlocks)
            {
                if (block.Number == blockNumber)
                {
                    return includes(block, group) && includes(block, sessionGroup);
                }
            }

            return false;
        };

        if (muid.has_value())
        {
            auto const entry = m_responderBlocks.find(muid.value());

            return entry != m_responderBlocks.end() && isMemberFor(entry->second);
        }

        for (auto const& entry : m_responderBlocks)
        {
            if (isMemberFor(entry.second))
            {
                return true;
            }
        }

        return false;
    }

    void MidiCapabilityInquirySession::RefreshDeclaredBlocks() noexcept
    {
        try
        {
            midi2::MidiEndpointConnection connection{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_lock);
                connection = m_connection;
            }

            if (connection == nullptr)
            {
                return;
            }

            std::vector<DeclaredBlock> blocks{};

            auto const info = midi2enum::MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(
                connection.ConnectedEndpointDeviceId());

            if (info != nullptr)
            {
                auto const declared = info.GetDeclaredFunctionBlocks();

                if (declared != nullptr)
                {
                    for (auto const& block : declared)
                    {
                        if (block == nullptr || !block.IsActive() || block.FirstGroup() == nullptr)
                        {
                            continue;
                        }

                        blocks.push_back(DeclaredBlock{ block.Number(), block.FirstGroup().Index(), block.GroupCount() });
                    }
                }
            }

            std::lock_guard<std::mutex> guard(m_lock);
            m_declaredBlocks = std::move(blocks);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RefreshDeclaredBlocksForAddress(ci::MidiProfileAddress const& address) noexcept
    {
        try
        {
            if (address == nullptr || address.Group() == nullptr)
            {
                return;
            }

            auto const sessionGroup = Group();

            if (sessionGroup != nullptr && address.Group().Index() != sessionGroup.Index())
            {
                RefreshDeclaredBlocks();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RememberSentLocked(std::vector<uint8_t>&& payload)
    {
        if (payload.empty())
        {
            return;
        }

        if (m_sentDiscoveryPayloads.size() >= RememberedDiscoveryPayloadCount)
        {
            m_sentDiscoveryPayloads.erase(m_sentDiscoveryPayloads.begin());
        }

        m_sentDiscoveryPayloads.push_back(std::move(payload));
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::SendNakFor(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        uint8_t const statusCode) noexcept
    {
        try
        {
            auto const source = message.SourceMuid();

            if (source == nullptr || !native::MuidIsUsable(source.AsCombined28BitValue()))
            {
                return;
            }

            // The first status detail byte names the request a property exchange NAK is about.
            auto details = winrt::single_threaded_vector<uint8_t>({
                message.HasPropertyExchangeFields() ? message.RequestId() : (uint8_t)0, 0, 0, 0, 0 });

            (void)Send(MidiCapabilityInquiryMessageBuilder::InternalBuildAcknowledgmentForReceiver(
                0,
                group,
                true,
                message.DeviceId(),
                m_sourceMuid,
                source,
                message.MessageType(),
                statusCode,
                0,
                details,
                winrt::hstring{},
                MaximumSystemExclusiveSizeFor(source.AsCombined28BitValue())));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RaiseMuidInvalidated(
        ci::MidiUniqueId const& invalidated,
        ci::MidiUniqueId const& replacement,
        bool const isLocal,
        midi2::MidiGroup const& group,
        std::optional<uint8_t> const functionBlockNumber) noexcept
    {
        try
        {
            auto args = winrt::make_self<MidiMuidInvalidatedEventArgs>();

            args->InternalInitialize(invalidated, replacement, isLocal, group, functionBlockNumber);

            m_muidInvalidatedEvent(*this, *args);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::RetireLocalMuid(
        uint32_t const expectedMuid,
        bool const sendInvalidate,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            ci::MidiUniqueId old{ nullptr };
            ci::MidiUniqueId replacement{ nullptr };
            std::map<std::wstring, ci::MidiPropertySubscription> ended{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                old = m_sourceMuid;

                if (old == nullptr || old.AsCombined28BitValue() != expectedMuid)
                {
                    // Already retired by another thread.
                    return false;
                }

                // Nothing started under the old MUID can finish under the new one.
                for (auto& entry : m_pendingRequests)
                {
                    if (!entry.second.IsComplete)
                    {
                        entry.second.Outcome = TransactionOutcome::Canceled;
                        entry.second.IsComplete = true;
                    }
                }

                m_incomingUpdates.clear();
                m_unclaimedTransfers.clear();
                m_sentDiscoveryPayloads.clear();
                ended.swap(m_subscriptions);

                if (m_isOpen)
                {
                    auto muid = ci::MidiUniqueId::CreateRandom();

                    while (muid != nullptr && muid.AsCombined28BitValue() == expectedMuid)
                    {
                        muid = ci::MidiUniqueId::CreateRandom();
                    }

                    replacement = muid;
                    m_sourceMuid = replacement;
                    m_sourceMuidValue = replacement == nullptr ? 0 : replacement.AsCombined28BitValue();
                }
            }

            m_requestCompleted.notify_all();

            bool sent{ true };

            if (sendInvalidate)
            {
                sent = Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(0, group, old, old));
            }

            // M2-103-UM section 11.5: a subscription ends with the MUID it was made with. The
            // device has been told the MUID is gone, so no end message is sent.
            for (auto const& entry : ended)
            {
                auto const& subscription = entry.second;

                winrt::get_self<MidiPropertySubscription>(subscription)->InternalSetIsActive(false);

                auto args = winrt::make_self<MidiPropertySubscriptionUpdatedEventArgs>();

                args->InternalSetSubscription(subscription);
                args->InternalSetCommand(winrt::hstring{ CommandEnd });
                args->InternalSetIsSubscriptionEnded(true);

                m_propertySubscriptionUpdatedEvent(*this, *args);
            }

            RaiseMuidInvalidated(old, replacement, true, Group(), std::nullopt);

            return sent;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::RecordDiscoveryReply(
        ci::MidiCapabilityInquiryMessage const& message,
        std::vector<uint8_t> const& payload,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            auto const source = message.SourceMuid();

            if (source == nullptr)
            {
                return true;
            }

            auto const sourceValue = source.AsCombined28BitValue();

            // The function block field arrived with message version 2. A version 1 reply has no
            // such field, and 7F means the reply isn't for one block.
            constexpr size_t FunctionBlockOffset{ 30 };
            std::optional<uint8_t> block{};

            if (message.SourceVersion() >= 2 &&
                payload.size() > FunctionBlockOffset &&
                payload[FunctionBlockOffset] != native::DeviceIdFunctionBlock)
            {
                block = payload[FunctionBlockOffset];
            }

            bool duplicate{ false };
            std::optional<uint8_t> knownBlock{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (m_discoveryRoundIsOpen)
                {
                    if (m_roundInvalidated.find(sourceValue) != m_roundInvalidated.end())
                    {
                        return false;
                    }

                    auto const previous = m_roundReplies.find(sourceValue);

                    if (previous == m_roundReplies.end())
                    {
                        m_roundReplies.emplace(sourceValue, payload);
                    }
                    else if (previous->second != payload)
                    {
                        duplicate = true;
                        m_roundInvalidated.insert(sourceValue);
                        m_roundReplies.erase(previous);
                    }
                }

                if (duplicate)
                {
                    auto const entry = m_responderBlocks.find(sourceValue);

                    if (entry != m_responderBlocks.end())
                    {
                        knownBlock = entry->second;
                        m_responderBlocks.erase(entry);
                    }
                }
                else if (block.has_value())
                {
                    m_responderBlocks.insert_or_assign(sourceValue, block.value());
                }
                else
                {
                    m_responderBlocks.erase(sourceValue);
                }
            }

            if (!duplicate)
            {
                return true;
            }

            // M2-101-UM section 5.9.2: two devices answered with one MUID. Both are told to
            // take new ones, and neither is kept.
            (void)Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(0, group, m_sourceMuid, source));

            ForgetResponder(source);

            RaiseMuidInvalidated(source, nullptr, false, group, knownBlock);

            return false;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::AnswerDiscovery(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            auto const source = message.SourceMuid();

            if (source == nullptr || !native::MuidIsUsable(source.AsCombined28BitValue()))
            {
                return;
            }

            // A session isn't a function block, so the reply names none.
            auto const reply = MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
                0,
                group,
                m_sourceMuid,
                source,
                Identity(),
                m_supportedCategories.load(),
                m_receivableMaximumSystemExclusiveSize.load(),
                message.OutputPathId(),
                native::DeviceIdFunctionBlock);

            if (reply == nullptr || reply.Size() == 0)
            {
                return;
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);
                RememberSentLocked(PayloadFromPackets(reply));
            }

            (void)Send(reply);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::HandleCompleteTransferChecked(
        std::vector<uint8_t> const& payload,
        midi2::MidiGroup const& group,
        internal::MidiTimestamp const timestamp) noexcept
    {
        try
        {
            using messageType = ci::MidiCapabilityInquiryMessageType;

            auto data = winrt::single_threaded_vector<uint8_t>();

            for (auto const value : payload)
            {
                data.Append(value);
            }

            if (!ci::MidiCapabilityInquiryMessage::IsCapabilityInquiryData(data))
            {
                return;
            }

            auto const message = ci::MidiCapabilityInquiryMessage::FromSystemExclusiveData(data);

            if (message == nullptr || !message.IsValid())
            {
                return;
            }

            auto const type = message.MessageType();
            auto const nativeType = static_cast<native::MessageType>(static_cast<uint8_t>(type));
            auto const groupIndex = group.Index();

            auto const source = message.SourceMuid();
            auto const sourceValue = source == nullptr ? native::MuidBroadcast : source.AsCombined28BitValue();

            {
                std::lock_guard<std::mutex> guard(m_lock);

                // Off the session's group, only a responder whose function block includes that
                // group is listened to.
                bool const onSessionGroup = m_group == nullptr || m_group.Index() == groupIndex;

                if (!onSessionGroup && (source == nullptr || !GroupIsMemberLocked(groupIndex, sourceValue)))
                {
                    return;
                }
            }

            // A message from this session's own MUID is either its own reflected back, or another
            // device using the same MUID.
            auto const localValue = m_sourceMuidValue.load();

            if (source != nullptr && sourceValue == localValue)
            {
                if (type != messageType::Discovery && type != messageType::DiscoveryReply)
                {
                    return;
                }

                bool isEcho{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    isEcho = std::find(m_sentDiscoveryPayloads.begin(), m_sentDiscoveryPayloads.end(), payload)
                        != m_sentDiscoveryPayloads.end();
                }

                if (isEcho)
                {
                    return;
                }

                // M2-101-UM section 5.9.1, option B: withdraw the duplicate and take a new MUID.
                RetireLocalMuid(localValue, true, group);

                if (type == messageType::DiscoveryReply)
                {
                    return;
                }
            }

            // Traffic between two other devices on the same cable is not ours to interpret.
            auto const destination = message.DestinationMuid();
            bool const isBroadcast = destination == nullptr || destination.IsBroadcast();

            if (!isBroadcast && destination.AsCombined28BitValue() != m_sourceMuidValue)
            {
                return;
            }

            bool const isDirected = !isBroadcast;

            // M2-101-UM section 5.4: reserved bits in the message version get NAK 02, in this
            // session's own format. An ACK or NAK is never answered.
            if (payload.size() > native::OffsetVersionFormat &&
                native::VersionFormatHasReservedBits(payload[native::OffsetVersionFormat]))
            {
                if (!native::MessageTypeIsAcknowledgment(nativeType) &&
                    (isDirected || (type == messageType::Discovery && m_respondToDiscovery)))
                {
                    SendNakFor(message, group, native::NakStatusVersionNotSupported);
                }

                return;
            }

            if (type == messageType::DiscoveryReply)
            {
                if (!RecordDiscoveryReply(message, payload, group))
                {
                    return;
                }

                RecordResponder(message);
            }
            else if (type == messageType::Discovery)
            {
                RecordResponder(message);

                if (m_respondToDiscovery)
                {
                    AnswerDiscovery(message, group);
                }
            }

            // Invalidate MUID acts on the Target MUID, and is never answered.
            if (type == messageType::InvalidateMuid && message.TargetMuid() != nullptr)
            {
                auto const target = message.TargetMuid();
                auto const targetValue = target.AsCombined28BitValue();

                if (targetValue == m_sourceMuidValue)
                {
                    RetireLocalMuid(targetValue, false, group);
                }
                else
                {
                    bool held{ false };
                    std::optional<uint8_t> block{};

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        held = m_responders.find(targetValue) != m_responders.end() ||
                            m_peers.find(targetValue) != m_peers.end();

                        for (auto const& entry : m_pendingRequests)
                        {
                            held = held || (entry.second.DestinationMuid == targetValue && !entry.second.IsComplete);
                        }

                        auto const entry = m_responderBlocks.find(targetValue);

                        if (entry != m_responderBlocks.end())
                        {
                            block = entry->second;
                            m_responderBlocks.erase(entry);
                        }
                    }

                    ForgetResponder(target);

                    if (held)
                    {
                        RaiseMuidInvalidated(target, nullptr, false, group, block);
                    }
                }
            }

            if (TryCollectReportFraming(message, group.Index()))
            {
                return;
            }

            if (TryCompleteTransaction(message, group.Index()))
            {
                return;
            }

            if (TryCollectSubscriptionMessage(message))
            {
                return;
            }

            // Nothing in this session answers a directed inquiry. With the fallback on, the app
            // gets the first chance, and otherwise the sender gets one NAK rather than silence.
            // A subscription message left to the app in manual mode is the app's to answer.
            if (isDirected &&
                m_nakUnansweredInquiries &&
                native::MessageTypeTakesFallbackNak(nativeType) &&
                !(type == messageType::PropertySubscriptionInquiry && m_handleUnclaimedSubscriptionsManually))
            {
                auto unanswered = winrt::make_self<MidiUnansweredInquiryReceivedEventArgs>();

                unanswered->InternalInitialize(message, group, timestamp);

                try
                {
                    m_unansweredInquiryReceivedEvent(*this, *unanswered);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                if (!unanswered->Handled())
                {
                    SendNakFor(message, group, native::NakStatusMessageNotSupported);
                }
            }

            auto const args = winrt::make<MidiCapabilityInquiryMessageReceivedEventArgs>(
                message, group, timestamp);

            switch (type)
            {
            case messageType::ProfileAddedReport:
            case messageType::ProfileRemovedReport:
            case messageType::ProfileEnabledReport:
            case messageType::ProfileDisabledReport:
                m_profileStateChangedEvent(*this, args);
                break;

            default:
                break;
            }

            m_messageReceivedEvent(*this, args);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RecordResponder(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        try
        {
            auto const sourceMuid = message.SourceMuid();

            if (sourceMuid == nullptr)
            {
                return;
            }

            auto const muidValue = sourceMuid.AsCombined28BitValue();

            // A device answering its own Discovery would be us hearing our own message come back.
            if (muidValue == m_sourceMuidValue)
            {
                return;
            }

            auto const data = message.Data();

            // Manufacturer, family, model, revision, categories and receivable size, in the order
            // the message table puts them after the thirteen byte common header. That is where a
            // MIDI-CI version 1.1 device stops: the output path id and the function block number
            // arrived with version 1.2, and requiring them drops every older device on the floor.
            constexpr uint32_t ThroughReceivableSize{ 29 };
            constexpr uint32_t ThroughOutputPathId{ 30 };
            constexpr uint32_t ThroughFunctionBlock{ 31 };

            if (data == nullptr || data.Size() < ThroughReceivableSize)
            {
                return;
            }

            std::array<uint8_t, 32> raw{};

            for (uint32_t i = 0; i < ThroughFunctionBlock && i < data.Size(); i++)
            {
                raw[i] = data.GetAt(i);
            }

            auto const identity = winrt::make<midi2enum::implementation::MidiDeclaredDeviceIdentity>(
                raw[13], raw[14], raw[15],
                raw[16], raw[17],
                raw[18], raw[19],
                raw[20], raw[21], raw[22], raw[23]);

            auto responder = winrt::make_self<MidiCapabilityInquiryResponder>();

            responder->InternalSetMuid(sourceMuid);
            responder->InternalSetIdentity(identity);
            responder->InternalSetMessageVersion(message.SourceVersion());
            responder->InternalSetCategories(
                static_cast<ci::MidiCapabilityInquiryCategories>(raw[24]));

            responder->InternalSetMaximumSystemExclusiveSize(native::ReadMuid(raw.data() + 25));

            if (data.Size() >= ThroughOutputPathId)
            {
                responder->InternalSetOutputPathId(raw[29]);
            }

            if (data.Size() >= ThroughFunctionBlock)
            {
                responder->InternalSetFunctionBlockNumber(raw[30]);
            }

            bool isNew{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                isNew = m_responders.find(muidValue) == m_responders.end();
                m_responders.insert_or_assign(muidValue, *responder);
            }

            if (isNew)
            {
                m_responderFoundEvent(*this, *responder);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::TryCompleteRequest(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        try
        {
            auto const sourceMuid = message.SourceMuid();

            if (sourceMuid == nullptr)
            {
                return false;
            }

            auto const sourceValue = sourceMuid.AsCombined28BitValue();
            auto const messageType = message.MessageType();

            bool completed{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                for (auto& entry : m_pendingRequests)
                {
                    auto& request = entry.second;

                    if (request.IsComplete || request.DestinationMuid != sourceValue)
                    {
                        continue;
                    }

                    if (messageType == ci::MidiCapabilityInquiryMessageType::Nak)
                    {
                        // A negative acknowledgment names the message it answers, so it can be
                        // matched even when several requests are outstanding to the same device.
                        if (message.HasAcknowledgmentFields() &&
                            message.StatusDetails().Size() > 0 &&
                            message.HasPropertyExchangeFields() == false &&
                            request.RequestId != 0 &&
                            message.StatusDetails().GetAt(0) != request.RequestId &&
                            static_cast<uint8_t>(message.OriginalMessageType()) >= 0x30 &&
                            static_cast<uint8_t>(message.OriginalMessageType()) <= 0x3F)
                        {
                            continue;
                        }

                        request.FirstMessage = message;
                        request.IsComplete = true;
                        completed = true;
                        break;
                    }

                    if (messageType != request.ExpectedReply)
                    {
                        continue;
                    }

                    if (message.HasPropertyExchangeFields())
                    {
                        if (message.RequestId() != request.RequestId)
                        {
                            continue;
                        }

                        if (request.ChunksReceived == 0)
                        {
                            request.FirstMessage = message;
                        }

                        request.ChunksReceived++;

                        if (message.ChunkCount() != 0)
                        {
                            request.ChunkCount = message.ChunkCount();
                        }

                        auto const body = message.Body();

                        for (auto const value : body)
                        {
                            request.Body.push_back(value);
                        }

                        // A chunk numbered zero is how a device says the data it was sending is no
                        // longer good. The transfer ends, and what arrived cannot be trusted.
                        if (message.ChunkNumber() == 0)
                        {
                            request.Body.clear();
                            request.IsComplete = true;
                            completed = true;
                            break;
                        }

                        if (message.ChunkCount() != 0 && message.ChunkNumber() >= message.ChunkCount())
                        {
                            request.IsComplete = true;
                            completed = true;
                        }
                        else
                        {
                            // More to come. Waking the waiter anyway is what gives each chunk its
                            // own share of the timeout rather than the whole transfer.
                            completed = true;
                        }

                        break;
                    }

                    if (messageType == ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply &&
                        message.DeviceId() != request.DeviceId)
                    {
                        continue;
                    }

                    request.FirstMessage = message;
                    request.IsComplete = true;
                    completed = true;
                    break;
                }
            }

            if (completed)
            {
                m_requestCompleted.notify_all();
            }

            return completed;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ForgetResponder(ci::MidiUniqueId const& muid) noexcept
    {
        try
        {
            if (muid == nullptr)
            {
                return;
            }

            auto const muidValue = muid.AsCombined28BitValue();

            if (muidValue == m_sourceMuidValue)
            {
                return;
            }

            std::vector<ci::MidiPropertySubscription> orphaned{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                m_responders.erase(muidValue);
                m_propertyExchangeCapabilitiesAsked.erase(muidValue);

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    // A request to an identifier that no longer exists can't be answered.
                    m_peers.erase(muidValue);

                    for (auto& pending : m_pendingRequests)
                    {
                        if (pending.second.DestinationMuid == muidValue && !pending.second.IsComplete)
                        {
                            pending.second.Outcome = TransactionOutcome::Canceled;
                            pending.second.IsComplete = true;
                        }
                    }

                    for (auto update = m_incomingUpdates.begin(); update != m_incomingUpdates.end(); )
                    {
                        update = (update->second.DestinationMuid == muidValue) ? m_incomingUpdates.erase(update) : std::next(update);
                    }
                }
                else
                {
                    // Pending requests run out their own timeouts.
                }

                for (auto entry = m_subscriptions.begin(); entry != m_subscriptions.end(); )
                {
                    auto const& subscription = entry->second;

                    if (subscription.ResponderMuid() != nullptr &&
                        subscription.ResponderMuid().AsCombined28BitValue() == muidValue)
                    {
                        orphaned.push_back(subscription);
                        entry = m_subscriptions.erase(entry);
                    }
                    else
                    {
                        entry = std::next(entry);
                    }
                }
            }

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                m_requestCompleted.notify_all();
            }
            else
            {
                // Nothing is woken.
            }

            for (auto const& subscription : orphaned)
            {
                winrt::get_self<MidiPropertySubscription>(subscription)->InternalSetIsActive(false);

                auto args = winrt::make_self<MidiPropertySubscriptionUpdatedEventArgs>();

                args->InternalSetSubscription(subscription);
                args->InternalSetCommand(winrt::hstring{ CommandEnd });
                args->InternalSetIsSubscriptionEnded(true);

                m_propertySubscriptionUpdatedEvent(*this, *args);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::TryCollectSubscriptionUpdate(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        try
        {
            if (message.MessageType() != ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry ||
                !message.HasPropertyExchangeFields())
            {
                return false;
            }

            auto const sourceMuid = message.SourceMuid();

            if (sourceMuid == nullptr)
            {
                return false;
            }

            auto const key =
                (static_cast<uint64_t>(sourceMuid.AsCombined28BitValue()) << 8) | message.RequestId();

            PendingRequest finished{};
            bool complete{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto& update = m_incomingUpdates[key];

                update.DestinationMuid = sourceMuid.AsCombined28BitValue();
                update.RequestId = message.RequestId();

                if (update.ChunksReceived == 0)
                {
                    update.FirstMessage = message;
                }

                update.ChunksReceived++;

                if (message.ChunkCount() != 0)
                {
                    update.ChunkCount = message.ChunkCount();
                }

                for (auto const value : message.Body())
                {
                    update.Body.push_back(value);
                }

                // Chunk zero means the device abandoned what it was sending.
                if (message.ChunkNumber() == 0)
                {
                    m_incomingUpdates.erase(key);
                    return true;
                }

                if (message.ChunkCount() == 0 || message.ChunkNumber() >= message.ChunkCount())
                {
                    finished = update;
                    complete = true;

                    m_incomingUpdates.erase(key);
                }
            }

            if (complete)
            {
                CompleteIncomingUpdate(key, finished);
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::CompleteIncomingUpdate(
        uint64_t const key,
        PendingRequest const& update) noexcept
    {
        try
        {
            UNREFERENCED_PARAMETER(key);

            if (update.FirstMessage == nullptr)
            {
                return;
            }

            auto const response = BuildPropertyResponse(update, false);
            bool const receiveFailed = response == nullptr || response.Status() == ci::MidiCapabilityInquiryStatus::Failed;

            winrt::hstring command{};
            winrt::hstring subscribeId{};

            if (!receiveFailed && response.Header() != nullptr)
            {
                command = response.Header().GetNamedString(winrt::hstring{ CommandKey }, L"");
                subscribeId = response.Header().GetNamedString(winrt::hstring{ SubscribeIdKey }, L"");
            }

            auto const responderMuid = update.FirstMessage.SourceMuid();

            ci::MidiPropertySubscription subscription{ nullptr };

            if (responderMuid != nullptr && !subscribeId.empty())
            {
                auto const lookup = SubscriptionKey(responderMuid.AsCombined28BitValue(), subscribeId);

                std::lock_guard<std::mutex> guard(m_lock);

                auto const found = m_subscriptions.find(lookup);

                if (found != m_subscriptions.end())
                {
                    subscription = found->second;
                }
            }

            // The specification requires a reply to every subscription message, including one for
            // a subscription this session does not recognize.
            if (responderMuid != nullptr)
            {
                json::JsonObject replyHeader;

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    // If we couldn't receive the update, don't report an unknown subscription
                    // or deliver an incomplete update to the app.
                    auto const status = receiveFailed ? 500 : (subscription == nullptr ? 404 : ResourceStatusOk);
                    replyHeader.SetNamedValue(winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(status));
                }
                else
                {
                    replyHeader.SetNamedValue(
                        winrt::hstring{ StatusKey },
                        json::JsonValue::CreateNumberValue(subscription == nullptr ? 404 : 200));
                }

                (void)Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                    0,
                    Group(),
                    ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply,
                    m_sourceMuid,
                    responderMuid,
                    update.RequestId,
                    replyHeader,
                    nullptr,
                    MaximumSystemExclusiveSizeFor(responderMuid.AsCombined28BitValue())));
            }

            if (subscription == nullptr)
            {
                return;
            }

            const bool ended = (command == winrt::hstring{ CommandEnd });

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // A notify carries no data. When asked to, fetch it and report that instead, off
                // the receive thread.
                if (command == winrt::hstring{ CommandNotify } && m_autoRefreshSubscriptions)
                {
                    RefreshSubscriptionAsync(subscription, command);
                    return;
                }
            }
            else
            {
                // Every update is reported as it arrived.
            }

            if (ended)
            {
                winrt::get_self<MidiPropertySubscription>(subscription)->InternalSetIsActive(false);

                std::lock_guard<std::mutex> guard(m_lock);

                m_subscriptions.erase(
                    SubscriptionKey(responderMuid.AsCombined28BitValue(), subscribeId));
            }

            auto args = winrt::make_self<MidiPropertySubscriptionUpdatedEventArgs>();

            args->InternalSetSubscription(subscription);
            args->InternalSetCommand(command);
            args->InternalSetIsSubscriptionEnded(ended);
            args->InternalSetUpdate(response);

            m_propertySubscriptionUpdatedEvent(*this, *args);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::WaitForRequest(uint64_t const key) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return WaitForTransaction(key);
        }
        else
        {
            try
            {
                std::unique_lock<std::mutex> guard(m_lock);

                uint16_t lastProgress{ 0 };

                for (;;)
                {
                    auto const timeout = std::chrono::milliseconds(m_responseTimeoutMilliseconds.load());

                    auto const signaled = m_requestCompleted.wait_for(guard, timeout, [this, key, lastProgress]()
                    {
                        if (!m_isOpen)
                        {
                            return true;
                        }

                        auto const entry = m_pendingRequests.find(key);

                        if (entry == m_pendingRequests.end())
                        {
                            return true;
                        }

                        return entry->second.IsComplete || entry->second.ChunksReceived != lastProgress;
                    });

                    auto const entry = m_pendingRequests.find(key);

                    if (entry == m_pendingRequests.end())
                    {
                        return false;
                    }

                    if (entry->second.IsComplete)
                    {
                        return true;
                    }

                    if (!signaled)
                    {
                        // Nothing arrived within the timeout. A device that is going to answer has had
                        // its chance, and a chunked transfer gets the same allowance for every chunk.
                        return false;
                    }

                    lastProgress = entry->second.ChunksReceived;
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RemoveRequest(uint64_t const key) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_pendingRequests.erase(key);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }


    // ------------------------------------------------------------- transactions

    uint64_t MidiCapabilityInquirySession::NowMilliseconds() noexcept
    {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::TryCompleteTransaction(
        ci::MidiCapabilityInquiryMessage const& message,
        uint8_t const arrivalGroup) noexcept
    {
        namespace transaction = ::WindowsMidiServicesCapabilityInquiry;

        try
        {
            auto const sourceMuid = message.SourceMuid();

            if (sourceMuid == nullptr)
            {
                return false;
            }

            auto const sourceValue = sourceMuid.AsCombined28BitValue();
            auto const messageType = message.MessageType();
            auto const timeout = static_cast<uint64_t>(ResponseTimeoutMilliseconds());

            bool consumed{ false };
            bool completedWithoutConsuming{ false };
            bool sendOutOfSequence{ false };
            uint8_t outOfSequenceRequestId{ 0 };

            // Read before taking the lock, because reading a message's fields can allocate.
            bool const isAcknowledgment =
                messageType == ci::MidiCapabilityInquiryMessageType::Ack ||
                messageType == ci::MidiCapabilityInquiryMessageType::Nak;

            bool hasFields{ false };
            uint8_t originalType{ 0 };
            uint8_t firstDetail{ 0 };

            if (isAcknowledgment)
            {
                hasFields = message.HasAcknowledgmentFields();

                if (hasFields)
                {
                    originalType = static_cast<uint8_t>(message.OriginalMessageType());

                    auto const details = message.StatusDetails();

                    if (details != nullptr && details.Size() > 0)
                    {
                        firstDetail = details.GetAt(0);
                    }
                }
            }

            auto notifyAction{ transaction::PropertyNotifyAction::Ignore };

            if (messageType == ci::MidiCapabilityInquiryMessageType::PropertyNotify &&
                message.HasPropertyExchangeFields())
            {
                int64_t status{ 0 };

                if (TryGetNamedInteger(message.Header(), StatusKey,
                    static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX), status))
                {
                    notifyAction = transaction::PropertyNotifyActionFor(status);
                }
            }

            std::vector<uint8_t> body{};

            if (message.HasPropertyExchangeFields() && message.Body() != nullptr)
            {
                for (auto const value : message.Body())
                {
                    body.push_back(value);
                }
            }

            bool const isProfileReply =
                messageType == ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply ||
                messageType == ci::MidiCapabilityInquiryMessageType::ProfileEnabledReport ||
                messageType == ci::MidiCapabilityInquiryMessageType::ProfileDisabledReport ||
                messageType == ci::MidiCapabilityInquiryMessageType::ProfileDetailsInquiryReply;

            uint8_t const replyDeviceId = message.DeviceId();
            std::array<uint8_t, 5> replyIdBytes{};
            bool hasReplyId{ false };
            uint8_t replyTarget{ 0 };
            bool hasReplyTarget{ false };

            if (isProfileReply && message.HasProfileFields())
            {
                auto const id = message.ProfileId();

                if (id != nullptr)
                {
                    replyIdBytes = { id.IdByte1(), id.IdByte2(), id.IdByte3(), id.IdByte4(), id.IdByte5() };
                    hasReplyId = true;
                }

                if (message.HasProfileInquiryTarget())
                {
                    replyTarget = message.ProfileInquiryTarget();
                    hasReplyTarget = true;
                }
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const now = NowMilliseconds();

                if (messageType == ci::MidiCapabilityInquiryMessageType::Ack)
                {
                    // The only ACK that changes a transaction is Timeout Wait. Others go to the app.
                    if (hasFields && message.StatusCode() == transaction::AcknowledgmentStatusTimeoutWait)
                    {
                        for (auto& entry : m_pendingRequests)
                        {
                            auto& request = entry.second;

                            if (request.IsComplete || request.DestinationMuid != sourceValue || request.OriginalType == 0)
                            {
                                continue;
                            }

                            if (transaction::MatchAcknowledgment(request.OriginalType, request.HasRequestId,
                                request.RequestId, hasFields, originalType, firstDetail) == transaction::AcknowledgmentMatch::Yes)
                            {
                                auto const current = request.Deadline == 0
                                    ? transaction::AddMillisecondsSaturating(now, timeout)
                                    : request.Deadline;

                                request.Deadline = transaction::ExtendDeadlineForTimeoutWait(current, message.StatusData());
                                consumed = true;
                                break;
                            }
                        }
                    }
                }
                else if (messageType == ci::MidiCapabilityInquiryMessageType::Nak)
                {
                    PendingRequest* matched{ nullptr };
                    PendingRequest* unidentified{ nullptr };
                    PendingRequest* loose{ nullptr };
                    uint32_t outstanding{ 0 };

                    for (auto& entry : m_pendingRequests)
                    {
                        auto& request = entry.second;

                        if (request.IsComplete || request.DestinationMuid != sourceValue)
                        {
                            continue;
                        }

                        outstanding++;

                        if (request.OriginalType == 0)
                        {
                            // A request that didn't record what it sent takes any NAK that doesn't
                            // plainly name another Property Exchange request.
                            if (loose == nullptr &&
                                !(hasFields && firstDetail != request.RequestId && request.RequestId != 0 &&
                                    originalType >= 0x30 && originalType <= 0x3F))
                            {
                                loose = &request;
                            }

                            continue;
                        }

                        auto const match = transaction::MatchAcknowledgment(request.OriginalType, request.HasRequestId,
                            request.RequestId, hasFields, originalType, firstDetail);

                        if (match == transaction::AcknowledgmentMatch::Yes && matched == nullptr)
                        {
                            matched = &request;
                        }
                        else if (match == transaction::AcknowledgmentMatch::Unidentified && unidentified == nullptr)
                        {
                            unidentified = &request;
                        }
                    }

                    if (matched == nullptr && unidentified != nullptr && outstanding == 1)
                    {
                        matched = unidentified;
                    }

                    if (matched == nullptr)
                    {
                        matched = loose;
                    }

                    if (matched != nullptr)
                    {
                        matched->FirstMessage = message;
                        matched->Outcome = TransactionOutcome::Answered;
                        matched->IsComplete = true;
                        consumed = true;
                    }
                }
                else if (messageType == ci::MidiCapabilityInquiryMessageType::PropertyNotify &&
                    message.HasPropertyExchangeFields())
                {
                    for (auto& entry : m_pendingRequests)
                    {
                        auto& request = entry.second;

                        if (request.IsComplete || request.DestinationMuid != sourceValue ||
                            !request.HasRequestId || request.RequestId != message.RequestId())
                        {
                            continue;
                        }

                        switch (notifyAction)
                        {
                        case transaction::PropertyNotifyAction::Stop:
                            request.FirstMessage = message;
                            request.Outcome = TransactionOutcome::Answered;
                            request.IsComplete = true;
                            break;

                        case transaction::PropertyNotifyAction::Extend:
                            request.Deadline = (std::max)(request.Deadline, transaction::AddMillisecondsSaturating(now, timeout));
                            break;

                        case transaction::PropertyNotifyAction::TimedOut:
                            request.Outcome = TransactionOutcome::TimedOut;
                            request.IsComplete = true;
                            break;

                        default:
                            break;
                        }

                        consumed = true;
                        break;
                    }
                }
                else
                {
                    for (auto& entry : m_pendingRequests)
                    {
                        auto& request = entry.second;

                        if (request.Profile != ProfileExchange::None)
                        {
                            if (request.IsComplete || request.DestinationMuid != sourceValue || !isProfileReply)
                            {
                                continue;
                            }

                            bool const groupMatches = !request.GroupToMatch.has_value() || *request.GroupToMatch == arrivalGroup;

                            if (request.Profile == ProfileExchange::AllProfiles)
                            {
                                if (messageType != ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply)
                                {
                                    continue;
                                }

                                request.Replies.emplace_back(message, arrivalGroup);

                                // Each reply gets the full interval to be followed by the next.
                                request.Deadline = transaction::AddMillisecondsSaturating(now, timeout);

                                // The function block's own list is always the last.
                                if (replyDeviceId == 0x7F)
                                {
                                    request.FirstMessage = message;
                                    request.ArrivalGroup = arrivalGroup;
                                    request.Outcome = TransactionOutcome::Answered;
                                    request.IsComplete = true;
                                }

                                consumed = true;
                                break;
                            }

                            if (request.Profile == ProfileExchange::Change)
                            {
                                // A report is broadcast and has no transaction ID, so it is matched
                                // by address and profile, at any level of a standard profile.
                                if ((messageType != ci::MidiCapabilityInquiryMessageType::ProfileEnabledReport &&
                                    messageType != ci::MidiCapabilityInquiryMessageType::ProfileDisabledReport) ||
                                    replyDeviceId != request.DeviceId || !groupMatches || !hasReplyId ||
                                    !transaction::IsSameProfileIgnoringLevel(request.ProfileIdBytes.data(), replyIdBytes.data()))
                                {
                                    continue;
                                }

                                request.FirstMessage = message;
                                request.ArrivalGroup = arrivalGroup;
                                request.Outcome = TransactionOutcome::Answered;
                                request.IsComplete = true;

                                // Still a state change everyone listening should hear about.
                                completedWithoutConsuming = true;
                                break;
                            }

                            if (request.Profile == ProfileExchange::Details)
                            {
                                if (messageType != ci::MidiCapabilityInquiryMessageType::ProfileDetailsInquiryReply ||
                                    replyDeviceId != request.DeviceId || !groupMatches || !hasReplyId || !hasReplyTarget ||
                                    replyTarget != request.InquiryTarget || replyIdBytes != request.ProfileIdBytes)
                                {
                                    continue;
                                }

                                request.FirstMessage = message;
                                request.ArrivalGroup = arrivalGroup;
                                request.Outcome = TransactionOutcome::Answered;
                                request.IsComplete = true;
                                consumed = true;
                                break;
                            }

                            continue;
                        }

                        if (request.IsComplete || request.DestinationMuid != sourceValue || messageType != request.ExpectedReply)
                        {
                            continue;
                        }

                        if (message.HasPropertyExchangeFields())
                        {
                            if (message.RequestId() != request.RequestId)
                            {
                                continue;
                            }

                            auto const accepted = request.Chunks.Accept(
                                message.ChunkNumber(), message.ChunkCount(), body.size(),
                                transaction::MaximumPropertyTransferByteCount);

                            switch (accepted)
                            {
                            case transaction::ChunkAcceptance::More:
                            case transaction::ChunkAcceptance::Complete:
                                if (request.Chunks.ChunksAccepted == 1)
                                {
                                    request.FirstMessage = message;
                                }

                                request.Body.insert(request.Body.end(), body.begin(), body.end());
                                request.ChunksReceived = request.Chunks.ChunksAccepted;
                                request.ChunkCount = request.Chunks.DeclaredCount;

                                // Each chunk gets the full interval to be followed by the next.
                                request.Deadline = transaction::AddMillisecondsSaturating(now, timeout);

                                if (accepted == transaction::ChunkAcceptance::Complete)
                                {
                                    request.Outcome = TransactionOutcome::Answered;
                                    request.IsComplete = true;
                                }
                                break;

                            case transaction::ChunkAcceptance::OutOfSequence:
                                sendOutOfSequence = true;
                                outOfSequenceRequestId = request.RequestId;
                                request.Body.clear();
                                request.Outcome = TransactionOutcome::InvalidResponse;
                                request.IsComplete = true;
                                break;

                            case transaction::ChunkAcceptance::TooLarge:
                                request.Body.clear();
                                request.Outcome = TransactionOutcome::TooLarge;
                                request.IsComplete = true;
                                break;

                            case transaction::ChunkAcceptance::Incomplete:
                            default:
                                request.Body.clear();
                                request.Outcome = TransactionOutcome::InvalidResponse;
                                request.IsComplete = true;
                                break;
                            }

                            consumed = true;
                            break;
                        }

                        if (messageType == ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply &&
                            message.DeviceId() != request.DeviceId)
                        {
                            continue;
                        }

                        request.FirstMessage = message;
                        request.ArrivalGroup = arrivalGroup;
                        request.Outcome = TransactionOutcome::Answered;
                        request.IsComplete = true;
                        consumed = true;
                        break;
                    }
                }
            }

            if (sendOutOfSequence)
            {
                SendNegativeAcknowledgment(sourceMuid, messageType,
                    transaction::NakStatusChunksOutOfSequence, outOfSequenceRequestId);
            }

            if (consumed || completedWithoutConsuming)
            {
                m_requestCompleted.notify_all();
            }

            return consumed;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::WaitForTransaction(uint64_t const key) noexcept
    {
        try
        {
            std::unique_lock<std::mutex> guard(m_lock);

            for (;;)
            {
                auto const entry = m_pendingRequests.find(key);

                if (entry == m_pendingRequests.end())
                {
                    return false;
                }

                auto& request = entry->second;

                if (request.IsComplete)
                {
                    return request.Outcome == TransactionOutcome::Answered;
                }

                if (!m_isOpen)
                {
                    request.Outcome = TransactionOutcome::Canceled;
                    request.IsComplete = true;
                    return false;
                }

                auto const now = NowMilliseconds();

                if (request.Deadline == 0)
                {
                    request.Deadline = ::WindowsMidiServicesCapabilityInquiry::AddMillisecondsSaturating(
                        now, ResponseTimeoutMilliseconds());
                }

                if (now >= request.Deadline)
                {
                    request.Outcome = TransactionOutcome::TimedOut;
                    request.IsComplete = true;
                    return false;
                }

                // The deadline can move while this waits, so it is read again on every wake.
                m_requestCompleted.wait_for(guard, std::chrono::milliseconds(request.Deadline - now));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    MidiCapabilityInquirySession::SlotResult MidiCapabilityInquirySession::AcquireTransactionSlot(
        uint32_t const muid,
        uint8_t& requestId,
        uint64_t& generation) noexcept
    {
        requestId = 0;
        generation = 0;

        try
        {
            std::unique_lock<std::mutex> guard(m_lock);

            auto const [created, added] = m_peers.try_emplace(muid);

            if (added)
            {
                created->second.Generation = m_nextTicket++;
            }

            if (created->second.Waiting.size() >= MaximumWaitingTransactions)
            {
                return SlotResult::Failed;
            }

            auto const ticket = m_nextTicket++;
            auto const joined = created->second.Generation;

            created->second.Waiting.push_back(ticket);

            for (;;)
            {
                auto const peer = m_peers.find(muid);

                // Forgetting the device drops its queue with it.
                if (peer == m_peers.end() || peer->second.Generation != joined)
                {
                    return SlotResult::Canceled;
                }

                auto& state = peer->second;

                if (!m_isOpen)
                {
                    std::erase(state.Waiting, ticket);
                    guard.unlock();
                    m_requestCompleted.notify_all();
                    return SlotResult::Canceled;
                }

                if (!state.Waiting.empty() && state.Waiting.front() == ticket &&
                    state.Active < state.Limit &&
                    state.RequestIds.TryAllocate(requestId))
                {
                    state.Waiting.pop_front();
                    state.Active++;
                    generation = state.Generation;

                    guard.unlock();

                    // The next in line may also fit.
                    m_requestCompleted.notify_all();
                    return SlotResult::Acquired;
                }

                m_requestCompleted.wait_for(guard, std::chrono::milliseconds(250));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return SlotResult::Failed;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ReleaseTransactionSlot(
        uint32_t const muid,
        uint8_t const requestId,
        uint64_t const generation) noexcept
    {
        try
        {
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const peer = m_peers.find(muid);

                if (peer != m_peers.end() && peer->second.Generation == generation)
                {
                    if (peer->second.Active > 0)
                    {
                        peer->second.Active--;
                    }

                    peer->second.RequestIds.Release(requestId);
                }
            }

            m_requestCompleted.notify_all();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::SendTransactionMessages(
        foundation::Collections::IVector<midi2::MidiMessage64> const& messages,
        uint64_t const key) noexcept
    {
        try
        {
            if (messages == nullptr || messages.Size() == 0)
            {
                return false;
            }

            auto group = winrt::single_threaded_vector<midi2::MidiMessage64>();

            for (auto const& message : messages)
            {
                group.Append(message);

                auto const status = (message.Word0() >> 20) & 0x0F;

                // A complete or an end packet closes one system exclusive message.
                if (status != 0x0 && status != 0x3)
                {
                    continue;
                }

                if (!Send(group))
                {
                    return false;
                }

                group = winrt::single_threaded_vector<midi2::MidiMessage64>();

                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                // The device already answered, or the session closed. The rest isn't wanted.
                if (!m_isOpen || entry == m_pendingRequests.end() || entry->second.IsComplete)
                {
                    return true;
                }
            }

            if (group.Size() > 0)
            {
                return Send(group);
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    ci::MidiPropertyExchangeResponse MidiCapabilityInquirySession::RunPropertyTransaction(
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiCapabilityInquiryMessageType const requestType,
        ci::MidiCapabilityInquiryMessageType const expectedReply,
        json::JsonObject const& header,
        foundation::Collections::IIterable<uint8_t> const& body) noexcept
    {
        try
        {
            auto const destinationValue = destinationMuid.AsCombined28BitValue();

            // This SDK doesn't take part in flow control, so a request that asks for it is
            // refused before anything is sent.
            if (header.HasKey(winrt::hstring{ FlowControlKey }))
            {
                auto const flowControl = header.Lookup(winrt::hstring{ FlowControlKey });

                if (flowControl != nullptr &&
                    flowControl.ValueType() == json::JsonValueType::Boolean &&
                    flowControl.GetBoolean())
                {
                    return FailedPropertyResponse();
                }
            }

            EnsurePropertyExchangeCapabilities(destinationMuid);

            uint8_t requestId{ 0 };
            uint64_t generation{ 0 };

            switch (AcquireTransactionSlot(destinationValue, requestId, generation))
            {
            case SlotResult::Acquired:
                break;

            case SlotResult::Canceled:
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::Canceled, destinationMuid, 0);

            default:
                return FailedPropertyResponse();
            }

            auto releaseSlot = wil::scope_exit([&]() noexcept
            {
                ReleaseTransactionSlot(destinationValue, requestId, generation);
            });

            PendingRequest request{};

            request.ExpectedReply = expectedReply;
            request.DestinationMuid = destinationValue;
            request.RequestId = requestId;
            request.HasRequestId = true;
            request.OriginalType = static_cast<uint8_t>(requestType);
            request.Resource = SafeGetNamedString(header, ResourceKey);

            uint64_t key{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                key = TransactionKeyBase | (m_nextTicket++ & 0x3FFFFFFFFFFFFFFFull);

                while (m_pendingRequests.find(key) != m_pendingRequests.end())
                {
                    key = TransactionKeyBase | ((key + 1) & 0x3FFFFFFFFFFFFFFFull);
                }

                request.Deadline = ::WindowsMidiServicesCapabilityInquiry::AddMillisecondsSaturating(
                    NowMilliseconds(), ResponseTimeoutMilliseconds());

                m_pendingRequests[key] = request;
            }

            auto removeRequest = wil::scope_exit([&]() noexcept
            {
                RemoveRequest(key);
            });

            auto const messages = MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                Group(),
                requestType,
                m_sourceMuid,
                destinationMuid,
                requestId,
                header,
                body,
                MaximumSystemExclusiveSizeFor(destinationValue));

            if (!SendTransactionMessages(messages, key))
            {
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::Failed, destinationMuid, requestId);
            }

            {
                // A long request takes time to send. The wait for the reply starts when it's out.
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end() && !entry->second.IsComplete)
                {
                    entry->second.Deadline = (std::max)(entry->second.Deadline,
                        ::WindowsMidiServicesCapabilityInquiry::AddMillisecondsSaturating(
                            NowMilliseconds(), ResponseTimeoutMilliseconds()));
                }
            }

            (void)WaitForTransaction(key);

            PendingRequest completed{};
            bool found{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end())
                {
                    completed = entry->second;
                    found = true;
                }
            }

            if (!found)
            {
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::Canceled, destinationMuid, requestId);
            }

            switch (completed.Outcome)
            {
            case TransactionOutcome::Answered:
                return BuildPropertyResponse(completed, false);

            case TransactionOutcome::Canceled:
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::Canceled, destinationMuid, requestId);

            case TransactionOutcome::InvalidResponse:
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse, destinationMuid, requestId);

            case TransactionOutcome::TooLarge:
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::Failed, destinationMuid, requestId);

            case TransactionOutcome::TimedOut:
            case TransactionOutcome::Pending:
            default:
                return PropertyResponseWithStatus(ci::MidiCapabilityInquiryStatus::NoResponse, destinationMuid, requestId);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return FailedPropertyResponse();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::SendNegativeAcknowledgment(
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiCapabilityInquiryMessageType const originalType,
        uint8_t const statusCode,
        uint8_t const requestId) noexcept
    {
        try
        {
            if (destinationMuid == nullptr)
            {
                return;
            }

            auto details = winrt::single_threaded_vector<uint8_t>({ requestId, 0, 0, 0, 0 });

            (void)Send(MidiCapabilityInquiryMessageBuilder::InternalBuildAcknowledgmentForReceiver(
                0,
                Group(),
                true,
                0x7F,
                m_sourceMuid,
                destinationMuid,
                originalType,
                statusCode,
                0,
                details,
                winrt::hstring{},
                MaximumSystemExclusiveSizeFor(destinationMuid.AsCombined28BitValue())));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::SendSubscriptionReplyStatus(
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const requestId,
        int32_t const status) noexcept
    {
        try
        {
            if (destinationMuid == nullptr)
            {
                return;
            }

            json::JsonObject replyHeader;
            replyHeader.SetNamedValue(winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(status));

            (void)Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                Group(),
                ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply,
                m_sourceMuid,
                destinationMuid,
                requestId,
                replyHeader,
                nullptr,
                MaximumSystemExclusiveSizeFor(destinationMuid.AsCombined28BitValue())));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::TryCollectSubscriptionMessage(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        namespace transaction = ::WindowsMidiServicesCapabilityInquiry;

        try
        {
            if (message.MessageType() != ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry ||
                !message.HasPropertyExchangeFields())
            {
                return false;
            }

            auto const sourceMuid = message.SourceMuid();
            auto const destinationMuid = message.DestinationMuid();

            // A subscription belongs to the pair of devices that set it up, so one sent to
            // everyone isn't ours to answer.
            if (sourceMuid == nullptr || destinationMuid == nullptr ||
                destinationMuid.AsCombined28BitValue() != m_sourceMuidValue)
            {
                return false;
            }

            auto const sourceValue = sourceMuid.AsCombined28BitValue();
            auto const requestId = message.RequestId();
            auto const key = (static_cast<uint64_t>(sourceValue) << 8) | requestId;
            auto const chunkNumber = message.ChunkNumber();
            auto const chunkCount = message.ChunkCount();
            bool const isLastChunk = chunkNumber == 0 || (chunkCount != 0 && chunkNumber >= chunkCount);

            winrt::hstring subscribeId{};

            if (chunkNumber == 1 && message.Header() != nullptr)
            {
                subscribeId = SafeGetNamedString(message.Header(), SubscribeIdKey);
            }

            std::vector<uint8_t> body{};

            if (message.Body() != nullptr)
            {
                for (auto const value : message.Body())
                {
                    body.push_back(value);
                }
            }

            PendingRequest finished{};
            bool complete{ false };
            int32_t replyStatus{ 0 };
            bool sendOutOfSequence{ false };
            std::vector<uint64_t> expired{};
            bool tableFull{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                // A device that stops halfway through an update shouldn't hold a slot for good.
                auto const now = NowMilliseconds();
                auto const wait = static_cast<uint64_t>(ResponseTimeoutMilliseconds());

                for (auto entry = m_incomingUpdates.begin(); entry != m_incomingUpdates.end();)
                {
                    if (entry->first != key && transaction::IsStalledTransfer(entry->second.LastChunkAt, now, wait))
                    {
                        expired.push_back(entry->first);
                        entry = m_incomingUpdates.erase(entry);
                    }
                    else
                    {
                        ++entry;
                    }
                }

                for (auto entry = m_unclaimedTransfers.begin(); entry != m_unclaimedTransfers.end();)
                {
                    if (entry->first != key && transaction::IsStalledTransfer(entry->second, now, wait))
                    {
                        expired.push_back(entry->first);
                        entry = m_unclaimedTransfers.erase(entry);
                    }
                    else
                    {
                        ++entry;
                    }
                }

                // A transfer the app said it would handle stays with the app to the end.
                if (auto const unclaimed = m_unclaimedTransfers.find(key); unclaimed != m_unclaimedTransfers.end())
                {
                    if (isLastChunk)
                    {
                        m_unclaimedTransfers.erase(unclaimed);
                    }
                    else
                    {
                        unclaimed->second = now;
                    }

                    return false;
                }

                auto update = m_incomingUpdates.find(key);

                if (update == m_incomingUpdates.end())
                {
                    if (m_handleUnclaimedSubscriptionsManually && chunkNumber == 1 &&
                        m_subscriptions.find(SubscriptionKey(sourceValue, subscribeId)) == m_subscriptions.end())
                    {
                        if (!isLastChunk && m_unclaimedTransfers.size() < MaximumIncomingSubscriptionTransfers)
                        {
                            m_unclaimedTransfers.insert_or_assign(key, now);
                        }

                        return false;
                    }

                    if (m_incomingUpdates.size() >= MaximumIncomingSubscriptionTransfers)
                    {
                        // Too many at once. The device is told to try later if this is the start
                        // of an update, and the rest of it is dropped.
                        tableFull = chunkNumber == 1;
                    }
                    else
                    {
                        update = m_incomingUpdates.try_emplace(key).first;
                        update->second.DestinationMuid = sourceValue;
                        update->second.RequestId = requestId;
                    }
                }

                if (update != m_incomingUpdates.end())
                {
                    auto& collected = update->second;
                    collected.LastChunkAt = now;

                    switch (collected.Chunks.Accept(chunkNumber, chunkCount, body.size(), transaction::MaximumPropertyTransferByteCount))
                    {
                    case transaction::ChunkAcceptance::More:
                    case transaction::ChunkAcceptance::Complete:
                        if (collected.Chunks.ChunksAccepted == 1)
                        {
                            collected.FirstMessage = message;
                        }

                        collected.Body.insert(collected.Body.end(), body.begin(), body.end());
                        collected.ChunksReceived = collected.Chunks.ChunksAccepted;
                        collected.ChunkCount = collected.Chunks.DeclaredCount;

                        if (collected.Chunks.IsFinished)
                        {
                            finished = collected;
                            complete = true;
                            m_incomingUpdates.erase(update);
                        }
                        break;

                    case transaction::ChunkAcceptance::Incomplete:
                        replyStatus = ResourceStatusIncomplete;
                        m_incomingUpdates.erase(update);
                        break;

                    case transaction::ChunkAcceptance::TooLarge:
                        replyStatus = ResourceStatusTooLarge;
                        m_incomingUpdates.erase(update);
                        break;

                    case transaction::ChunkAcceptance::OutOfSequence:
                    default:
                        sendOutOfSequence = true;
                        m_incomingUpdates.erase(update);
                        break;
                    }
                }
            }

            for (auto const expiredKey : expired)
            {
                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Subscription update stalled and was dropped", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingUInt32(static_cast<uint32_t>(expiredKey >> 8), "responder muid"),
                    TraceLoggingUInt8(static_cast<uint8_t>(expiredKey & 0xFF), "request id")
                );
            }

            if (tableFull)
            {
                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Too many subscription updates at once. Answered 343.", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingUInt32(sourceValue, "responder muid"),
                    TraceLoggingUInt8(requestId, "request id")
                );

                SendSubscriptionReplyStatus(sourceMuid, requestId, transaction::PropertyStatusTooManyRequests);
            }
            else if (complete)
            {
                CompleteIncomingUpdate(key, finished);
            }
            else if (replyStatus != 0)
            {
                SendSubscriptionReplyStatus(sourceMuid, requestId, replyStatus);
            }
            else if (sendOutOfSequence)
            {
                SendNegativeAcknowledgment(sourceMuid,
                    ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
                    transaction::NakStatusChunksOutOfSequence, requestId);
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquirySession::RefreshSubscriptionAsync(
        ci::MidiPropertySubscription subscription,
        winrt::hstring command)
    {
        try
        {
            auto lifetime = get_strong();

            co_await winrt::resume_background();

            if (subscription == nullptr || !m_isOpen)
            {
                co_return;
            }

            auto const response = RequestProperty(
                subscription.ResponderMuid(),
                MakeResourceHeader(subscription.Resource(), subscription.ResourceId()),
                nullptr,
                false);

            auto args = winrt::make_self<MidiPropertySubscriptionUpdatedEventArgs>();

            args->InternalSetSubscription(subscription);
            args->InternalSetCommand(command);
            args->InternalSetIsSubscriptionEnded(false);
            args->InternalSetUpdate(response);

            m_propertySubscriptionUpdatedEvent(*this, *args);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }


    // ---------------------------------------------------------------- discovery

    bool MidiCapabilityInquirySession::SendInvalidateMuid() noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            // While open, withdrawing the MUID retires it and the session carries on under a new
            // one. Closing withdraws it for good.
            if (m_isOpen)
            {
                return RetireLocalMuid(m_sourceMuidValue, true, Group());
            }

            try
            {
                return Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
                    0, Group(), m_sourceMuid, m_sourceMuid));
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }
        else
        {
            try
            {
                return Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
                    0, Group(), m_sourceMuid, m_sourceMuid));
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }
    }

    foundation::IAsyncOperation<foundation::Collections::IVectorView<ci::MidiCapabilityInquiryResponder>>
    MidiCapabilityInquirySession::DiscoverAsync() noexcept
    {
        return StartOperation([this] { return DiscoverInternalAsync(); });
    }

    foundation::IAsyncOperation<foundation::Collections::IVectorView<ci::MidiCapabilityInquiryResponder>>
    MidiCapabilityInquirySession::DiscoverInternalAsync()
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return EmptySnapshot<ci::MidiCapabilityInquiryResponder>();
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                RefreshDeclaredBlocks();

                auto const discovery = MidiCapabilityInquiryMessageBuilder::BuildDiscovery(
                    0,
                    Group(),
                    m_sourceMuid,
                    Identity(),
                    m_supportedCategories.load(),
                    m_receivableMaximumSystemExclusiveSize.load(),
                    0);

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    RememberSentLocked(PayloadFromPackets(discovery));

                    // M2-101-UM section 5.9.2: two replies with one MUID to this Discovery are
                    // two devices, not one device answering twice.
                    m_discoveryRoundIsOpen = true;
                    m_roundReplies.clear();
                    m_roundInvalidated.clear();
                }

                Send(discovery);
            }
            else
            {
                Send(MidiCapabilityInquiryMessageBuilder::BuildDiscovery(
                    0,
                    Group(),
                    m_sourceMuid,
                    Identity(),
                    m_supportedCategories.load(),
                    m_receivableMaximumSystemExclusiveSize.load(),
                    0));
            }

            // There is no way to know how many devices are out there, so this waits the whole
            // timeout rather than returning as soon as one answers.
            std::unique_lock<std::mutex> guard(m_lock);

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                m_requestCompleted.wait_for(
                    guard,
                    std::chrono::milliseconds(ResponseTimeoutMilliseconds()),
                    [this]() { return !m_isOpen; });

                m_discoveryRoundIsOpen = false;
                m_roundReplies.clear();
            }
            else
            {
                m_requestCompleted.wait_for(
                    guard,
                    std::chrono::milliseconds(m_responseTimeoutMilliseconds.load()),
                    [this]() { return !m_isOpen; });
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        co_return GetResponders();
    }


    // -------------------------------------------------------- property exchange

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiCapabilityInquiryStatus>
    MidiCapabilityInquirySession::RequestPropertyExchangeCapabilitiesAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        return StartOperation([&] { return RequestPropertyExchangeCapabilitiesInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiCapabilityInquiryStatus>
    MidiCapabilityInquirySession::RequestPropertyExchangeCapabilitiesInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return ci::MidiCapabilityInquiryStatus::Failed;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        co_return RequestPropertyExchangeCapabilities(destinationMuid);
    }

    _Use_decl_annotations_
    ci::MidiCapabilityInquiryStatus
    MidiCapabilityInquirySession::RequestPropertyExchangeCapabilities(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        try
        {
            if (destinationMuid == nullptr || !m_isOpen)
            {
                return ci::MidiCapabilityInquiryStatus::Failed;
            }

            auto const destinationValue = destinationMuid.AsCombined28BitValue();

            PendingRequest request{};

            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiryReply;
            request.DestinationMuid = destinationValue;

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry);
            }
            else
            {
                // Any NAK from the device ends the wait.
            }

            uint64_t key{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                key = reinterpret_cast<uint64_t>(this) ^ (static_cast<uint64_t>(destinationValue) << 8) ^ m_nextRequestId.load();

                while (m_pendingRequests.find(key) != m_pendingRequests.end())
                {
                    key++;
                }

                m_pendingRequests[key] = request;
            }

            auto const sent = Send(
                MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesInquiry(
                    0, Group(), m_sourceMuid, destinationMuid, 1,
                    MessageVersionFor(destinationValue)));

            if (!sent)
            {
                RemoveRequest(key);
                return ci::MidiCapabilityInquiryStatus::Failed;
            }

            auto const answered = WaitForRequest(key);

            ci::MidiCapabilityInquiryMessage reply{ nullptr };
            TransactionOutcome outcome{ TransactionOutcome::Pending };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end())
                {
                    reply = entry->second.FirstMessage;
                    outcome = entry->second.Outcome;
                }
            }

            RemoveRequest(key);

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                if (outcome == TransactionOutcome::Canceled)
                {
                    return ci::MidiCapabilityInquiryStatus::Canceled;
                }
            }
            else
            {
                UNREFERENCED_PARAMETER(outcome);
            }

            if (!answered || reply == nullptr)
            {
                return ci::MidiCapabilityInquiryStatus::NoResponse;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                return ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment;
            }

            // The count is the byte immediately after the common header.
            auto const data = reply.Data();

            if (data != nullptr && data.Size() > 13)
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const responder = m_responders.find(destinationValue);

                if (responder != m_responders.end())
                {
                    winrt::get_self<MidiCapabilityInquiryResponder>(responder->second)
                        ->InternalSetMaximumSimultaneousPropertyRequests(data.GetAt(13));
                }

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    // 0 isn't a usable count, so it's taken as 1, the least any device supports.
                    auto const [peer, added] = m_peers.try_emplace(destinationValue);

                    if (added)
                    {
                        peer->second.Generation = m_nextTicket++;
                    }

                    auto const limit = static_cast<uint8_t>(data.GetAt(13) & 0x7F);
                    peer->second.Limit = limit == 0 ? 1 : limit;

                    m_requestCompleted.notify_all();
                }
                else
                {
                    // The count is only reported.
                }
            }

            return ci::MidiCapabilityInquiryStatus::Success;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return ci::MidiCapabilityInquiryStatus::Failed;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::EnsurePropertyExchangeCapabilities(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        try
        {
            if (destinationMuid == nullptr || !m_isOpen)
            {
                return;
            }

            auto const destinationValue = destinationMuid.AsCombined28BitValue();

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // One request asks. Any others for the same device wait for its answer, so none of
                // them goes out before the device has said how many it can take.
                uint64_t generation{ 0 };

                {
                    std::unique_lock<std::mutex> guard(m_lock);

                    for (;;)
                    {
                        if (!m_isOpen)
                        {
                            return;
                        }

                        auto const [peer, added] = m_peers.try_emplace(destinationValue);

                        if (added)
                        {
                            peer->second.Generation = m_nextTicket++;
                        }

                        if (peer->second.Capabilities == PeerState::CapabilitiesState::Done)
                        {
                            return;
                        }

                        if (peer->second.Capabilities == PeerState::CapabilitiesState::NotAsked)
                        {
                            peer->second.Capabilities = PeerState::CapabilitiesState::Asking;
                            generation = peer->second.Generation;
                            m_propertyExchangeCapabilitiesAsked.insert(destinationValue);
                            break;
                        }

                        m_requestCompleted.wait_for(guard, std::chrono::milliseconds(100));
                    }
                }

                // Whatever the outcome, it is asked only once.
                RequestPropertyExchangeCapabilities(destinationMuid);

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const peer = m_peers.find(destinationValue);

                    if (peer != m_peers.end() && peer->second.Generation == generation)
                    {
                        peer->second.Capabilities = PeerState::CapabilitiesState::Done;
                    }
                }

                m_requestCompleted.notify_all();
                return;
            }
            else
            {
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (!m_propertyExchangeCapabilitiesAsked.insert(destinationValue).second)
                    {
                        return;
                    }
                }

                // A device which does not answer is still asked only once. Plenty of devices in the
                // field skip this reply and answer everything else, and refusing to talk to them would
                // be a worse outcome than a single unanswered inquiry.
                RequestPropertyExchangeCapabilities(destinationMuid);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    ci::MidiPropertyExchangeResponse MidiCapabilityInquirySession::BuildPropertyResponse(
        PendingRequest const& request,
        bool const timedOut) noexcept
    {
        winrt::com_ptr<MidiPropertyExchangeResponse> response;
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                response = winrt::make_self<MidiPropertyExchangeResponse>();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return FailedPropertyResponse();
            }
        }
        else
        {
            response = winrt::make_self<MidiPropertyExchangeResponse>();
        }

        try
        {
            response->InternalSetRequestId(request.RequestId);

            if (timedOut || request.FirstMessage == nullptr)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                return *response;
            }

            auto const& message = request.FirstMessage;

            response->InternalSetResponderMuid(message.SourceMuid());

            if (message.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                response->InternalSetNakStatusCode(message.StatusCode());
                response->InternalSetNakStatusMessage(message.StatusMessage());

                return *response;
            }

            auto const header = message.Header();

            response->InternalSetHeader(header);
            response->InternalSetHeaderText(message.HeaderText());
            response->InternalSetChunkCount(request.ChunkCount == 0 ? request.ChunksReceived : request.ChunkCount);

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // A reply must say how the request went. A subscription update carries no status
                // and is taken as delivered.
                int64_t resourceStatus{ ResourceStatusOk };
                bool const hasStatus = TryGetNamedInteger(header, StatusKey,
                    static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX), resourceStatus);
                bool const isReply = IsPropertyExchangeReply(message.MessageType());

                if (!hasStatus)
                {
                    resourceStatus = isReply ? 0 : ResourceStatusOk;
                }

                response->InternalSetResourceStatus(static_cast<int32_t>(resourceStatus));

                auto body = winrt::single_threaded_vector<uint8_t>();

                for (auto const value : request.Body)
                {
                    body.Append(value);
                }

                response->InternalSetBody(body);

                auto resource = SafeGetNamedString(header, ResourceKey);

                if (resource.empty())
                {
                    resource = request.Resource;
                }

                auto const mediaDefaults = native::ResourceMediaDefaultsFor(winrt::to_string(resource).c_str());

                auto mediaType = SafeGetNamedString(header, MediaTypeKey);

                if (mediaType.empty())
                {
                    mediaType = winrt::to_hstring(mediaDefaults.MediaType);
                }

                response->InternalSetMediaType(mediaType);

                int64_t cacheTime{ 0 };

                if (TryGetNamedInteger(header, CacheTimeKey, 0.0, 9007199254740991.0, cacheTime))
                {
                    response->InternalSetCacheTime(static_cast<uint64_t>(cacheTime));
                }

                // Text and JSON come only from data this SDK can decode, in a media type that is
                // text. Anything else keeps only the raw bytes.
                auto const encoding = SafeGetNamedString(header, MutualEncodingKey);
                std::vector<uint8_t> decoded{};

                if (!request.Body.empty() &&
                    IsTextMediaType(mediaType) &&
                    TryDecodePropertyData(encoding, request.Body, decoded))
                {
                    winrt::hstring const bodyText = winrt::to_hstring(std::string_view{
                        reinterpret_cast<char const*>(decoded.data()), decoded.size() });

                    response->InternalSetBodyAsText(bodyText);

                    if (IsJsonMediaType(mediaType))
                    {
                        json::JsonValue parsed{ nullptr };

                        if (json::JsonValue::TryParse(bodyText, parsed))
                        {
                            response->InternalSetBodyAsJson(parsed);
                        }
                    }
                }

                if (isReply && !hasStatus)
                {
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                }
                else if (native::IsSuccessfulPropertyExchangeReplyStatus(resourceStatus))
                {
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);
                }
                else
                {
                    // The device answered and declined. Its own message, when it sent one, says why.
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                    response->InternalSetNakStatusMessage(SafeGetNamedString(header, MessageKey));
                }
            }
            else
            {
                auto const resourceStatus = static_cast<int32_t>(
                    SafeGetNamedNumber(header, StatusKey, ResourceStatusOk));

                response->InternalSetResourceStatus(resourceStatus);

                auto body = winrt::single_threaded_vector<uint8_t>();

                for (auto const value : request.Body)
                {
                    body.Append(value);
                }

                response->InternalSetBody(body);

                // A device may say it encoded the data. Nothing here decodes those, so the text and
                // the parsed forms are left empty rather than filled with something wrong.
                auto const encoding = SafeGetNamedString(header, MutualEncodingKey);
                auto const isPlainText = encoding.empty() || encoding == L"ASCII";

                if (isPlainText && !request.Body.empty())
                {
                    std::wstring text{};
                    text.reserve(request.Body.size());

                    for (auto const value : request.Body)
                    {
                        text.push_back(static_cast<wchar_t>(value));
                    }

                    winrt::hstring const bodyText{ text };

                    response->InternalSetBodyAsText(bodyText);

                    json::JsonValue parsed{ nullptr };

                    if (json::JsonValue::TryParse(bodyText, parsed))
                    {
                        response->InternalSetBodyAsJson(parsed);
                    }
                }

                if (resourceStatus == ResourceStatusOk)
                {
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);
                }
                else
                {
                    // The device answered and declined. Its own message, when it sent one, says why.
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                    response->InternalSetNakStatusMessage(SafeGetNamedString(header, MessageKey));
                }
            }
        }
        catch (...)
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                auto const error = LOG_CAUGHT_EXCEPTION();
                response->InternalSetStatus(error == E_OUTOFMEMORY
                    ? ci::MidiCapabilityInquiryStatus::Failed
                    : ci::MidiCapabilityInquiryStatus::InvalidResponse);
            }
            else
            {
                LOG_CAUGHT_EXCEPTION();
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
            }
        }

        return *response;
    }

    _Use_decl_annotations_
    ci::MidiPropertyExchangeResponse MidiCapabilityInquirySession::RequestProperty(
        ci::MidiUniqueId const& destinationMuid,
        json::JsonObject const& header,
        foundation::Collections::IIterable<uint8_t> const& body,
        bool const isSet) noexcept
    {
        try
        {
            if (destinationMuid == nullptr || header == nullptr || !m_isOpen)
            {
                auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                return *failed;
            }

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return RunPropertyTransaction(
                    destinationMuid,
                    isSet
                        ? ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiry
                        : ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry,
                    isSet
                        ? ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply
                        : ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply,
                    header,
                    body);
            }
            else
            {
                EnsurePropertyExchangeCapabilities(destinationMuid);

                auto const destinationValue = destinationMuid.AsCombined28BitValue();
                auto const requestId = NextRequestId();

                PendingRequest request{};

                request.ExpectedReply = isSet
                    ? ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply
                    : ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply;

                request.DestinationMuid = destinationValue;
                request.RequestId = requestId;

                uint64_t key{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    key = (static_cast<uint64_t>(destinationValue) << 8) | requestId;

                    while (m_pendingRequests.find(key) != m_pendingRequests.end())
                    {
                        key += 0x100000000ull;
                    }

                    m_pendingRequests[key] = request;
                }

                auto const messages = MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                    0,
                    Group(),
                    isSet
                        ? ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiry
                        : ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry,
                    m_sourceMuid,
                    destinationMuid,
                    requestId,
                    header,
                    body,
                    MaximumSystemExclusiveSizeFor(destinationValue));

                if (!Send(messages))
                {
                    RemoveRequest(key);

                    auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                    failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                    failed->InternalSetRequestId(requestId);

                    return *failed;
                }

                auto const answered = WaitForRequest(key);

                PendingRequest completed{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_pendingRequests.find(key);

                    if (entry != m_pendingRequests.end())
                    {
                        completed = entry->second;
                    }
                }

                RemoveRequest(key);

                return BuildPropertyResponse(completed, !answered);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return FailedPropertyResponse();
            }
            else
            {
                auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);

                return *failed;
            }
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiPropertyExchangeResponse>
    MidiCapabilityInquirySession::GetPropertyDataAsync(
        ci::MidiUniqueId const& destinationMuid,
        json::JsonObject const& header) noexcept
    {
        return StartOperation([&] { return RequestPropertyInternalAsync(destinationMuid, header, nullptr, false); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiPropertyExchangeResponse>
    MidiCapabilityInquirySession::RequestPropertyInternalAsync(
        ci::MidiUniqueId destinationMuid,
        json::JsonObject header,
        foundation::Collections::IIterable<uint8_t> body,
        bool isSet)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return FailedPropertyResponse();
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        co_return RequestProperty(destinationMuid, header, body, isSet);
    }

    _Use_decl_annotations_
    ci::MidiPropertyExchangeResponse MidiCapabilityInquirySession::SendSubscriptionCommand(
        ci::MidiUniqueId const& destinationMuid,
        json::JsonObject const& header) noexcept
    {
        try
        {
            if (destinationMuid == nullptr || header == nullptr || !m_isOpen)
            {
                auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                return *failed;
            }

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return RunPropertyTransaction(
                    destinationMuid,
                    ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
                    ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply,
                    header,
                    nullptr);
            }
            else
            {
                EnsurePropertyExchangeCapabilities(destinationMuid);

                auto const destinationValue = destinationMuid.AsCombined28BitValue();
                auto const requestId = NextRequestId();

                PendingRequest request{};

                request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply;
                request.DestinationMuid = destinationValue;
                request.RequestId = requestId;

                uint64_t key{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    key = (static_cast<uint64_t>(destinationValue) << 8) | requestId;

                    while (m_pendingRequests.find(key) != m_pendingRequests.end())
                    {
                        key += 0x100000000ull;
                    }

                    m_pendingRequests[key] = request;
                }

                auto const messages = MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                    0,
                    Group(),
                    ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
                    m_sourceMuid,
                    destinationMuid,
                    requestId,
                    header,
                    nullptr,
                    MaximumSystemExclusiveSizeFor(destinationValue));

                if (!Send(messages))
                {
                    RemoveRequest(key);

                    auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                    failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                    failed->InternalSetRequestId(requestId);

                    return *failed;
                }

                auto const answered = WaitForRequest(key);

                PendingRequest completed{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_pendingRequests.find(key);

                    if (entry != m_pendingRequests.end())
                    {
                        completed = entry->second;
                    }
                }

                RemoveRequest(key);

                return BuildPropertyResponse(completed, !answered);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return FailedPropertyResponse();
            }
            else
            {
                auto failed = winrt::make_self<MidiPropertyExchangeResponse>();
                failed->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);

                return *failed;
            }
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiPropertySubscription>
    MidiCapabilityInquirySession::SubscribeAsync(
        ci::MidiUniqueId const& destinationMuid,
        winrt::hstring const& resource,
        winrt::hstring const& resourceId) noexcept
    {
        return StartOperation([&] { return SubscribeInternalAsync(destinationMuid, resource, resourceId); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiPropertySubscription>
    MidiCapabilityInquirySession::SubscribeInternalAsync(
        ci::MidiUniqueId destinationMuid,
        winrt::hstring resource,
        winrt::hstring resourceId)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiPropertySubscription> subscription;
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                subscription = winrt::make_self<MidiPropertySubscription>();
                subscription->InternalSetResponderMuid(destinationMuid);
                subscription->InternalSetResource(resource);
                subscription->InternalSetResourceId(resourceId);
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (!subscription)
                {
                    co_return nullptr;
                }
                subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *subscription;
            }
        }
        else
        {
            co_await winrt::resume_background();

            subscription = winrt::make_self<MidiPropertySubscription>();

            subscription->InternalSetResponderMuid(destinationMuid);
            subscription->InternalSetResource(resource);
            subscription->InternalSetResourceId(resourceId);
        }

        try
        {
            if (destinationMuid == nullptr || resource.empty())
            {
                subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *subscription;
            }

            json::JsonObject header;

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // M2-103-UM puts command first in a subscription header.
                header.SetNamedValue(
                    winrt::hstring{ CommandKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ CommandStart }));

                header.SetNamedValue(winrt::hstring{ ResourceKey }, json::JsonValue::CreateStringValue(resource));

                if (!resourceId.empty())
                {
                    header.SetNamedValue(winrt::hstring{ ResourceIdKey }, json::JsonValue::CreateStringValue(resourceId));
                }
            }
            else
            {
                header.SetNamedValue(winrt::hstring{ ResourceKey }, json::JsonValue::CreateStringValue(resource));

                if (!resourceId.empty())
                {
                    header.SetNamedValue(winrt::hstring{ ResourceIdKey }, json::JsonValue::CreateStringValue(resourceId));
                }

                header.SetNamedValue(
                    winrt::hstring{ CommandKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ CommandStart }));
            }

            auto const response = SendSubscriptionCommand(destinationMuid, header);

            if (response == nullptr)
            {
                subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *subscription;
            }

            subscription->InternalSetStatus(response.Status());
            subscription->InternalSetResourceStatus(response.ResourceStatus());

            if (response.Status() != ci::MidiCapabilityInquiryStatus::Success ||
                response.ResourceStatus() != 200)
            {
                co_return *subscription;
            }

            // The identifier the device assigned is the only way to match its updates back to
            // this subscription, so a device that accepted without giving one cannot be tracked.
            winrt::hstring assigned{};

            if (response.Header() != nullptr)
            {
                assigned = response.Header().GetNamedString(winrt::hstring{ SubscribeIdKey }, L"");
            }

            if (assigned.empty())
            {
                subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *subscription;
            }

            subscription->InternalSetSubscribeId(assigned);

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // An ID a device can't send back intact, or one already naming another live
                // subscription with it, can't be used to match updates.
                if (!::WindowsMidiServicesCapabilityInquiry::IsUsableAssignedSubscribeId(assigned.c_str(), assigned.size()))
                {
                    subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                    co_return *subscription;
                }

                auto key = SubscriptionKey(destinationMuid.AsCombined28BitValue(), assigned);
                bool added{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    added = m_subscriptions.try_emplace(std::move(key), *subscription).second;
                }

                if (added)
                {
                    subscription->InternalSetIsActive(true);
                }
                else
                {
                    subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                }
            }
            else
            {
                subscription->InternalSetIsActive(true);

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    m_subscriptions.insert_or_assign(
                        SubscriptionKey(destinationMuid.AsCombined28BitValue(), assigned), *subscription);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            subscription->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
        }

        co_return *subscription;
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<bool> MidiCapabilityInquirySession::UnsubscribeAsync(
        ci::MidiPropertySubscription const& subscription) noexcept
    {
        return StartOperation([&] { return UnsubscribeInternalAsync(subscription); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<bool> MidiCapabilityInquirySession::UnsubscribeInternalAsync(
        ci::MidiPropertySubscription subscription)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return false;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            if (subscription == nullptr ||
                subscription.ResponderMuid() == nullptr ||
                subscription.SubscribeId().empty())
            {
                co_return false;
            }

            auto const muidValue = subscription.ResponderMuid().AsCombined28BitValue();
            auto const key = SubscriptionKey(muidValue, subscription.SubscribeId());

            {
                std::lock_guard<std::mutex> guard(m_lock);
                m_subscriptions.erase(key);
            }

            // Marked dead before the exchange rather than after: the application asked for it to
            // stop, and an update arriving while the end is in flight is no longer wanted.
            winrt::get_self<MidiPropertySubscription>(subscription)->InternalSetIsActive(false);

            json::JsonObject header;

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                header.SetNamedValue(
                    winrt::hstring{ CommandKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ CommandEnd }));

                header.SetNamedValue(
                    winrt::hstring{ SubscribeIdKey },
                    json::JsonValue::CreateStringValue(subscription.SubscribeId()));

                header.SetNamedValue(
                    winrt::hstring{ EndedByKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ EndedByInitiator }));
            }
            else
            {
                header.SetNamedValue(
                    winrt::hstring{ SubscribeIdKey },
                    json::JsonValue::CreateStringValue(subscription.SubscribeId()));

                header.SetNamedValue(
                    winrt::hstring{ CommandKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ CommandEnd }));
            }

            auto const response = SendSubscriptionCommand(subscription.ResponderMuid(), header);

            if (response == nullptr)
            {
                co_return false;
            }

            co_return response.Status() == ci::MidiCapabilityInquiryStatus::Success;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return false;
        }
    }

    foundation::Collections::IVectorView<ci::MidiPropertySubscription>
    MidiCapabilityInquirySession::GetSubscriptions() noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return Snapshot(m_lock, m_subscriptions);
            }
            else
            {
                auto results = winrt::single_threaded_vector<ci::MidiPropertySubscription>();

                try
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    for (auto const& entry : m_subscriptions)
                    {
                        results.Append(entry.second);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                return results.GetView();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptySnapshot<ci::MidiPropertySubscription>();
        }
    }

    void MidiCapabilityInquirySession::EndAllSubscriptions() noexcept
    {
        try
        {
            std::map<std::wstring, ci::MidiPropertySubscription> held{};

            {
                std::lock_guard<std::mutex> guard(m_lock);
                held.swap(m_subscriptions);
            }

            for (auto const& entry : held)
            {
                auto const& subscription = entry.second;

                winrt::get_self<MidiPropertySubscription>(subscription)->InternalSetIsActive(false);

                if (subscription.ResponderMuid() == nullptr || subscription.SubscribeId().empty())
                {
                    continue;
                }

                json::JsonObject header;

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    header.SetNamedValue(
                        winrt::hstring{ CommandKey },
                        json::JsonValue::CreateStringValue(winrt::hstring{ CommandEnd }));

                    header.SetNamedValue(
                        winrt::hstring{ SubscribeIdKey },
                        json::JsonValue::CreateStringValue(subscription.SubscribeId()));

                    header.SetNamedValue(
                        winrt::hstring{ EndedByKey },
                        json::JsonValue::CreateStringValue(winrt::hstring{ EndedByInitiator }));
                }
                else
                {
                    header.SetNamedValue(
                        winrt::hstring{ SubscribeIdKey },
                        json::JsonValue::CreateStringValue(subscription.SubscribeId()));

                    header.SetNamedValue(
                        winrt::hstring{ CommandKey },
                        json::JsonValue::CreateStringValue(winrt::hstring{ CommandEnd }));
                }

                // Sent without waiting for the reply. This runs from Close, and waiting out a
                // timeout per subscription would stall whatever is shutting the session down.
                (void)Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                    0,
                    Group(),
                    ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
                    m_sourceMuid,
                    subscription.ResponderMuid(),
                    NextRequestId(),
                    header,
                    nullptr,
                    MaximumSystemExclusiveSizeFor(subscription.ResponderMuid().AsCombined28BitValue())));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiPropertyExchangeResponse>
    MidiCapabilityInquirySession::SetPropertyDataAsync(
        ci::MidiUniqueId const& destinationMuid,
        json::JsonObject const& header,
        foundation::Collections::IIterable<uint8_t> const& body) noexcept
    {
        return StartOperation([&] { return RequestPropertyInternalAsync(destinationMuid, header, body, true); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiResourceList> MidiCapabilityInquirySession::GetResourceListAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        return StartOperation([&] { return GetResourceListInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiResourceList> MidiCapabilityInquirySession::GetResourceListInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return nullptr;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            auto const response = RequestProperty(
                destinationMuid, MakeResourceHeader(ResourceResourceList, L""), nullptr, false);

            if (response == nullptr)
            {
                co_return nullptr;
            }

            if (response.Status() != ci::MidiCapabilityInquiryStatus::Success)
            {
                co_return nullptr;
            }

            auto const parsed = response.BodyAsJson();

            if (parsed == nullptr || parsed.ValueType() != json::JsonValueType::Array)
            {
                co_return nullptr;
            }

            co_return ci::MidiResourceList::FromJson(parsed.GetArray());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return nullptr;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiDeviceInfo> MidiCapabilityInquirySession::GetDeviceInfoAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        return StartOperation([&] { return GetDeviceInfoInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiDeviceInfo> MidiCapabilityInquirySession::GetDeviceInfoInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return nullptr;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            auto const response = RequestProperty(
                destinationMuid, MakeResourceHeader(ResourceDeviceInfo, L""), nullptr, false);

            if (response == nullptr)
            {
                co_return nullptr;
            }

            if (response.Status() != ci::MidiCapabilityInquiryStatus::Success)
            {
                co_return nullptr;
            }

            auto const parsed = response.BodyAsJson();

            if (parsed == nullptr || parsed.ValueType() != json::JsonValueType::Object)
            {
                co_return nullptr;
            }

            co_return ci::MidiDeviceInfo::FromJson(parsed.GetObject());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return nullptr;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiChannelList> MidiCapabilityInquirySession::GetChannelListAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        return StartOperation([&] { return GetChannelListInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiChannelList> MidiCapabilityInquirySession::GetChannelListInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return nullptr;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            auto const response = RequestProperty(
                destinationMuid, MakeResourceHeader(ResourceChannelList, L""), nullptr, false);

            if (response == nullptr)
            {
                co_return nullptr;
            }

            if (response.Status() != ci::MidiCapabilityInquiryStatus::Success)
            {
                co_return nullptr;
            }

            auto const parsed = response.BodyAsJson();

            if (parsed == nullptr || parsed.ValueType() != json::JsonValueType::Array)
            {
                co_return nullptr;
            }

            co_return ci::MidiChannelList::FromJson(parsed.GetArray());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return nullptr;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProgramList> MidiCapabilityInquirySession::GetProgramListPageAsync(
        ci::MidiUniqueId const& destinationMuid,
        winrt::hstring const& resourceId,
        uint32_t offset,
        uint32_t limit) noexcept
    {
        return StartOperation([&] { return GetProgramListPageInternalAsync(destinationMuid, resourceId, offset, limit); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProgramList> MidiCapabilityInquirySession::GetProgramListPageInternalAsync(
        ci::MidiUniqueId destinationMuid,
        winrt::hstring resourceId,
        uint32_t offset,
        uint32_t limit)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return nullptr;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            auto header = MakeResourceHeader(ResourceProgramList, resourceId);

            if (header == nullptr)
            {
                co_return nullptr;
            }

            // Paging needs both keys or neither, so they are written together.
            header.SetNamedValue(
                winrt::hstring{ OffsetKey }, json::JsonValue::CreateNumberValue(offset));

            header.SetNamedValue(
                winrt::hstring{ LimitKey }, json::JsonValue::CreateNumberValue(limit));

            auto const response = RequestProperty(destinationMuid, header, nullptr, false);

            if (response == nullptr)
            {
                co_return nullptr;
            }

            if (response.Status() != ci::MidiCapabilityInquiryStatus::Success)
            {
                co_return nullptr;
            }

            auto const parsed = response.BodyAsJson();

            if (parsed == nullptr || parsed.ValueType() != json::JsonValueType::Array)
            {
                co_return nullptr;
            }

            auto const page = ci::MidiProgramList::FromJson(parsed.GetArray());

            if (page == nullptr)
            {
                co_return nullptr;
            }

            page.Offset(offset);

            // The total is in the reply header rather than in the resource, and a device which
            // sends its whole list at once does not report one.
            auto const total = static_cast<uint32_t>(
                SafeGetNamedNumber(response.Header(), TotalCountKey, 0));

            page.TotalCount(total);

            co_return page;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return nullptr;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProgramList> MidiCapabilityInquirySession::GetProgramListAsync(
        ci::MidiUniqueId const& destinationMuid,
        winrt::hstring const& resourceId) noexcept
    {
        return StartOperation([&] { return GetProgramListInternalAsync(destinationMuid, resourceId); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProgramList> MidiCapabilityInquirySession::GetProgramListInternalAsync(
        ci::MidiUniqueId destinationMuid,
        winrt::hstring resourceId)
    {
        auto lifetime = get_strong();

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                co_return nullptr;
            }
        }
        else
        {
            co_await winrt::resume_background();
        }

        try
        {
            ci::MidiProgramList whole{ nullptr };

            uint32_t offset{ 0 };

            for (uint32_t page = 0; page < MaximumPages; page++)
            {
                auto const thisPage = co_await GetProgramListPageInternalAsync(
                    destinationMuid, resourceId, offset, DefaultPageSize);

                if (thisPage == nullptr)
                {
                    break;
                }

                if (whole == nullptr)
                {
                    whole = thisPage;
                }
                else
                {
                    for (auto const& entry : thisPage.Entries())
                    {
                        whole.Entries().Append(entry);
                    }

                    if (thisPage.TotalCount() > whole.TotalCount())
                    {
                        whole.TotalCount(thisPage.TotalCount());
                    }
                }

                auto const received = thisPage.Entries().Size();

                // A device which answers with nothing has nothing more to give, whatever it said
                // the total was. Without this a wrong total would page forever.
                if (received == 0)
                {
                    break;
                }

                offset += received;

                if (whole.TotalCount() == 0 || offset >= whole.TotalCount())
                {
                    break;
                }
            }

            if (whole != nullptr)
            {
                // What comes back is the whole list, so it starts at the beginning and there is
                // nothing after it.
                whole.Offset(0);

                if (whole.TotalCount() < whole.Entries().Size())
                {
                    whole.TotalCount(whole.Entries().Size());
                }
            }

            co_return whole;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return nullptr;
        }
    }


    // ---------------------------------------------------------------- profiles

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileInquiryResponse> MidiCapabilityInquirySession::GetProfilesAsync(
        ci::MidiUniqueId const& destinationMuid,
        uint8_t deviceId) noexcept
    {
        return StartOperation([&] { return GetProfilesInternalAsync(destinationMuid, deviceId); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileInquiryResponse> MidiCapabilityInquirySession::GetProfilesInternalAsync(
        ci::MidiUniqueId destinationMuid,
        uint8_t deviceId)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiProfileInquiryResponse> response;
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                response = winrt::make_self<MidiProfileInquiryResponse>();
                response->InternalSetDeviceId(deviceId);
                response->InternalSetResponderMuid(destinationMuid);
                co_await winrt::resume_background();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (!response)
                {
                    co_return nullptr;
                }
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }
        }
        else
        {
            co_await winrt::resume_background();

            response = winrt::make_self<MidiProfileInquiryResponse>();

            response->InternalSetDeviceId(deviceId);
            response->InternalSetResponderMuid(destinationMuid);
        }

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            RunDirectProfileInquiry(destinationMuid, deviceId, *response);
            co_return *response;
        }
        else
        {
            try
            {
                if (destinationMuid == nullptr || !m_isOpen)
                {
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                    co_return *response;
                }

                auto const destinationValue = destinationMuid.AsCombined28BitValue();

                PendingRequest request{};

                request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply;
                request.DestinationMuid = destinationValue;
                request.DeviceId = deviceId;

                uint64_t key{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    key = (static_cast<uint64_t>(destinationValue) << 8) | deviceId | 0x8000000000000000ull;

                    while (m_pendingRequests.find(key) != m_pendingRequests.end())
                    {
                        key++;
                    }

                    m_pendingRequests[key] = request;
                }

                auto const sent = Send(MidiCapabilityInquiryMessageBuilder::BuildProfileInquiry(
                    0, Group(), deviceId, m_sourceMuid, destinationMuid));

                if (!sent)
                {
                    RemoveRequest(key);

                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                    co_return *response;
                }

                auto const answered = WaitForRequest(key);

                ci::MidiCapabilityInquiryMessage reply{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_pendingRequests.find(key);

                    if (entry != m_pendingRequests.end())
                    {
                        reply = entry->second.FirstMessage;
                    }
                }

                RemoveRequest(key);

                if (!answered || reply == nullptr)
                {
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                    co_return *response;
                }

                if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
                {
                    response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                    co_return *response;
                }

                response->InternalSetProfiles(reply.EnabledProfiles(), reply.DisabledProfiles());
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

                co_return *response;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();

                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RunDirectProfileInquiry(
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const deviceId,
        MidiProfileInquiryResponse& response) noexcept
    {
        try
        {
            response.InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);

            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || !m_isOpen)
            {
                return;
            }

            PendingRequest request{};

            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply;
            request.DestinationMuid = destinationMuid.AsCombined28BitValue();
            request.DeviceId = deviceId;
            request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileInquiry);

            auto const finished = RunProfileExchange(request, DirectProfileInquiryKeyTag | deviceId,
                MidiCapabilityInquiryMessageBuilder::BuildProfileInquiry(0, Group(), deviceId, m_sourceMuid, destinationMuid));

            if (!finished.has_value())
            {
                return;
            }

            if (finished->Outcome == TransactionOutcome::Canceled)
            {
                response.InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                return;
            }

            auto const& reply = finished->FirstMessage;

            if (finished->Outcome != TransactionOutcome::Answered || reply == nullptr)
            {
                response.InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                return;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response.InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                return;
            }

            response.InternalSetProfiles(reply.EnabledProfiles(), reply.DisabledProfiles());
            response.InternalSetGroup(midi2::MidiGroup(finished->ArrivalGroup));
            response.InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            response.InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::AcquireProfileExchange(uint32_t const muid) noexcept
    {
        try
        {
            std::unique_lock<std::mutex> guard(m_lock);

            for (;;)
            {
                if (!m_isOpen)
                {
                    return false;
                }

                if (m_profileExchangesBusy.insert(muid).second)
                {
                    return true;
                }

                // Closing wakes this too, and the timeout covers a wake that came before the wait.
                m_requestCompleted.wait_for(guard, std::chrono::milliseconds(100));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ReleaseProfileExchange(uint32_t const muid) noexcept
    {
        try
        {
            {
                std::lock_guard<std::mutex> guard(m_lock);
                m_profileExchangesBusy.erase(muid);
            }

            m_requestCompleted.notify_all();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    std::optional<MidiCapabilityInquirySession::PendingRequest> MidiCapabilityInquirySession::RunProfileExchange(
        PendingRequest const& request,
        uint64_t const keyTag,
        foundation::Collections::IVector<midi2::MidiMessage64> const& messages) noexcept
    {
        try
        {
            auto const muid = request.DestinationMuid;

            // Profile messages have no Request ID, so only one exchange with a responder runs at
            // a time. Otherwise a reply to one couldn't be told from a reply to another.
            if (!AcquireProfileExchange(muid))
            {
                PendingRequest canceled{ request };
                canceled.Outcome = TransactionOutcome::Canceled;
                canceled.IsComplete = true;
                return canceled;
            }

            auto release = wil::scope_exit([&]() noexcept { ReleaseProfileExchange(muid); });

            uint64_t key{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                key = (static_cast<uint64_t>(muid) << 8) | keyTag;

                while (m_pendingRequests.find(key) != m_pendingRequests.end())
                {
                    key++;
                }

                m_pendingRequests[key] = request;
            }

            if (!Send(messages))
            {
                RemoveRequest(key);
                return std::nullopt;
            }

            (void)WaitForTransaction(key);

            std::optional<PendingRequest> finished{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end())
                {
                    finished = entry->second;
                }
            }

            RemoveRequest(key);

            if (!finished.has_value())
            {
                // Withdrawn while waiting, which only closing does.
                PendingRequest canceled{ request };
                canceled.Outcome = TransactionOutcome::Canceled;
                canceled.IsComplete = true;
                return canceled;
            }

            return finished;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    midi2::MidiGroup MidiCapabilityInquirySession::ProfileRequestGroup(ci::MidiProfileAddress const& address) noexcept
    {
        auto const group = address.Group();

        return group != nullptr ? group : Group();
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::SetProfileRequestTarget(
        PendingRequest& request,
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId) noexcept
    {
        request.DeviceId = address.DeviceId();

        auto const group = address.Group();

        if (group != nullptr)
        {
            request.GroupToMatch = group.Index();
        }

        request.ProfileIdBytes = { profileId.IdByte1(), profileId.IdByte2(), profileId.IdByte3(), profileId.IdByte4(), profileId.IdByte5() };
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::SendSetProfileOn(
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const deviceId,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        try
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildSetProfileOn(
                0, Group(), deviceId, m_sourceMuid, destinationMuid, profileId, channelCount));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::SendSetProfileOff(
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const deviceId,
        ci::MidiProfileId const& profileId) noexcept
    {
        try
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildSetProfileOff(
                0, Group(), deviceId, m_sourceMuid, destinationMuid, profileId));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }


    // ------------------------------------------------------------------ events

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquirySession::ProfileStateChanged(
        foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryMessageReceivedEventArgs> const& handler)
    {
        return m_profileStateChangedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ProfileStateChanged(winrt::event_token const& token) noexcept
    {
        m_profileStateChangedEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquirySession::ResponderFound(
        foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryResponder> const& handler)
    {
        return m_responderFoundEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::ResponderFound(winrt::event_token const& token) noexcept
    {
        m_responderFoundEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquirySession::PropertySubscriptionUpdated(
        foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiPropertySubscriptionUpdatedEventArgs> const& handler)
    {
        return m_propertySubscriptionUpdatedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::PropertySubscriptionUpdated(winrt::event_token const& token) noexcept
    {
        m_propertySubscriptionUpdatedEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquirySession::MessageReceived(
        foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryMessageReceivedEventArgs> const& handler)
    {
        return m_messageReceivedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::MessageReceived(winrt::event_token const& token) noexcept
    {
        m_messageReceivedEvent.remove(token);
    }


    // ------------------------------------------------------------------ extended transactions

    namespace
    {
        // A request this session can't carry out finishes at once, with Status Failed.
        template<typename TResponse>
        foundation::IAsyncOperation<typename TResponse::class_type> FailedResponseAsync()
        {
            typename TResponse::class_type response{ nullptr };

            try
            {
                response = winrt::make<TResponse>();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }

            co_return response;
        }
    }

    bool MidiCapabilityInquirySession::SupportsExtendedTransactions() const noexcept
    {
        return Feature_Servicing_MIDICIApiGapClosure::IsEnabled();
    }

    // An option this session can't honor stays false, whatever is written to it.

    bool MidiCapabilityInquirySession::RespondToDiscovery() const noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return m_respondToDiscovery;
        }
        else
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::RespondToDiscovery(bool const value) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            m_respondToDiscovery = value;
        }
        else
        {
            UNREFERENCED_PARAMETER(value);
        }
    }

    bool MidiCapabilityInquirySession::NakUnansweredInquiries() const noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return m_nakUnansweredInquiries;
        }
        else
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::NakUnansweredInquiries(bool const value) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            m_nakUnansweredInquiries = value;
        }
        else
        {
            UNREFERENCED_PARAMETER(value);
        }
    }

    bool MidiCapabilityInquirySession::HandleUnclaimedSubscriptionsManually() const noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return m_handleUnclaimedSubscriptionsManually;
        }
        else
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::HandleUnclaimedSubscriptionsManually(bool const value) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            m_handleUnclaimedSubscriptionsManually = value;
        }
        else
        {
            UNREFERENCED_PARAMETER(value);
        }
    }

    bool MidiCapabilityInquirySession::AutoRefreshSubscriptions() const noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return m_autoRefreshSubscriptions;
        }
        else
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::AutoRefreshSubscriptions(bool const value) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            m_autoRefreshSubscriptions = value;
        }
        else
        {
            UNREFERENCED_PARAMETER(value);
        }
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquirySession::UnansweredInquiryReceived(
        foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiUnansweredInquiryReceivedEventArgs> const& handler) noexcept
    {
        if (handler == nullptr)
        {
            return {};
        }

        try
        {
            return m_unansweredInquiryReceivedEvent.add(handler);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return {};
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::UnansweredInquiryReceived(winrt::event_token const& token) noexcept
    {
        try
        {
            m_unansweredInquiryReceivedEvent.remove(token);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquirySession::MuidInvalidated(
        foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiMuidInvalidatedEventArgs> const& handler) noexcept
    {
        if (handler == nullptr)
        {
            return {};
        }

        try
        {
            return m_muidInvalidatedEvent.add(handler);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return {};
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::MuidInvalidated(winrt::event_token const& token) noexcept
    {
        try
        {
            m_muidInvalidatedEvent.remove(token);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiAllProfilesResponse> MidiCapabilityInquirySession::GetAllProfilesAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartOperation([] { return FailedResponseAsync<MidiAllProfilesResponse>(); });
        }

        return StartOperation([&] { return GetAllProfilesInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiAllProfilesResponse> MidiCapabilityInquirySession::GetAllProfilesInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiAllProfilesResponse> response;

        try
        {
            response = winrt::make_self<MidiAllProfilesResponse>();
            response->InternalSetResponderMuid(destinationMuid);
            co_await winrt::resume_background();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (!response)
            {
                co_return nullptr;
            }

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }

        try
        {
            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || !m_isOpen)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            // Replies can come from any group of the responder's block, and the endpoint may have
            // learned its blocks after Discovery ran.
            RefreshDeclaredBlocks();

            PendingRequest request{};

            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::ProfileInquiryReply;
            request.DestinationMuid = destinationMuid.AsCombined28BitValue();
            request.DeviceId = 0x7F;
            request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileInquiry);
            request.Profile = ProfileExchange::AllProfiles;

            auto const finished = RunProfileExchange(request, AllProfilesKeyTag,
                MidiCapabilityInquiryMessageBuilder::BuildProfileInquiry(0, Group(), 0x7F, m_sourceMuid, destinationMuid));

            if (!finished.has_value())
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            if (finished->Outcome == TransactionOutcome::Canceled)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                co_return *response;
            }

            auto const& last = finished->FirstMessage;

            if (finished->Outcome == TransactionOutcome::Answered && last != nullptr &&
                last.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetNak(last);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                co_return *response;
            }

            if (finished->Outcome != TransactionOutcome::Answered || last == nullptr)
            {
                // Without the function block's own reply, the list might be missing entries, so
                // none of it is passed on.
                response->InternalSetStatus(finished->Replies.empty()
                    ? ci::MidiCapabilityInquiryStatus::NoResponse
                    : ci::MidiCapabilityInquiryStatus::InvalidResponse);
                co_return *response;
            }

            std::vector<ci::MidiProfileInquiryResponse> replies{};

            for (auto const& [message, arrivalGroup] : finished->Replies)
            {
                auto reply = winrt::make_self<MidiProfileInquiryResponse>();

                reply->InternalSetDeviceId(message.DeviceId());
                reply->InternalSetResponderMuid(destinationMuid);
                reply->InternalSetProfiles(message.EnabledProfiles(), message.DisabledProfiles());
                reply->InternalSetGroup(midi2::MidiGroup(arrivalGroup));
                reply->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

                replies.push_back(*reply);
            }

            response->InternalSetReplies(replies);
            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

            co_return *response;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileDetailsResponse> MidiCapabilityInquirySession::GetProfileDetailsAsync(
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId,
        uint8_t const inquiryTarget) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartOperation([] { return FailedResponseAsync<MidiProfileDetailsResponse>(); });
        }

        return StartOperation([&] { return GetProfileDetailsInternalAsync(destinationMuid, address, profileId, inquiryTarget); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileDetailsResponse> MidiCapabilityInquirySession::GetProfileDetailsInternalAsync(
        ci::MidiUniqueId destinationMuid,
        ci::MidiProfileAddress address,
        ci::MidiProfileId profileId,
        uint8_t inquiryTarget)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiProfileDetailsResponse> response;

        try
        {
            response = winrt::make_self<MidiProfileDetailsResponse>();
            response->InternalSetResponderMuid(destinationMuid);
            co_await winrt::resume_background();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (!response)
            {
                co_return nullptr;
            }

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }

        try
        {
            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || address == nullptr ||
                profileId == nullptr || inquiryTarget > 0x7F || !m_isOpen)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            RefreshDeclaredBlocksForAddress(address);

            PendingRequest request{};

            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::ProfileDetailsInquiryReply;
            request.DestinationMuid = destinationMuid.AsCombined28BitValue();
            request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileDetailsInquiry);
            request.Profile = ProfileExchange::Details;
            request.InquiryTarget = inquiryTarget;
            SetProfileRequestTarget(request, address, profileId);

            auto const finished = RunProfileExchange(request, ProfileDetailsKeyTag,
                MidiCapabilityInquiryMessageBuilder::BuildProfileDetailsInquiry(0, ProfileRequestGroup(address),
                    address.DeviceId(), m_sourceMuid, destinationMuid, profileId, inquiryTarget));

            if (!finished.has_value())
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            if (finished->Outcome == TransactionOutcome::Canceled)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                co_return *response;
            }

            auto const& reply = finished->FirstMessage;

            if (finished->Outcome != TransactionOutcome::Answered || reply == nullptr)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                co_return *response;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetNak(reply);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                co_return *response;
            }

            std::vector<uint8_t> targetData{};

            if (reply.ProfileData() != nullptr)
            {
                for (auto const value : reply.ProfileData())
                {
                    targetData.push_back(value);
                }
            }

            response->InternalSetDetails(address, reply.ProfileId(), inquiryTarget, targetData);
            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

            co_return *response;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiEndpointProductInstanceIdResponse> MidiCapabilityInquirySession::GetEndpointProductInstanceIdAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartOperation([] { return FailedResponseAsync<MidiEndpointProductInstanceIdResponse>(); });
        }

        return StartOperation([&] { return GetEndpointProductInstanceIdInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiEndpointProductInstanceIdResponse> MidiCapabilityInquirySession::GetEndpointProductInstanceIdInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiEndpointProductInstanceIdResponse> response;

        try
        {
            response = winrt::make_self<MidiEndpointProductInstanceIdResponse>();
            response->InternalSetResponderMuid(destinationMuid);
            co_await winrt::resume_background();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (!response)
            {
                co_return nullptr;
            }

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }

        try
        {
            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || !m_isOpen)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            auto const destinationValue = destinationMuid.AsCombined28BitValue();

            PendingRequest request{};

            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::EndpointInquiryReply;
            request.DestinationMuid = destinationValue;
            request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::EndpointInquiry);

            uint64_t key{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                key = (static_cast<uint64_t>(destinationValue) << 8) | 0x4000000000000000ull;

                while (m_pendingRequests.find(key) != m_pendingRequests.end())
                {
                    key++;
                }

                m_pendingRequests[key] = request;
            }

            auto const sent = Send(MidiCapabilityInquiryMessageBuilder::BuildEndpointInquiry(
                0, Group(), m_sourceMuid, destinationMuid, native::EndpointStatusProductInstanceId));

            if (!sent)
            {
                RemoveRequest(key);

                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            (void)WaitForRequest(key);

            ci::MidiCapabilityInquiryMessage reply{ nullptr };
            TransactionOutcome outcome{ TransactionOutcome::Pending };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end())
                {
                    reply = entry->second.FirstMessage;
                    outcome = entry->second.Outcome;
                }
            }

            RemoveRequest(key);

            if (outcome == TransactionOutcome::Canceled)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                co_return *response;
            }

            if (outcome != TransactionOutcome::Answered || reply == nullptr)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                co_return *response;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetNak(reply);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                co_return *response;
            }

            // The common header, the status echoed back, a fourteen bit length, then the id.
            std::vector<uint8_t> data{};

            if (reply.Data() != nullptr)
            {
                for (auto const value : reply.Data())
                {
                    data.push_back(value);
                }
            }

            if (data.size() < native::EndpointReplyFixedByteCount ||
                data[native::CommonHeaderByteCount] != native::EndpointStatusProductInstanceId)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                co_return *response;
            }

            auto const length = native::ReadFourteenBitValue(data.data() + native::CommonHeaderByteCount + 1);

            // M2-101-UM section 5.8.3.1: printable ASCII, at most 42 bytes. Anything else isn't
            // a Product Instance ID, so it isn't passed on as one.
            if (data.size() < native::EndpointReplyFixedByteCount + length ||
                !native::ProductInstanceIdIsValid(data.data() + native::EndpointReplyFixedByteCount, length))
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                co_return *response;
            }

            std::wstring id{};

            for (size_t i = 0; i < length; i++)
            {
                id.push_back(static_cast<wchar_t>(data[native::EndpointReplyFixedByteCount + i]));
            }

            response->InternalSetProductInstanceId(winrt::hstring{ id });
            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

            co_return *response;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileChangeResponse> MidiCapabilityInquirySession::SetProfileOnAsync(
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartOperation([] { return FailedResponseAsync<MidiProfileChangeResponse>(); });
        }

        return StartOperation([&] { return ChangeProfileInternalAsync(destinationMuid, address, profileId, true, channelCount); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileChangeResponse> MidiCapabilityInquirySession::SetProfileOffAsync(
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartOperation([] { return FailedResponseAsync<MidiProfileChangeResponse>(); });
        }

        return StartOperation([&] { return ChangeProfileInternalAsync(destinationMuid, address, profileId, false, 0); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProfileChangeResponse> MidiCapabilityInquirySession::ChangeProfileInternalAsync(
        ci::MidiUniqueId destinationMuid,
        ci::MidiProfileAddress address,
        ci::MidiProfileId profileId,
        bool turnOn,
        uint16_t channelCount)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiProfileChangeResponse> response;

        try
        {
            response = winrt::make_self<MidiProfileChangeResponse>();
            response->InternalSetResponderMuid(destinationMuid);
            response->InternalSetAddress(address);
            co_await winrt::resume_background();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (!response)
            {
                co_return nullptr;
            }

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }

        try
        {
            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || address == nullptr ||
                profileId == nullptr || channelCount > 0x3FFF || !m_isOpen)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            RefreshDeclaredBlocksForAddress(address);

            PendingRequest request{};

            request.ExpectedReply = turnOn
                ? ci::MidiCapabilityInquiryMessageType::ProfileEnabledReport
                : ci::MidiCapabilityInquiryMessageType::ProfileDisabledReport;
            request.DestinationMuid = destinationMuid.AsCombined28BitValue();
            request.OriginalType = static_cast<uint8_t>(turnOn
                ? ci::MidiCapabilityInquiryMessageType::SetProfileOn
                : ci::MidiCapabilityInquiryMessageType::SetProfileOff);
            request.Profile = ProfileExchange::Change;
            request.TurnOn = turnOn;
            SetProfileRequestTarget(request, address, profileId);

            auto const group = ProfileRequestGroup(address);
            auto const messages = turnOn
                ? MidiCapabilityInquiryMessageBuilder::BuildSetProfileOn(0, group, address.DeviceId(), m_sourceMuid, destinationMuid, profileId, channelCount)
                : MidiCapabilityInquiryMessageBuilder::BuildSetProfileOff(0, group, address.DeviceId(), m_sourceMuid, destinationMuid, profileId);

            auto const finished = RunProfileExchange(request, ProfileChangeKeyTag, messages);

            if (!finished.has_value())
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            if (finished->Outcome == TransactionOutcome::Canceled)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                co_return *response;
            }

            auto const& reply = finished->FirstMessage;

            if (finished->Outcome != TransactionOutcome::Answered || reply == nullptr)
            {
                // Silence says nothing about the profile's state.
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                co_return *response;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetNak(reply);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                co_return *response;
            }

            // A responder that refuses reports the state it kept, so an answer isn't always the
            // state that was asked for.
            bool const enabled = reply.MessageType() == ci::MidiCapabilityInquiryMessageType::ProfileEnabledReport;

            response->InternalSetReport(reply);
            response->InternalSetRequestedStateReached(enabled == turnOn);
            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

            co_return *response;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::SendProfileSpecificData(
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId,
        foundation::Collections::IIterable<uint8_t> const& data) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            if (destinationMuid == nullptr || address == nullptr || profileId == nullptr || data == nullptr || !m_isOpen)
            {
                return false;
            }

            size_t count{ 0 };

            for (auto const value : data)
            {
                if (value > 0x7F)
                {
                    return false;
                }

                count++;
            }

            size_t limit{ native::ProfileBroadcastMaximumByteCount };

            if (!destinationMuid.IsBroadcast())
            {
                auto const peerLimit = MaximumSystemExclusiveSizeFor(destinationMuid.AsCombined28BitValue());

                // A peer that hasn't said how much it takes gets the broadcast limit.
                if (peerLimit != 0)
                {
                    limit = peerLimit;
                }
            }

            if (count + ProfileSpecificDataOverhead > limit)
            {
                return false;
            }

            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileSpecificData(
                0, ProfileRequestGroup(address), address.DeviceId(), m_sourceMuid, destinationMuid, profileId, data));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }
}
