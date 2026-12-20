// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiCapabilityInquiryDeviceResponder.h"

// Consumed here, so the implementation headers are needed as well as the projections.
#include "MidiUniqueId.h"
#include "MidiProfileId.h"
#include "MidiCapabilityInquiryMessage.h"
#include "MidiCapabilityInquiryMessageBuilder.h"
#include "MidiCapabilityInquiryMessageReceivedEventArgs.h"
#include "MidiMuidInvalidatedEventArgs.h"
#include "MidiUnansweredInquiryReceivedEventArgs.h"
#include "MidiResourceList.h"
#include "MidiResourceListEntry.h"
#include "MidiProgramList.h"
#include "MidiChannelList.h"
#include "MidiDeviceInfo.h"
#include "MidiGroup.h"
#include "MidiProfileAddress.h"
#include "MidiDeviceProfileState.h"
#include "MidiProfileChangeRequest.h"
#include "MidiProfileChangeRequestedEventArgs.h"
#include "MidiPropertySetRequest.h"
#include "MidiPropertySetRequestedEventArgs.h"

#include "MidiCiMessage.h"
#include "MidiCiPropertyData.h"
#include "MidiCiProfiles.h"
#include "MidiCiProgramList.h"

#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include "CapabilityInquiry.MidiCapabilityInquiryDeviceResponder.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        constexpr std::wstring_view ResourceNameKey{ L"resource" };
        constexpr std::wstring_view ResourceIdKey{ L"resId" };
        constexpr std::wstring_view OffsetKey{ L"offset" };
        constexpr std::wstring_view LimitKey{ L"limit" };
        constexpr std::wstring_view StatusKey{ L"status" };
        constexpr std::wstring_view TotalCountKey{ L"totalCount" };

        constexpr std::wstring_view CommandKey{ L"command" };
        constexpr std::wstring_view SubscribeIdKey{ L"subscribeId" };

        constexpr std::wstring_view CommandStart{ L"start" };
        constexpr std::wstring_view CommandEnd{ L"end" };
        constexpr std::wstring_view CommandFull{ L"full" };

        constexpr std::wstring_view EndedByKey{ L"endedBy" };
        constexpr std::wstring_view EndedByResponder{ L"responder" };
        constexpr std::wstring_view FlowControlKey{ L"flowControl" };

        // Protocol text in a 406 reply to a flow control request. Not shown in any UI.
        constexpr wchar_t FlowControlNotSupported[]{ L"Flow control not supported" };

        // Protocol text in a 415 reply to a Get that asks for an encoding other than ASCII. Not
        // shown in any UI.
        constexpr wchar_t AsciiEncodingOnly[]{ L"Only ASCII encoding is supported" };

        // The PE Notify statuses that end a transaction: 144 Terminate and 408 Timeout (M2-103-UM
        // sections 12.1.3 and 12.2.4).
        constexpr int32_t NotifyStatusTerminate{ 144 };
        constexpr int32_t NotifyStatusTimeout{ 408 };

        // Splits a list of packets into its System Exclusive messages, one property exchange chunk
        // each. Only a complete or a start packet begins one.
        std::vector<foundation::Collections::IVector<midi2::MidiMessage64>> SplitSystemExclusiveMessages(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages)
        {
            std::vector<foundation::Collections::IVector<midi2::MidiMessage64>> split{};

            for (auto const& message : messages)
            {
                auto const status = (message.Word0() >> 20) & 0xF;

                if (status == 0 || status == 1 || split.empty())
                {
                    split.push_back(winrt::single_threaded_vector<midi2::MidiMessage64>());
                }

                split.back().Append(message);
            }

            return split;
        }

        // How long an unanswered subscription message keeps its Request ID. A little longer than
        // the default wait in M2-103-UM, so an initiator that never answers doesn't use them all up.
        constexpr uint64_t UnansweredSubscriptionMessageLifetimeMilliseconds{ 3500 };

        // The number of system exclusive messages, which is the number of property exchange
        // chunks, in a list of packets. Only a complete or a start packet begins one.
        uint32_t CountSystemExclusiveMessages(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages)
        {
            uint32_t count{ 0 };

            for (auto const& message : messages)
            {
                auto const status = (message.Word0() >> 20) & 0xF;

                if (status == 0 || status == 1)
                {
                    count++;
                }
            }

            return count;
        }

        constexpr std::wstring_view ResourceDeviceInfo{ L"DeviceInfo" };
        constexpr std::wstring_view ResourceResourceList{ L"ResourceList" };
        constexpr std::wstring_view ResourceChannelList{ L"ChannelList" };
        constexpr std::wstring_view ResourceProgramList{ L"ProgramList" };

        // Identity and catalog resources the responder serves itself. They can never be set.
        bool IsBuiltInResource(_In_ std::wstring_view const resource) noexcept
        {
            return resource.empty() ||
                resource == ResourceDeviceInfo ||
                resource == ResourceResourceList ||
                resource == ResourceChannelList ||
                resource == ResourceProgramList;
        }

        constexpr std::wstring_view SetPartialKey{ L"setPartial" };
        constexpr std::wstring_view MediaTypeKey{ L"mediaType" };
        constexpr std::wstring_view MutualEncodingKey{ L"mutualEncoding" };
        constexpr std::wstring_view MessageKey{ L"message" };

        constexpr std::wstring_view JsonMediaType{ L"application/json" };
        constexpr std::wstring_view AsciiEncoding{ L"ASCII" };

        // Collectors waiting for a next chunk longer than this are dropped.
        constexpr uint64_t IncomingSetChunkWaitMilliseconds{ 5000 };

        // Incoming Sets kept at once across every peer, including ones being decided.
        constexpr size_t MaximumIncomingSetCount{ 16 };

        // Protocol text for a 500 the SDK chose itself. Not shown in any UI.
        constexpr wchar_t SetRefusalInvalidResponse[]{ L"Invalid response" };
        constexpr wchar_t SetRefusalConflictingResponses[]{ L"Conflicting responses" };
        constexpr wchar_t SetRefusalHandlerFailed[]{ L"Handler failed" };

        // Replaces the value a JSON Pointer names, in place. False when any step of the path
        // doesn't exist.
        bool TrySetJsonPointerValue(
            _In_ json::IJsonValue const& node,
            _In_ std::vector<std::wstring> const& tokens,
            _In_ size_t const position,
            _In_ json::IJsonValue const& value)
        {
            if (node == nullptr || position >= tokens.size())
            {
                return false;
            }

            auto const& token = tokens[position];
            bool const last = position + 1 == tokens.size();

            if (node.ValueType() == json::JsonValueType::Object)
            {
                auto const object = node.GetObject();
                winrt::hstring const name{ token };

                if (!object.HasKey(name))
                {
                    return false;
                }

                if (last)
                {
                    object.SetNamedValue(name, value);
                    return true;
                }

                return TrySetJsonPointerValue(object.Lookup(name), tokens, position + 1, value);
            }

            if (node.ValueType() == json::JsonValueType::Array)
            {
                auto const array = node.GetArray();
                uint32_t index{ 0 };

                if (!native::TryParseJsonPointerArrayIndex(token.c_str(), token.size(), &index) ||
                    index >= array.Size())
                {
                    return false;
                }

                if (last)
                {
                    array.SetAt(index, value);
                    return true;
                }

                return TrySetJsonPointerValue(array.GetAt(index), tokens, position + 1, value);
            }

            return false;
        }

        // The decoded reference tokens of a JSON Pointer. False unless it starts with / and every
        // escape is ~0 or ~1. The empty pointer, which names the whole value, isn't allowed.
        bool TryParseJsonPointer(
            _In_ std::wstring_view const pointer,
            _Out_ std::vector<std::wstring>& tokens)
        {
            tokens.clear();

            if (pointer.empty() || pointer[0] != L'/')
            {
                return false;
            }

            size_t start{ 1 };

            while (true)
            {
                auto const end = pointer.find(L'/', start);
                auto const raw = pointer.substr(start, end == std::wstring_view::npos ? std::wstring_view::npos : end - start);

                std::wstring decoded(raw.size(), L'\0');
                size_t written{ 0 };

                if (!native::DecodeJsonPointerToken(raw.data(), raw.size(), decoded.data(), decoded.size(), &written))
                {
                    return false;
                }

                decoded.resize(written);
                tokens.push_back(std::move(decoded));

                if (end == std::wstring_view::npos)
                {
                    return true;
                }

                start = end + 1;
            }
        }

        std::string ToNarrowString(_In_ winrt::hstring const& text) noexcept
        {
            std::string narrow{};

            try
            {
                for (auto const character : std::wstring_view{ text })
                {
                    // Everything a capability inquiry resource carries is seven bit, and anything
                    // else could not have traveled here in the first place.
                    narrow.push_back(static_cast<char>(character & 0x7F));
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }

            return narrow;
        }

        // JSON text with every character outside seven bit ASCII written as a \uXXXX escape, so
        // it can travel in a system exclusive message unchanged.
        std::string ToSevenBitJson(_In_ winrt::hstring const& text) noexcept
        {
            try
            {
                auto const source = reinterpret_cast<char16_t const*>(text.c_str());

                size_t required{ 0 };

                if (!native::EscapeJsonTextToSevenBit(source, text.size(), nullptr, 0, required))
                {
                    return {};
                }

                std::string escaped(required, '\0');
                size_t written{ 0 };

                if (!native::EscapeJsonTextToSevenBit(source, text.size(), escaped.data(), escaped.size(), written))
                {
                    return {};
                }

                escaped.resize(written);
                return escaped;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return {};
            }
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

        int32_t SafeGetNamedInteger(
            _In_ json::JsonObject const& object,
            _In_ std::wstring_view const key,
            _In_ int32_t const defaultValue) noexcept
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

                if (value == nullptr || value.ValueType() != json::JsonValueType::Number)
                {
                    return defaultValue;
                }

                return static_cast<int32_t>(value.GetNumber());
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return defaultValue;
            }
        }

        foundation::Collections::IVector<uint8_t> ToByteVector(_In_ std::string const& text) noexcept
        {
            auto bytes = winrt::single_threaded_vector<uint8_t>();

            try
            {
                for (auto const character : text)
                {
                    bytes.Append(static_cast<uint8_t>(character));
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }

            return bytes;
        }

        // The local block a message being handled on this thread was addressed to, so a reply
        // goes out under that block's MUID.
        struct ReplyScope
        {
            void const* Owner{ nullptr };
            uint8_t Key{ 0 };
        };

        thread_local ReplyScope t_replyScope{};

        class ReplyScopeGuard
        {
        public:
            ReplyScopeGuard(_In_ void const* const owner, _In_ uint8_t const key) noexcept :
                m_previous(t_replyScope)
            {
                t_replyScope = ReplyScope{ owner, key };
            }

            ~ReplyScopeGuard() noexcept
            {
                t_replyScope = m_previous;
            }

            ReplyScopeGuard(ReplyScopeGuard const&) = delete;
            ReplyScopeGuard& operator=(ReplyScopeGuard const&) = delete;

        private:
            ReplyScope m_previous{};
        };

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

        bool BlockIncludesGroup(_In_ uint8_t const firstGroup, _In_ uint8_t const groupCount, _In_ uint8_t const group) noexcept
        {
            return group >= firstGroup && static_cast<uint32_t>(group) < static_cast<uint32_t>(firstGroup) + groupCount;
        }

        // How many Discovery Replies to remember for spotting a reflected copy.
        constexpr size_t RememberedDiscoveryReplyCount{ 32 };
    }


    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::InternalAttach(
        midi2::MidiEndpointConnection const& connection,
        midi2enum::MidiDeclaredDeviceIdentity const& identity,
        winrt::hstring const& productInstanceId) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);

        m_connection = connection;
        m_identity = identity;
        m_productInstanceId = productInstanceId;
    }

    void MidiCapabilityInquiryDeviceResponder::InternalDetach() noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            std::lock_guard<std::mutex> guard(m_lock);

            m_connection = nullptr;
            m_incoming.clear();
            m_incomingIsOpen = false;

            for (auto& buffer : m_incomingByGroup)
            {
                buffer.clear();
            }

            m_incomingIsOpenByGroup.fill(false);

            // Replies and updates still going out stop at their next chunk.
            m_outgoingStops.StopAll();

            // Held subscription messages don't go out on another connection.
            ClearHeldSubscriptionMessagesLocked();

            if (m_heldMessageSenderWake)
            {
                m_heldMessageSenderWake.SetEvent();
            }
        }
        else
        {
            std::lock_guard<std::mutex> guard(m_lock);

            m_connection = nullptr;
            m_incoming.clear();
            m_incomingIsOpen = false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::InternalSetFunctionBlocks(
        std::vector<InternalFunctionBlock> const& blocks) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return;
        }

        struct Retired
        {
            ci::MidiUniqueId Old{ nullptr };
            ci::MidiUniqueId Replacement{ nullptr };
            uint8_t Key{ 0 };
            uint8_t Group{ 0 };
            bool IsImplicit{ false };
        };

        std::vector<Retired> retired{};

        try
        {
            // Where a key answers under a set of declared blocks. With none declared, each group is
            // its own block and the key is the group index.
            auto const spanOf = [](
                std::vector<InternalFunctionBlock> const& declared,
                uint8_t const key,
                uint8_t& firstGroup,
                uint8_t& groupCount) -> bool
            {
                if (declared.empty())
                {
                    firstGroup = key;
                    groupCount = 1;
                    return key < 16;
                }

                for (auto const& block : declared)
                {
                    if (block.Number == key)
                    {
                        firstGroup = block.FirstGroup;
                        groupCount = block.GroupCount;
                        return block.IsActive && block.CiVersionFormat != 0 && block.GroupCount > 0;
                    }
                }

                return false;
            };

            std::lock_guard<std::mutex> guard(m_lock);

            auto const wasImplicit = m_functionBlocks.empty();

            for (auto entry = m_muids.begin(); entry != m_muids.end(); )
            {
                uint8_t oldFirst{ 0 };
                uint8_t oldCount{ 0 };
                uint8_t newFirst{ 0 };
                uint8_t newCount{ 0 };

                auto const wasEligible = spanOf(m_functionBlocks, entry->first, oldFirst, oldCount);
                auto const isEligible = spanOf(blocks, entry->first, newFirst, newCount);

                // M2-101 section 3.3.2: a block that moves or changes size gets a new MUID.
                if (entry->second == nullptr ||
                    !wasEligible ||
                    (isEligible && oldFirst == newFirst && oldCount == newCount))
                {
                    ++entry;
                    continue;
                }

                Retired item{};
                item.Old = entry->second;
                item.Key = entry->first;
                item.Group = oldFirst;
                item.IsImplicit = wasImplicit;

                DropLocalWorkLocked(item.Old.AsCombined28BitValue());

                if (isEligible)
                {
                    item.Replacement = NewMuidReplacing(item.Old);
                    entry->second = item.Replacement;
                    ++entry;
                }
                else
                {
                    entry = m_muids.erase(entry);
                }

                retired.push_back(item);
            }

            m_functionBlocks = blocks;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // The old identifier is withdrawn on the groups it answered on.
        for (auto const& item : retired)
        {
            Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
                0, midi2::MidiGroup(item.Group), item.Old, item.Old));

            RaiseMuidInvalidated(
                item.Old,
                item.Replacement,
                true,
                item.Group,
                item.IsImplicit ? native::DeviceIdFunctionBlock : item.Key);
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::InternalSetEndpointName(
        winrt::hstring const& name) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return;
        }

        std::lock_guard<std::mutex> guard(m_lock);
        m_endpointName = name;
    }

    _Use_decl_annotations_
    std::vector<MidiCapabilityInquiryDeviceResponder::LocalBlock> MidiCapabilityInquiryDeviceResponder::EligibleBlocksFor(
        uint8_t const group) noexcept
    {
        std::vector<LocalBlock> eligible{};

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            // Drawn on first use, like GetMuid.
            auto const muidFor = [this](uint8_t const key) -> ci::MidiUniqueId
            {
                auto const entry = m_muids.find(key);

                if (entry != m_muids.end() && entry->second != nullptr)
                {
                    return entry->second;
                }

                auto const muid = ci::MidiUniqueId::CreateRandom();
                m_muids.insert_or_assign(key, muid);

                return muid;
            };

            if (m_functionBlocks.empty())
            {
                if (group < 16)
                {
                    LocalBlock block{};
                    block.Key = group;
                    block.Muid = muidFor(group);
                    block.FirstGroup = group;
                    block.GroupCount = 1;
                    block.IsImplicit = true;

                    eligible.push_back(block);
                }
            }
            else
            {
                for (auto const& declared : m_functionBlocks)
                {
                    if (!declared.IsActive ||
                        declared.CiVersionFormat == 0 ||
                        !BlockIncludesGroup(declared.FirstGroup, declared.GroupCount, group))
                    {
                        continue;
                    }

                    LocalBlock block{};
                    block.Key = declared.Number;
                    block.Muid = muidFor(declared.Number);
                    block.FirstGroup = declared.FirstGroup;
                    block.GroupCount = declared.GroupCount;
                    block.IsImplicit = false;

                    eligible.push_back(block);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            eligible.clear();
        }

        return eligible;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TryFindLocalBlock(
        uint32_t const muid,
        uint8_t const group,
        LocalBlock& block) noexcept
    {
        block = LocalBlock{};

        for (auto const& candidate : EligibleBlocksFor(group))
        {
            if (candidate.Muid != nullptr && candidate.Muid.AsCombined28BitValue() == muid)
            {
                block = candidate;
                return true;
            }
        }

        return false;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::IsLocalMuid(
        uint32_t const muid,
        uint8_t& key) noexcept
    {
        key = 0;

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            for (auto const& entry : m_muids)
            {
                if (entry.second != nullptr && entry.second.AsCombined28BitValue() == muid)
                {
                    key = entry.first;
                    return true;
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return false;
    }

    _Use_decl_annotations_
    uint8_t MidiCapabilityInquiryDeviceResponder::FirstGroupForKeyLocked(
        uint8_t const key) const noexcept
    {
        if (m_functionBlocks.empty())
        {
            return key < 16 ? key : 0;
        }

        for (auto const& block : m_functionBlocks)
        {
            if (block.Number == key)
            {
                return block.FirstGroup < 16 ? block.FirstGroup : 0;
            }
        }

        return 0;
    }

    _Use_decl_annotations_
    midi2::MidiGroup MidiCapabilityInquiryDeviceResponder::ReportGroupFor(
        uint8_t const functionBlockNumber) noexcept
    {
        try
        {
            uint8_t group{ 0 };

            {
                std::lock_guard<std::mutex> guard(m_lock);
                group = FirstGroupForKeyLocked(functionBlockNumber);
            }

            return midi2::MidiGroup(group);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return midi2::MidiGroup((uint8_t)0);
        }
    }

    _Use_decl_annotations_
    ci::MidiUniqueId MidiCapabilityInquiryDeviceResponder::NewMuidReplacing(
        ci::MidiUniqueId const& previous)
    {
        auto muid = ci::MidiUniqueId::CreateRandom();

        while (previous != nullptr && muid.AsCombined28BitValue() == previous.AsCombined28BitValue())
        {
            muid = ci::MidiUniqueId::CreateRandom();
        }

        return muid;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::DropLocalWorkLocked(
        uint32_t const localMuid)
    {
        // M2-103-UM section 11.5: subscriptions end with the identity they were made with.
        for (auto entry = m_subscribers.begin(); entry != m_subscribers.end(); )
        {
            entry = (entry->second.LocalId != nullptr &&
                     entry->second.LocalId.AsCombined28BitValue() == localMuid)
                ? m_subscribers.erase(entry)
                : std::next(entry);
        }

        // A reply sent under the old identity can't be an echo of anything this device says now.
        m_sentDiscoveryReplies.clear();

        // Sets addressed to the old identity end without a reply.
        for (auto entry = m_incomingSets.begin(); entry != m_incomingSets.end(); )
        {
            entry = entry->second.Local == localMuid
                ? m_incomingSets.erase(entry)
                : std::next(entry);
        }

        // So do reports.
        for (auto entry = m_pendingReports.begin(); entry != m_pendingReports.end(); )
        {
            entry = entry->second.Local == localMuid
                ? m_pendingReports.erase(entry)
                : std::next(entry);
        }

        // And subscription messages held to go out under it.
        for (auto& entry : m_outstandingUpdates)
        {
            auto& held = entry.second.Held;

            held.erase(
                std::remove_if(held.begin(), held.end(), [&](HeldSubscriptionMessage const& message)
                {
                    return message.Subscription.LocalId != nullptr &&
                        message.Subscription.LocalId.AsCombined28BitValue() == localMuid;
                }),
                held.end());
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::RetireLocalMuid(
        uint8_t const key,
        uint32_t const expectedMuid,
        bool const replace,
        bool const sendInvalidate,
        uint8_t const group) noexcept
    {
        try
        {
            ci::MidiUniqueId old{ nullptr };
            ci::MidiUniqueId replacement{ nullptr };
            bool isImplicit{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_muids.find(key);

                if (entry == m_muids.end() || entry->second == nullptr)
                {
                    // Nothing was ever said under this key, so there's nothing to withdraw.
                    if (replace)
                    {
                        m_muids.insert_or_assign(key, ci::MidiUniqueId::CreateRandom());
                    }

                    return;
                }

                if (expectedMuid != 0 && entry->second.AsCombined28BitValue() != expectedMuid)
                {
                    // Already retired by someone else.
                    return;
                }

                old = entry->second;
                isImplicit = m_functionBlocks.empty();

                DropLocalWorkLocked(old.AsCombined28BitValue());

                if (replace)
                {
                    replacement = NewMuidReplacing(old);
                    entry->second = replacement;
                }
                else
                {
                    m_muids.erase(entry);
                }
            }

            if (sendInvalidate)
            {
                Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
                    0, midi2::MidiGroup(group), old, old));
            }

            RaiseMuidInvalidated(
                old,
                replacement,
                true,
                group,
                isImplicit ? native::DeviceIdFunctionBlock : key);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::ForgetPeer(
        uint32_t const muid) noexcept
    {
        try
        {
            bool known{ false };

            std::lock_guard<std::mutex> guard(m_lock);

            for (auto entry = m_subscribers.begin(); entry != m_subscribers.end(); )
            {
                if (entry->second.InitiatorMuid == muid)
                {
                    entry = m_subscribers.erase(entry);
                    known = true;
                }
                else
                {
                    ++entry;
                }
            }

            known = (m_outstandingUpdates.erase(muid) > 0) || known;
            known = (m_initiatorMaximumSystemExclusiveSizes.erase(muid) > 0) || known;
            known = (m_peerDiscoveryFormats.erase(muid) > 0) || known;

            // Sets from the peer end without a reply.
            for (auto entry = m_incomingSets.begin(); entry != m_incomingSets.end(); )
            {
                if (entry->second.Peer == muid)
                {
                    entry = m_incomingSets.erase(entry);
                    known = true;
                }
                else
                {
                    ++entry;
                }
            }

            // So do reports to the peer.
            for (auto entry = m_pendingReports.begin(); entry != m_pendingReports.end(); )
            {
                if (entry->second.Peer == muid)
                {
                    entry = m_pendingReports.erase(entry);
                    known = true;
                }
                else
                {
                    ++entry;
                }
            }

            return known;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::RaiseMuidInvalidated(
        ci::MidiUniqueId const& invalidated,
        ci::MidiUniqueId const& replacement,
        bool const isLocal,
        std::optional<uint8_t> const group,
        std::optional<uint8_t> const functionBlockNumber) noexcept
    {
        try
        {
            auto args = winrt::make_self<MidiMuidInvalidatedEventArgs>();

            args->InternalInitialize(
                invalidated,
                replacement,
                isLocal,
                group.has_value() ? midi2::MidiGroup(group.value()) : midi2::MidiGroup{ nullptr },
                functionBlockNumber);

            m_muidInvalidatedEvent(*this, *args);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::RaiseMessageReceived(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        internal::MidiTimestamp const timestamp) noexcept
    {
        try
        {
            auto const args = winrt::make<MidiCapabilityInquiryMessageReceivedEventArgs>(
                message, group, timestamp);

            m_messageReceivedEvent(*this, args);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SendNegativeAcknowledgment(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& localMuid,
        uint8_t const statusCode) noexcept
    {
        try
        {
            auto const source = message.SourceMuid();

            if (source == nullptr || localMuid == nullptr ||
                !native::MuidIsUsable(source.AsCombined28BitValue()))
            {
                return;
            }

            // The first status detail byte names the request a property exchange NAK is about.
            auto details = winrt::single_threaded_vector<uint8_t>({
                message.HasPropertyExchangeFields() ? message.RequestId() : (uint8_t)0, 0, 0, 0, 0 });

            Send(MidiCapabilityInquiryMessageBuilder::InternalBuildAcknowledgmentForReceiver(
                0,
                group,
                true,
                message.DeviceId(),
                localMuid,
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
    bool MidiCapabilityInquiryDeviceResponder::HandleEndpointInquiryChecked(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        if (HandleEndpointInquiry(message, group))
        {
            return true;
        }

        // M2-101-UM section 5.8: a status this device can't answer, or a Product Instance ID it
        // doesn't have, gets a NAK rather than silence.
        SendNegativeAcknowledgment(message, group, MuidForReply(), native::NakStatusOther);

        return true;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleAddressedMessage(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        internal::MidiTimestamp const timestamp) noexcept
    {
        try
        {
            using messageType = ci::MidiCapabilityInquiryMessageType;

            auto const type = message.MessageType();
            auto const nativeType = static_cast<native::MessageType>(static_cast<uint8_t>(type));
            auto const groupIndex = group.Index();

            auto const source = message.SourceMuid();
            auto const sourceValue = source == nullptr ? native::MuidBroadcast : source.AsCombined28BitValue();

            // A message from one of this device's own MUIDs is either its own reflected back, or
            // another device that happens to use the same MUID.
            uint8_t ownKey{ 0 };

            if (source != nullptr && IsLocalMuid(sourceValue, ownKey))
            {
                if (type != messageType::Discovery && type != messageType::DiscoveryReply)
                {
                    return;
                }

                if (type == messageType::DiscoveryReply)
                {
                    std::vector<uint8_t> payload{};

                    if (message.Data() != nullptr)
                    {
                        for (auto const value : message.Data())
                        {
                            payload.push_back(value);
                        }
                    }

                    bool isEcho{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        isEcho = std::find(m_sentDiscoveryReplies.begin(), m_sentDiscoveryReplies.end(), payload)
                            != m_sentDiscoveryReplies.end();
                    }

                    if (isEcho)
                    {
                        return;
                    }
                }

                // M2-101-UM section 5.9.1, option B: withdraw the duplicate and take a new MUID.
                RetireLocalMuid(ownKey, sourceValue, true, true, ReportGroupFor(ownKey).Index());

                if (type == messageType::DiscoveryReply)
                {
                    return;
                }
            }

            auto const destination = message.DestinationMuid();
            auto const destinationValue = destination == nullptr ? native::MuidBroadcast : destination.AsCombined28BitValue();
            auto const isBroadcast = destinationValue == native::MuidBroadcast;

            LocalBlock block{};
            bool isDirected{ false };

            if (isBroadcast)
            {
                // Only Discovery and Invalidate MUID are acted on when broadcast.
                if (type != messageType::Discovery && type != messageType::InvalidateMuid)
                {
                    RaiseMessageReceived(message, group, timestamp);
                    return;
                }
            }
            else
            {
                // Traffic for another device, or for a block that doesn't answer on this group.
                if (!TryFindLocalBlock(destinationValue, groupIndex, block))
                {
                    return;
                }

                isDirected = true;
            }

            std::optional<ReplyScopeGuard> scope{};

            if (isDirected)
            {
                scope.emplace(this, block.Key);
            }

            // M2-101-UM section 5.4: reserved bits in the message version get NAK 0x02.
            auto const data = message.Data();

            if (data != nullptr &&
                data.Size() > native::OffsetVersionFormat &&
                native::VersionFormatHasReservedBits(data.GetAt(static_cast<uint32_t>(native::OffsetVersionFormat))))
            {
                if (!native::MessageTypeIsAcknowledgment(nativeType))
                {
                    auto local = isDirected ? block.Muid : ci::MidiUniqueId{ nullptr };

                    if (local == nullptr && type == messageType::Discovery)
                    {
                        auto const eligible = EligibleBlocksFor(groupIndex);

                        if (!eligible.empty())
                        {
                            local = eligible.front().Muid;
                        }
                    }

                    SendNegativeAcknowledgment(message, group, local, native::NakStatusVersionNotSupported);
                }

                return;
            }

            // M2-101-UM section 5.2.1: property exchange is addressed to the whole block only.
            if (isDirected &&
                message.DeviceId() != native::DeviceIdFunctionBlock &&
                (type == messageType::PropertyExchangeCapabilitiesInquiry ||
                 type == messageType::PropertyGetDataInquiry ||
                 type == messageType::PropertySetDataInquiry ||
                 type == messageType::PropertySubscriptionInquiry))
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageMalformed);
                return;
            }

            bool handled{ false };

            switch (type)
            {
            case messageType::Discovery:
                HandleDiscovery(message, group);
                handled = true;
                break;

            case messageType::PropertyExchangeCapabilitiesInquiry:
                // M2-103-UM section 5.3: subscription messages to this initiator stay within the
                // number of requests at once it says it takes. 0 isn't a usable number, so it's
                // taken as 1, the least any device supports.
                if (source != nullptr &&
                    data != nullptr &&
                    data.Size() > native::CommonHeaderByteCount)
                {
                    auto const limit = static_cast<uint8_t>(
                        data.GetAt(static_cast<uint32_t>(native::CommonHeaderByteCount)) & 0x7F);

                    bool wake{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        auto& updates = m_outstandingUpdates[sourceValue];
                        updates.Limit = static_cast<uint8_t>(limit == 0 ? 1 : limit);

                        wake = !updates.Held.empty();
                    }

                    if (wake)
                    {
                        WakeHeldSubscriptionMessageSender();
                    }
                }

                // Answered in the version it asked in. This message grew two bytes in 1.2 and a
                // 1.1 initiator reads a fixed length.
                Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesReply(
                    0, group, MuidForReply(), message.SourceMuid(), 4, message.SourceVersion()));
                handled = true;
                break;

            case messageType::PropertyGetDataInquiry:
                ServePropertyGet(message, group);
                handled = true;
                break;

            case messageType::PropertySubscriptionInquiry:
                HandleSubscription(message, group);
                handled = true;
                break;

            case messageType::PropertySetDataInquiry:
                // Before the first SetResourceCanSet, Sets stay with the application.
                if (isDirected)
                {
                    bool managed{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);
                        managed = m_setsAreManaged;
                    }

                    if (managed)
                    {
                        HandleManagedPropertySet(message, group, block);
                        handled = true;
                    }
                }
                break;

            case messageType::InvalidateMuid:
                // Acts on the Target MUID, and is never answered.
                if (message.TargetMuid() != nullptr)
                {
                    auto const target = message.TargetMuid().AsCombined28BitValue();
                    uint8_t targetKey{ 0 };

                    if (IsLocalMuid(target, targetKey))
                    {
                        RetireLocalMuid(targetKey, target, true, false, ReportGroupFor(targetKey).Index());
                    }
                    else if (ForgetPeer(target))
                    {
                        RaiseMuidInvalidated(message.TargetMuid(), nullptr, false, groupIndex, std::nullopt);
                    }
                }
                break;

            case messageType::PropertySubscriptionInquiryReply:
                handled = HandleSubscriptionAnswer(message);
                break;

            case messageType::Nak:
                {
                    StopOutgoingTransfers(message);

                    // An initiator's NAK can end its own pending Set as well as a subscription message.
                    bool const retired = isDirected && RetireIncomingSetForNak(message);
                    handled = HandleSubscriptionAnswer(message) || retired;
                }
                break;

            case messageType::PropertyNotify:
                // Ends a reply or update still going out. The message still reaches the application.
                StopOutgoingTransfers(message);
                break;

            case messageType::ProfileInquiry:
                if (isDirected)
                {
                    bool managed{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);
                        managed = m_profilesAreManaged;
                    }

                    if (managed)
                    {
                        HandleManagedProfileInquiry(message, group, block);
                    }
                    else
                    {
                        HandleLegacyProfileInquiry(message, group, block);
                    }
                }
                else
                {
                    HandleProfileInquiry(message, group);
                }
                handled = true;
                break;

            case messageType::SetProfileOn:
            case messageType::SetProfileOff:
            case messageType::ProfileDetailsInquiry:
                // The legacy lists leave these to the application, as they always have.
                if (isDirected)
                {
                    bool managed{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);
                        managed = m_profilesAreManaged;
                    }

                    if (managed)
                    {
                        if (type == messageType::ProfileDetailsInquiry)
                        {
                            HandleManagedProfileDetails(message, group, block);
                        }
                        else
                        {
                            HandleManagedProfileChange(message, group, block);
                        }

                        handled = true;
                    }
                }
                break;

            case messageType::ProcessInquiryCapabilities:
                if (isDirected)
                {
                    handled = HandleProcessInquiryCapabilities(message, group, block);
                }
                break;

            case messageType::MidiMessageReport:
                if (isDirected)
                {
                    handled = HandleMidiMessageReportInquiry(message, group, block);
                }
                break;

            case messageType::EndpointInquiry:
                handled = HandleEndpointInquiryChecked(message, group);
                break;

            default:
                break;
            }

            if (handled)
            {
                return;
            }

            if (isDirected &&
                m_nakUnansweredInquiries &&
                native::MessageTypeTakesFallbackNak(nativeType))
            {
                auto args = winrt::make_self<MidiUnansweredInquiryReceivedEventArgs>();

                args->InternalInitialize(message, group, timestamp);

                try
                {
                    m_unansweredInquiryReceivedEvent(*this, *args);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                if (!args->Handled())
                {
                    SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageNotSupported);
                }
            }

            RaiseMessageReceived(message, group, timestamp);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    ci::MidiUniqueId MidiCapabilityInquiryDeviceResponder::GetMuid(uint8_t const functionBlockNumber) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = m_muids.find(functionBlockNumber);

            if (entry != m_muids.end())
            {
                return entry->second;
            }

            // Drawn on first use, never derived from anything stable about this machine, because
            // the specification requires an identifier not to survive a restart.
            auto const muid = ci::MidiUniqueId::CreateRandom();

            m_muids.insert_or_assign(functionBlockNumber, muid);

            return muid;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::RegenerateMuid(uint8_t const functionBlockNumber) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                uint32_t previous{ 0 };
                uint8_t group{ 0 };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_muids.find(functionBlockNumber);

                    if (entry != m_muids.end() && entry->second != nullptr)
                    {
                        previous = entry->second.AsCombined28BitValue();
                    }

                    group = FirstGroupForKeyLocked(functionBlockNumber);
                }

                // The old identifier is withdrawn on the block's own group before the block
                // answers under the new one.
                RetireLocalMuid(functionBlockNumber, previous, true, true, group);

                return true;
            }
            else
            {
                ci::MidiUniqueId previous{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_muids.find(functionBlockNumber);

                    if (entry != m_muids.end())
                    {
                        previous = entry->second;
                    }

                    m_muids.insert_or_assign(functionBlockNumber, ci::MidiUniqueId::CreateRandom());
                }

                // Anything talking to the old identifier has to be told to stop, or it will keep
                // addressing a function block which no longer answers to it.
                if (previous != nullptr)
                {
                    Send(MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
                        0, midi2::MidiGroup((uint8_t)0), previous, previous));
                }

                return true;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    ci::MidiUniqueId MidiCapabilityInquiryDeviceResponder::MuidForReply() noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // A reply goes out under the MUID of the block the message was addressed to.
                if (t_replyScope.Owner == this)
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_muids.find(t_replyScope.Key);

                    if (entry != m_muids.end() && entry->second != nullptr)
                    {
                        return entry->second;
                    }
                }

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (!m_muids.empty())
                    {
                        return m_muids.begin()->second;
                    }
                }

                return GetMuid(0);
            }
            else
            {
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (!m_muids.empty())
                    {
                        return m_muids.begin()->second;
                    }
                }

                return GetMuid(0);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    ci::MidiCapabilityInquiryCategories MidiCapabilityInquiryDeviceResponder::SupportedCategories() noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                // Read before the lock: the handler list has its own.
                bool const canReport = m_midiMessageReportRequestedHandlers.HasHandlers();

                std::lock_guard<std::mutex> guard(m_lock);

                auto categories = static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::None);

                // A device declares a category when it has something to answer with. Declaring one and
                // then answering nothing is worse than not declaring it.
                if (m_deviceInfo != nullptr ||
                    m_channelList != nullptr ||
                    m_resourceList != nullptr ||
                    !m_programLists.empty() ||
                    !m_resources.empty())
                {
                    categories |= static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::PropertyExchange);
                }

                if (m_profilesAreManaged ? !m_managedProfiles.empty() : !m_profiles.empty())
                {
                    categories |= static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::ProfileConfiguration);
                }

                if (canReport && HasAnyReportableSupportLocked())
                {
                    categories |= static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::ProcessInquiry);
                }

                return static_cast<ci::MidiCapabilityInquiryCategories>(categories);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return ci::MidiCapabilityInquiryCategories::None;
            }
        }
        else
        {
            try
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto categories = static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::None);

                // A device declares a category when it has something to answer with. Declaring one and
                // then answering nothing is worse than not declaring it.
                if (m_deviceInfo != nullptr ||
                    m_channelList != nullptr ||
                    m_resourceList != nullptr ||
                    !m_programLists.empty() ||
                    !m_resources.empty())
                {
                    categories |= static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::PropertyExchange);
                }

                if (!m_profiles.empty())
                {
                    categories |= static_cast<uint32_t>(ci::MidiCapabilityInquiryCategories::ProfileConfiguration);
                }

                return static_cast<ci::MidiCapabilityInquiryCategories>(categories);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return ci::MidiCapabilityInquiryCategories::None;
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ReceivableMaximumSystemExclusiveSize(uint32_t const value) noexcept
    {
        // Every device that implements profiles or property exchange has to accept at least the
        // minimum, so a smaller declaration would be a device saying it cannot do what it does.
        auto const minimum = MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize();

        m_maximumSystemExclusiveSize = value < minimum ? minimum : value;
    }

    ci::MidiDeviceInfo MidiCapabilityInquiryDeviceResponder::DeviceInfo() noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        return m_deviceInfo;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::DeviceInfo(ci::MidiDeviceInfo const& value) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_deviceInfo = value;
    }

    ci::MidiChannelList MidiCapabilityInquiryDeviceResponder::ChannelList() noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        return m_channelList;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ChannelList(ci::MidiChannelList const& value) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_channelList = value;
    }

    ci::MidiResourceList MidiCapabilityInquiryDeviceResponder::ResourceList() noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        return m_resourceList;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ResourceList(ci::MidiResourceList const& value) noexcept
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_resourceList = value;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SetProgramList(
        winrt::hstring const& resourceId,
        ci::MidiProgramList const& programList) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                SubscriberList ended{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (programList == nullptr)
                    {
                        if (m_programLists.erase(std::wstring{ resourceId }) > 0)
                        {
                            ended = TakeSubscribersLocked(std::wstring{ ResourceProgramList }, std::wstring{ resourceId }, true);
                        }
                    }
                    else
                    {
                        m_programLists.insert_or_assign(std::wstring{ resourceId }, programList);
                    }
                }

                SendSubscriptionEnd(ended);
            }
            else
            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (programList == nullptr)
                {
                    m_programLists.erase(std::wstring{ resourceId });
                }
                else
                {
                    m_programLists.insert_or_assign(std::wstring{ resourceId }, programList);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    ci::MidiProgramList MidiCapabilityInquiryDeviceResponder::GetProgramList(
        winrt::hstring const& resourceId) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = m_programLists.find(std::wstring{ resourceId });

            return entry == m_programLists.end() ? nullptr : entry->second;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    std::string MidiCapabilityInquiryDeviceResponder::ResourceKey(
        winrt::hstring const& resource,
        winrt::hstring const& resourceId) noexcept
    {
        return ToNarrowString(resource) + "\x01" + ToNarrowString(resourceId);
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::StoredResourceIsPagedLocked(
        std::wstring const& resource) const
    {
        auto const prefix = ResourceKey(winrt::hstring{ resource }, winrt::hstring{});
        bool any{ false };

        for (auto entry = m_resources.lower_bound(prefix);
            entry != m_resources.end() && entry->first.compare(0, prefix.size(), prefix) == 0;
            ++entry)
        {
            json::JsonArray items{ nullptr };

            if (!json::JsonArray::TryParse(winrt::to_hstring(entry->second), items) || items == nullptr)
            {
                return false;
            }

            any = true;
        }

        return any;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SetResource(
        winrt::hstring const& resource,
        winrt::hstring const& resourceId,
        winrt::hstring const& jsonData) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                auto stored = ToSevenBitJson(jsonData);

                std::lock_guard<std::mutex> guard(m_lock);

                auto key = ResourceKey(resource, resourceId);

                // A Set decided against the old data must not overwrite this write.
                m_resourceRevisions.insert_or_assign(key, ++m_resourceRevisionCounter);
                m_resources.insert_or_assign(std::move(key), std::move(stored));
            }
            else
            {
                std::lock_guard<std::mutex> guard(m_lock);

                m_resources.insert_or_assign(ResourceKey(resource, resourceId), ToNarrowString(jsonData));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::RemoveResource(
        winrt::hstring const& resource,
        winrt::hstring const& resourceId) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                SubscriberList ended{};
                bool removed{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    removed = m_resources.erase(ResourceKey(resource, resourceId)) > 0;

                    if (removed)
                    {
                        m_resourceRevisions.erase(ResourceKey(resource, resourceId));
                        ended = TakeSubscribersLocked(std::wstring{ resource }, std::wstring{ resourceId }, true);
                    }
                }

                SendSubscriptionEnd(ended);

                return removed;
            }
            else
            {
                std::lock_guard<std::mutex> guard(m_lock);

                return m_resources.erase(ResourceKey(resource, resourceId)) > 0;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SetProfiles(
        uint8_t const deviceId,
        foundation::Collections::IIterable<ci::MidiProfileId> const& enabledProfiles,
        foundation::Collections::IIterable<ci::MidiProfileId> const& disabledProfiles) noexcept
    {
        try
        {
            ProfileSet set{};

            if (enabledProfiles != nullptr)
            {
                for (auto const& profileId : enabledProfiles)
                {
                    if (profileId != nullptr)
                    {
                        set.Enabled.push_back(profileId);
                    }
                }
            }

            if (disabledProfiles != nullptr)
            {
                for (auto const& profileId : disabledProfiles)
                {
                    if (profileId != nullptr)
                    {
                        set.Disabled.push_back(profileId);
                    }
                }
            }

            std::lock_guard<std::mutex> guard(m_lock);

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                // Once AddProfile has taken over, a legacy list isn't mixed into the managed table.
                if (m_profilesAreManaged)
                {
                    LOG_HR_MSG(E_ILLEGAL_METHOD_CALL, "SetProfiles ignored: this responder manages its profiles with AddProfile");
                    return;
                }
            }
            else
            {
                // The legacy list is always stored.
            }

            m_profiles.insert_or_assign(deviceId, set);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::Send(
        foundation::Collections::IVector<midi2::MidiMessage64> const& messages) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                midi2::MidiEndpointConnection connection{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    connection = m_connection;
                }

                if (connection == nullptr || messages == nullptr || messages.Size() == 0)
                {
                    return false;
                }

                auto packets = winrt::single_threaded_vector<midi2::IMidiUniversalPacket>();

                for (auto const& message : messages)
                {
                    packets.Append(message);
                }

                // The connection sends one packet at a time. Without this, two threads sending
                // System Exclusive on one group would interleave their packets.
                std::lock_guard<std::mutex> sendGuard(m_sendLock);

                return midi2::MidiEndpointConnection::SendMessageSucceeded(
                    connection.SendMultipleMessagesPacketList(packets));
            }
            else
            {
                midi2::MidiEndpointConnection connection{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    connection = m_connection;
                }

                if (connection == nullptr || messages == nullptr || messages.Size() == 0)
                {
                    return false;
                }

                auto packets = winrt::single_threaded_vector<midi2::IMidiUniversalPacket>();

                for (auto const& message : messages)
                {
                    packets.Append(message);
                }

                return midi2::MidiEndpointConnection::SendMessageSucceeded(
                    connection.SendMultipleMessagesPacketList(packets));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::InternalProcessSystemExclusivePacket(
        uint32_t const word0,
        uint32_t const word1,
        internal::MidiTimestamp const timestamp) noexcept
    {
        try
        {
            if (!m_isEnabled)
            {
                return false;
            }

            auto const group = midi2::MidiGroup(static_cast<uint8_t>((word0 >> 24) & 0x0F));

            auto const status = static_cast<uint8_t>((word0 >> 20) & 0x0F);
            auto const byteCount = static_cast<uint8_t>((word0 >> 16) & 0x0F);

            if (byteCount > 6)
            {
                return false;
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

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto& incoming = m_incomingByGroup[group.Index() & 0x0F];
                auto& incomingIsOpen = m_incomingIsOpenByGroup[group.Index() & 0x0F];

                if (status == 0x0 || status == 0x1)
                {
                    // A start while another transfer is open on this group means the previous
                    // one was abandoned.
                    incoming.clear();
                    incomingIsOpen = true;
                }
                else if (!incomingIsOpen)
                {
                    return false;
                }

                // A message longer than this device said it can receive is dropped rather than
                // collected without limit. The declared size counts F0 and F7.
                if (incoming.size() + byteCount + 2 > m_maximumSystemExclusiveSize)
                {
                    incoming.clear();
                    incomingIsOpen = false;

                    return false;
                }

                for (uint8_t i = 0; i < byteCount; i++)
                {
                    incoming.push_back(bytes[i]);
                }

                if (status == 0x0 || status == 0x3)
                {
                    completed.swap(incoming);
                    incomingIsOpen = false;
                }
            }
            else
            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (status == 0x0 || status == 0x1)
                {
                    // A start while another transfer is open means the previous one was abandoned.
                    m_incoming.clear();
                    m_incomingIsOpen = true;
                }
                else if (!m_incomingIsOpen)
                {
                    return false;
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
                // Part of a transfer that is still arriving. Whether it is ours is not yet known,
                // so it is not claimed.
                return false;
            }

            auto data = winrt::single_threaded_vector<uint8_t>();

            for (auto const value : completed)
            {
                data.Append(value);
            }

            if (!ci::MidiCapabilityInquiryMessage::IsCapabilityInquiryData(data))
            {
                return false;
            }

            auto const message = ci::MidiCapabilityInquiryMessage::FromSystemExclusiveData(data);

            if (message == nullptr || !message.IsValid())
            {
                return false;
            }

            HandleMessage(message, group, timestamp);

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleMessage(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        internal::MidiTimestamp const timestamp) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                HandleAddressedMessage(message, group, timestamp);
            }
            else
            {
                // Our own replies come back around some transports. Answering them would be a loop.
                auto const source = message.SourceMuid();

                if (source != nullptr)
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    for (auto const& entry : m_muids)
                    {
                        if (entry.second != nullptr &&
                            entry.second.AsCombined28BitValue() == source.AsCombined28BitValue())
                        {
                            return;
                        }
                    }
                }

                bool handled{ false };

                switch (message.MessageType())
                {
                case ci::MidiCapabilityInquiryMessageType::Discovery:
                    HandleDiscovery(message, group);
                    handled = true;
                    break;

                case ci::MidiCapabilityInquiryMessageType::PropertyExchangeCapabilitiesInquiry:
                    // Answered in the version it asked in. This message grew two bytes in 1.2 and a
                    // 1.1 initiator reads a fixed length.
                    Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesReply(
                        0, group, MuidForReply(), message.SourceMuid(), 1, message.SourceVersion()));
                    handled = true;
                    break;

                case ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry:
                    HandlePropertyGet(message, group);
                    handled = true;
                    break;

                case ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry:
                    HandleSubscription(message, group);
                    handled = true;
                    break;

                case ci::MidiCapabilityInquiryMessageType::InvalidateMuid:
                    // An initiator withdrawing its identifier takes its subscriptions with it, or this
                    // responder would keep sending updates to a device that is no longer there.
                    if (message.SourceMuid() != nullptr)
                    {
                        auto const gone = message.SourceMuid().AsCombined28BitValue();

                        std::lock_guard<std::mutex> guard(m_lock);

                        for (auto entry = m_subscribers.begin(); entry != m_subscribers.end(); )
                        {
                            entry = (entry->second.InitiatorMuid == gone)
                                ? m_subscribers.erase(entry)
                                : std::next(entry);
                        }
                    }
                    break;

                case ci::MidiCapabilityInquiryMessageType::ProfileInquiry:
                    HandleProfileInquiry(message, group);
                    handled = true;
                    break;

                case ci::MidiCapabilityInquiryMessageType::EndpointInquiry:
                    handled = HandleEndpointInquiry(message, group);
                    break;

                default:
                    break;
                }

                if (!handled)
                {
                    auto const args = winrt::make<MidiCapabilityInquiryMessageReceivedEventArgs>(
                        message, group, timestamp);

                    m_messageReceivedEvent(*this, args);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleDiscovery(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                auto const data = message.Data();

                if (data != nullptr && data.Size() >= 29 && message.SourceMuid() != nullptr)
                {
                    uint8_t sizeBytes[4]
                    {
                        data.GetAt(25), data.GetAt(26), data.GetAt(27), data.GetAt(28)
                    };

                    auto const declared = native::ReadMuid(sizeBytes);

                    std::lock_guard<std::mutex> guard(m_lock);

                    m_initiatorMaximumSystemExclusiveSizes.insert_or_assign(
                        message.SourceMuid().AsCombined28BitValue(), declared);
                }

                // The format a peer used in Discovery is evidence about which version of
                // MIDI-CI it understands, so a later Set in a different format gets no Timeout Wait.
                if (message.SourceMuid() != nullptr)
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    m_peerDiscoveryFormats.insert_or_assign(
                        message.SourceMuid().AsCombined28BitValue(), message.SourceVersion());
                }

                midi2enum::MidiDeclaredDeviceIdentity identity{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    identity = m_identity;
                }

                auto const categories = SupportedCategories();

                // One reply per block that answers on this group. A block that is inactive,
                // doesn't include the group or doesn't declare MIDI-CI says nothing.
                for (auto const& block : EligibleBlocksFor(group.Index()))
                {
                    auto const reply = MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
                        0,
                        group,
                        block.Muid,
                        message.SourceMuid(),
                        identity,
                        categories,
                        m_maximumSystemExclusiveSize,
                        message.OutputPathId(),
                        block.IsImplicit ? native::DeviceIdFunctionBlock : block.Key);

                    if (reply == nullptr || reply.Size() == 0)
                    {
                        continue;
                    }

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        if (m_sentDiscoveryReplies.size() >= RememberedDiscoveryReplyCount)
                        {
                            m_sentDiscoveryReplies.erase(m_sentDiscoveryReplies.begin());
                        }

                        m_sentDiscoveryReplies.push_back(PayloadFromPackets(reply));
                    }

                    Send(reply);
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
        else
        {
            try
            {
                // What the initiator said it can receive. Replies to it are sized against that rather
                // than against what this device is able to send.
                auto const data = message.Data();

                if (data != nullptr && data.Size() >= 29 && message.SourceMuid() != nullptr)
                {
                    uint8_t sizeBytes[4]
                    {
                        data.GetAt(25), data.GetAt(26), data.GetAt(27), data.GetAt(28)
                    };

                    auto const declared = native::ReadMuid(sizeBytes);

                    std::lock_guard<std::mutex> guard(m_lock);

                    m_initiatorMaximumSystemExclusiveSizes.insert_or_assign(
                        message.SourceMuid().AsCombined28BitValue(), declared);
                }

                midi2enum::MidiDeclaredDeviceIdentity identity{ nullptr };
                std::vector<std::pair<uint8_t, ci::MidiUniqueId>> blocks{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    identity = m_identity;

                    for (auto const& entry : m_muids)
                    {
                        blocks.push_back(entry);
                    }
                }

                // A device which has not drawn an identifier yet still has to answer, so the first
                // Discovery is what brings function block zero into being.
                if (blocks.empty())
                {
                    blocks.push_back({ (uint8_t)0, GetMuid(0) });
                }

                auto const categories = SupportedCategories();

                // A reply per function block, each with its own identifier, which is what the
                // specification means by an identifier belonging to a function block.
                for (auto const& block : blocks)
                {
                    Send(MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
                        0,
                        group,
                        block.second,
                        message.SourceMuid(),
                        identity,
                        categories,
                        m_maximumSystemExclusiveSize,
                        message.OutputPathId(),
                        block.first));
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleProfileInquiry(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            auto enabled = winrt::single_threaded_vector<ci::MidiProfileId>();
            auto disabled = winrt::single_threaded_vector<ci::MidiProfileId>();

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_profiles.find(message.DeviceId());

                if (entry != m_profiles.end())
                {
                    for (auto const& profileId : entry->second.Enabled) { enabled.Append(profileId); }
                    for (auto const& profileId : entry->second.Disabled) { disabled.Append(profileId); }
                }
            }

            // A device with no profiles at the address it was asked about still replies, with both
            // lists empty. That is a real answer and not the same as saying nothing.
            Send(MidiCapabilityInquiryMessageBuilder::BuildProfileInquiryReply(
                0, group, message.DeviceId(), MuidForReply(), message.SourceMuid(), enabled, disabled));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::HandleEndpointInquiry(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            if (!message.HasEndpointFields() ||
                message.EndpointStatus() != native::EndpointStatusProductInstanceId)
            {
                return false;
            }

            winrt::hstring productInstanceId{};

            {
                std::lock_guard<std::mutex> guard(m_lock);
                productInstanceId = m_productInstanceId;
            }

            // Encoded exactly as the Product Instance Id Notification encodes it, so the two agree.
            auto const id = internal::Utf8FromWString(internal::TruncateToUtf8ByteCount(
                std::wstring{ productInstanceId }, native::ProductInstanceIdMaximumByteCount));

            auto information = winrt::single_threaded_vector<uint8_t>();

            for (auto const character : id)
            {
                information.Append(static_cast<uint8_t>(character));
            }

            // Empty when the id is not one the specification allows.
            auto const reply = MidiCapabilityInquiryMessageBuilder::BuildEndpointReply(
                0, group, MuidForReply(), message.SourceMuid(), native::EndpointStatusProductInstanceId, information);

            if (reply == nullptr || reply.Size() == 0)
            {
                return false;
            }

            Send(reply);

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    bool MidiCapabilityInquiryDeviceResponder::HasPropertyExchangeLocked() const noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return m_deviceInfo != nullptr ||
                m_channelList != nullptr ||
                m_resourceList != nullptr ||
                !m_programLists.empty() ||
                !m_resources.empty() ||
                !m_canSet.empty();
        }
        else
        {
            return m_deviceInfo != nullptr ||
                m_channelList != nullptr ||
                m_resourceList != nullptr ||
                !m_programLists.empty() ||
                !m_resources.empty();
        }
    }

    std::string MidiCapabilityInquiryDeviceResponder::BuildResourceListJson() noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                struct Listed
                {
                    std::wstring Resource{};
                    bool CanPaginate{ false };
                    bool IsStoredJson{ false };
                    bool CanSubscribe{ false };
                    std::wstring CanSet{};
                };

                std::vector<Listed> listed{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    // ResourceList never lists itself (M2-103-UM section 9.1). DeviceInfo is
                    // always there when property exchange is, because every such device has one.
                    if (m_deviceInfo != nullptr || HasPropertyExchangeLocked())
                    {
                        listed.push_back({ std::wstring{ ResourceDeviceInfo }, false, false, false });
                    }

                    if (m_channelList != nullptr) { listed.push_back({ std::wstring{ ResourceChannelList }, false, false, false }); }
                    if (!m_programLists.empty()) { listed.push_back({ std::wstring{ ResourceProgramList }, true, false, false }); }

                    for (auto const& stored : m_resources)
                    {
                        auto const name = std::wstring{ winrt::to_hstring(stored.first.substr(0, stored.first.find('\x01'))) };

                        if (name.empty() ||
                            name == ResourceDeviceInfo ||
                            name == ResourceResourceList ||
                            name == ResourceChannelList ||
                            name == ResourceProgramList)
                        {
                            continue;
                        }

                        auto const already = std::find_if(listed.begin(), listed.end(),
                            [&name](Listed const& item) { return item.Resource == name; });

                        if (already == listed.end())
                        {
                            listed.push_back({ name, false, true, false });
                        }
                    }

                    // A resource the application lets initiators set is listed before it has data.
                    for (auto const& settable : m_canSet)
                    {
                        auto const already = std::find_if(listed.begin(), listed.end(),
                            [&settable](Listed const& item) { return item.Resource == settable.first; });

                        if (already == listed.end())
                        {
                            listed.push_back({ settable.first, false, true, false });
                        }
                    }

                    for (auto& item : listed)
                    {
                        item.CanSubscribe = m_subscribableResources.count(item.Resource) > 0;
                        item.CanSet = EffectiveCanSetLocked(item.Resource);
                    }
                }

                auto list = winrt::make<MidiResourceList>();

                for (auto const& item : listed)
                {
                    auto entry = winrt::make<MidiResourceListEntry>(winrt::hstring{ item.Resource });

                    entry.CanPaginate(item.CanPaginate);
                    entry.CanSubscribe(item.CanSubscribe);
                    entry.CanSet(winrt::hstring{ item.CanSet });

                    // A stored resource is served as JSON text, whatever its name's own defaults say.
                    if (item.IsStoredJson)
                    {
                        entry.MediaTypes().Clear();
                        entry.MediaTypes().Append(L"application/json");
                        entry.Encodings().Clear();
                        entry.Encodings().Append(L"ASCII");
                    }

                    list.Entries().Append(entry);
                }

                return ToSevenBitJson(list.GetJson().Stringify());
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return "[]";
            }
        }
        else
        {
            try
            {
                auto list = winrt::make<MidiResourceList>();

                auto addEntry = [&list](std::wstring_view const resource, bool const canPaginate)
                {
                    auto entry = winrt::make<MidiResourceListEntry>(winrt::hstring{ resource });

                    entry.CanPaginate(canPaginate);

                    list.Entries().Append(entry);
                };

                // ResourceList always describes itself, which is what lets an initiator ask for it
                // without having been told it exists.
                addEntry(ResourceResourceList, false);

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (m_deviceInfo != nullptr) { addEntry(ResourceDeviceInfo, false); }
                    if (m_channelList != nullptr) { addEntry(ResourceChannelList, false); }
                    if (!m_programLists.empty()) { addEntry(ResourceProgramList, true); }

                    for (auto const& entry : list.Entries())
                    {
                        if (m_subscribableResources.count(std::wstring{ entry.Resource() }) > 0)
                        {
                            entry.CanSubscribe(true);
                        }
                    }
                }

                return ToNarrowString(list.GetJson().Stringify());
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return "[]";
            }
        }
    }

    _Use_decl_annotations_
    std::string MidiCapabilityInquiryDeviceResponder::ResourceDataFor(
        winrt::hstring const& resource,
        winrt::hstring const& resourceId,
        int32_t const offset,
        int32_t const limit,
        int32_t& totalCount) noexcept
    {
        totalCount = -1;

        try
        {
            if (resource == winrt::hstring{ ResourceResourceList })
            {
                ci::MidiResourceList supplied{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    supplied = m_resourceList;
                }

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    if (supplied != nullptr)
                    {
                        // GetJson makes a new array, so taking out a self entry here leaves the
                        // application's list as it was.
                        auto served = supplied.GetJson();

                        for (uint32_t i = served.Size(); i > 0; i--)
                        {
                            auto const value = served.GetAt(i - 1);

                            if (value.ValueType() == json::JsonValueType::Object &&
                                SafeGetNamedString(value.GetObject(), ResourceNameKey) == winrt::hstring{ ResourceResourceList })
                            {
                                served.RemoveAt(i - 1);
                            }
                        }

                        // Once the SDK decides Sets, canSet in the list says what it will accept.
                        {
                            std::lock_guard<std::mutex> guard(m_lock);

                            if (m_setsAreManaged)
                            {
                                for (auto const& value : served)
                                {
                                    if (value.ValueType() != json::JsonValueType::Object)
                                    {
                                        continue;
                                    }

                                    auto const object = value.GetObject();
                                    auto const name = SafeGetNamedString(object, ResourceNameKey);
                                    auto const canSet = EffectiveCanSetLocked(std::wstring{ name });

                                    if (canSet != std::wstring_view{ MidiResourceListEntry::CanSetNone() } || object.HasKey(L"canSet"))
                                    {
                                        object.SetNamedValue(L"canSet", json::JsonValue::CreateStringValue(canSet));
                                    }
                                }
                            }
                        }

                        // Paging is advertised only where the SDK pages: a ProgramList, and stored
                        // data that's a JSON array (M2-103-UM section 8.6.2).
                        {
                            std::lock_guard<std::mutex> guard(m_lock);

                            for (auto const& value : served)
                            {
                                if (value.ValueType() != json::JsonValueType::Object)
                                {
                                    continue;
                                }

                                auto const object = value.GetObject();
                                auto const name = SafeGetNamedString(object, ResourceNameKey);

                                bool advertised = native::ResourceListDefaultsFor(winrt::to_string(name).c_str()).CanPaginate;

                                if (object.HasKey(L"canPaginate"))
                                {
                                    auto const declared = object.GetNamedValue(L"canPaginate");

                                    if (declared.ValueType() == json::JsonValueType::Boolean)
                                    {
                                        advertised = declared.GetBoolean();
                                    }
                                }

                                if (!advertised ||
                                    name == winrt::hstring{ ResourceProgramList } ||
                                    StoredResourceIsPagedLocked(std::wstring{ name }))
                                {
                                    continue;
                                }

                                object.SetNamedValue(L"canPaginate", json::JsonValue::CreateBooleanValue(false));
                            }
                        }

                        return ToSevenBitJson(served.Stringify());
                    }

                    return BuildResourceListJson();
                }
                else
                {
                    if (supplied != nullptr)
                    {
                        return ToNarrowString(supplied.GetJson().Stringify());
                    }

                    return BuildResourceListJson();
                }
            }

            if (resource == winrt::hstring{ ResourceDeviceInfo })
            {
                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    ci::MidiDeviceInfo supplied{ nullptr };
                    midi2enum::MidiDeclaredDeviceIdentity identity{ nullptr };
                    winrt::hstring endpointName{};

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        if (m_deviceInfo == nullptr && !HasPropertyExchangeLocked())
                        {
                            return {};
                        }

                        supplied = m_deviceInfo;
                        identity = m_identity;
                        endpointName = m_endpointName;
                    }

                    // Served from a copy, so the identity this responder declared in Discovery
                    // is the one reported, and the application's object is left alone.
                    if (identity == nullptr && supplied != nullptr)
                    {
                        identity = supplied.Identity();
                    }

                    auto served = winrt::make<MidiDeviceInfo>(identity);

                    if (supplied != nullptr)
                    {
                        served.Manufacturer(supplied.Manufacturer());
                        served.Family(supplied.Family());
                        served.Model(supplied.Model());
                        served.Version(supplied.Version());
                    }

                    // The endpoint name is the one name every virtual device has. Nothing is
                    // made up for the manufacturer, family or version.
                    if (served.Model().empty())
                    {
                        served.Model(endpointName);
                    }

                    return ToSevenBitJson(served.GetJson().Stringify());
                }
                else
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (m_deviceInfo == nullptr)
                    {
                        return {};
                    }

                    return ToNarrowString(m_deviceInfo.GetJson().Stringify());
                }
            }

            if (resource == winrt::hstring{ ResourceChannelList })
            {
                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    ci::MidiChannelList channelList{ nullptr };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);
                        channelList = m_channelList;
                    }

                    if (channelList == nullptr)
                    {
                        return {};
                    }

                    return ToSevenBitJson(channelList.GetJson().Stringify());
                }
                else
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (m_channelList == nullptr)
                    {
                        return {};
                    }

                    return ToNarrowString(m_channelList.GetJson().Stringify());
                }
            }

            if (resource == winrt::hstring{ ResourceProgramList })
            {
                ci::MidiProgramList programList{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_programLists.find(std::wstring{ resourceId });

                    if (entry != m_programLists.end())
                    {
                        programList = entry->second;
                    }
                    else if (resourceId.empty())
                    {
                        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                        {
                            // A request with no resource id against a device with one list means
                            // that list. With several, M2-103-UM section 8.5 needs a resId to pick one.
                            if (m_programLists.size() == 1)
                            {
                                programList = m_programLists.begin()->second;
                            }
                        }
                        else
                        {
                            // A request with no resource id against a device with one list means that
                            // list, which is the common case and worth not refusing.
                            if (!m_programLists.empty())
                            {
                                programList = m_programLists.begin()->second;
                            }
                        }
                    }
                }

                if (programList == nullptr)
                {
                    return {};
                }

                totalCount = static_cast<int32_t>(programList.Entries().Size());

                if (offset < 0 || limit <= 0)
                {
                    if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                    {
                        return ToSevenBitJson(programList.GetJson().Stringify());
                    }
                    else
                    {
                        return ToNarrowString(programList.GetJson().Stringify());
                    }
                }

                // Paging is the initiator's choice, so the slice is cut here rather than the whole
                // list being sent and trimmed at the other end.
                auto page = winrt::make<MidiProgramList>();

                for (int32_t i = offset; i < offset + limit && i < totalCount; i++)
                {
                    page.Entries().Append(programList.Entries().GetAt((uint32_t)i));
                }

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    return ToSevenBitJson(page.GetJson().Stringify());
                }
                else
                {
                    return ToNarrowString(page.GetJson().Stringify());
                }
            }

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                std::string stored{};
                ci::MidiResourceList resourceList{ nullptr };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_resources.find(ResourceKey(resource, resourceId));

                    if (entry == m_resources.end())
                    {
                        return {};
                    }

                    stored = entry->second;
                    resourceList = m_resourceList;
                }

                // M2-103-UM section 8.6.2: a resource the application declared with canPaginate is
                // a JSON array, sliced by offset and limit, with totalCount in the reply.
                auto const declared = resourceList == nullptr ? nullptr : resourceList.GetEntry(resource);

                if (declared == nullptr || !declared.CanPaginate())
                {
                    return stored;
                }

                json::JsonArray items{ nullptr };

                if (!json::JsonArray::TryParse(winrt::to_hstring(stored), items) || items == nullptr)
                {
                    return stored;
                }

                totalCount = static_cast<int32_t>(items.Size());

                if (offset < 0 || limit <= 0)
                {
                    return stored;
                }

                json::JsonArray page{};

                for (int64_t i = offset; i < static_cast<int64_t>(offset) + limit && i < totalCount; i++)
                {
                    page.Append(items.GetAt(static_cast<uint32_t>(i)));
                }

                return ToSevenBitJson(page.Stringify());
            }
            else
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_resources.find(ResourceKey(resource, resourceId));

                return entry == m_resources.end() ? std::string{} : entry->second;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return {};
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandlePropertyGet(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            auto const header = message.Header();

            auto const resource = SafeGetNamedString(header, ResourceNameKey);
            auto const resourceId = SafeGetNamedString(header, ResourceIdKey);

            auto const offset = SafeGetNamedInteger(header, OffsetKey, -1);
            auto const limit = SafeGetNamedInteger(header, LimitKey, -1);

            int32_t totalCount{ -1 };

            auto const data = resource.empty()
                ? std::string{}
                : ResourceDataFor(resource, resourceId, offset, limit, totalCount);

            json::JsonObject replyHeader{};

            if (data.empty())
            {
                // 404 is how the specification has a device say it does not have that resource,
                // which is different from it refusing to answer at all.
                replyHeader.SetNamedValue(
                    winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(404));

                Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                    0,
                    group,
                    ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply,
                    MuidForReply(),
                    message.SourceMuid(),
                    message.RequestId(),
                    replyHeader,
                    nullptr,
                    m_maximumSystemExclusiveSize));

                return;
            }

            replyHeader.SetNamedValue(
                winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(200));

            if (totalCount >= 0)
            {
                replyHeader.SetNamedValue(
                    winrt::hstring{ TotalCountKey },
                    json::JsonValue::CreateNumberValue(totalCount));
            }

            // Sized against what the initiator declared it can receive rather than against what we
            // can send. It said so in its Discovery message; a device we have not heard from gets
            // the minimum every implementation is required to accept.
            auto initiatorMaximum = MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize();

            if (message.SourceMuid() != nullptr)
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_initiatorMaximumSystemExclusiveSizes.find(
                    message.SourceMuid().AsCombined28BitValue());

                if (entry != m_initiatorMaximumSystemExclusiveSizes.end() &&
                    entry->second > initiatorMaximum)
                {
                    initiatorMaximum = entry->second;
                }
            }

            Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                group,
                ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply,
                MuidForReply(),
                message.SourceMuid(),
                message.RequestId(),
                replyHeader,
                ToByteVector(data),
                initiatorMaximum));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ServePropertyGet(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            auto const peer = message.SourceMuid();

            if (peer == nullptr)
            {
                return;
            }

            auto const header = message.Header();
            auto const initiator = peer.AsCombined28BitValue();
            auto const requestId = message.RequestId();

            // Read here, on the thread that set it for this message.
            auto const local = MuidForReply();

            // Sized against what the initiator declared it can receive. An initiator we haven't
            // heard a Discovery from gets the minimum every implementation must accept.
            auto const initiatorMaximum = MaximumSystemExclusiveSizeFor(initiator);

            auto const sendStatus = [&](int32_t const status, std::wstring_view const statusMessage)
            {
                json::JsonObject statusHeader{};

                statusHeader.SetNamedValue(
                    winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(status));

                if (!statusMessage.empty())
                {
                    statusHeader.SetNamedValue(
                        winrt::hstring{ MessageKey }, json::JsonValue::CreateStringValue(winrt::hstring{ statusMessage }));
                }

                Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                    0,
                    group,
                    ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply,
                    local,
                    peer,
                    requestId,
                    statusHeader,
                    nullptr,
                    initiatorMaximum));
            };

            // M2-103-UM sections 15.2 and 15.3: the responder does flow control on no resource.
            // A flowControl that isn't a Boolean is a wrong-typed header field, which is 400 here as
            // it is for a Set.
            if (header != nullptr && header.HasKey(winrt::hstring{ FlowControlKey }))
            {
                auto const flowControl = header.GetNamedValue(winrt::hstring{ FlowControlKey });

                if (flowControl.ValueType() != json::JsonValueType::Boolean)
                {
                    sendStatus(400, {});
                    return;
                }

                if (flowControl.GetBoolean())
                {
                    sendStatus(406, FlowControlNotSupported);
                    return;
                }
            }

            // M2-103-UM Table 13: mutualEncoding is the encoding the reply's data has to be in. One
            // that isn't text is a wrong-typed header field.
            std::optional<winrt::hstring> requestedEncoding{};

            if (header != nullptr && header.HasKey(winrt::hstring{ MutualEncodingKey }))
            {
                auto const encoding = header.GetNamedValue(winrt::hstring{ MutualEncodingKey });

                if (encoding.ValueType() != json::JsonValueType::String)
                {
                    sendStatus(400, {});
                    return;
                }

                requestedEncoding = encoding.GetString();
            }

            auto const resource = SafeGetNamedString(header, ResourceNameKey);
            auto const resourceId = SafeGetNamedString(header, ResourceIdKey);

            auto const offset = SafeGetNamedInteger(header, OffsetKey, -1);
            auto const limit = SafeGetNamedInteger(header, LimitKey, -1);

            int32_t totalCount{ -1 };

            auto const data = resource.empty()
                ? std::string{}
                : ResourceDataFor(resource, resourceId, offset, limit, totalCount);

            if (data.empty())
            {
                // 404 says the device doesn't have that resource, which is different from it
                // refusing to answer at all.
                sendStatus(404, {});
                return;
            }

            // The data is only ever sent as ASCII, and M2-103-UM Table 14 says a reply's
            // mutualEncoding matches the inquiry's, so any other encoding is refused.
            if (requestedEncoding.has_value() && *requestedEncoding != winrt::hstring{ AsciiEncoding })
            {
                sendStatus(415, AsciiEncodingOnly);
                return;
            }

            json::JsonObject replyHeader{};

            replyHeader.SetNamedValue(
                winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(200));

            // M2-103-UM Table 14: a reply's mutualEncoding matches the inquiry's. Only an explicit
            // ASCII gets this far, and it's echoed.
            if (requestedEncoding.has_value())
            {
                replyHeader.SetNamedValue(
                    winrt::hstring{ MutualEncodingKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ AsciiEncoding }));
            }

            if (totalCount >= 0)
            {
                replyHeader.SetNamedValue(
                    winrt::hstring{ TotalCountKey },
                    json::JsonValue::CreateNumberValue(totalCount));
            }

            auto const messages = MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                group,
                ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply,
                local,
                peer,
                requestId,
                replyHeader,
                ToByteVector(data),
                initiatorMaximum);

            if (messages == nullptr || CountSystemExclusiveMessages(messages) <= 1)
            {
                Send(messages);
                return;
            }

            // Registered before this returns, so a NAK or Notify read right after the Get finds
            // it. A new Get with the same Request ID stops the old reply.
            uint64_t generation{ 0 };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                generation = m_outgoingStops.Register(
                    initiator,
                    static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry),
                    requestId);
            }

            // M2-103-UM section 12.1.2: the reply stops at once when the initiator ends it, which
            // only works if this thread is free to read that NAK.
            SendReplyInBackground(messages, initiator, requestId, generation);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::SendReplyInBackground(
        foundation::Collections::IVector<midi2::MidiMessage64> messages,
        uint32_t const initiatorMuid,
        uint8_t const requestId,
        uint64_t const generation)
    {
        auto strongThis{ get_strong() };

        auto const type = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry);

        try
        {
            co_await winrt::resume_background();

            SendChunksUntilStopped(messages, initiatorMuid, type, requestId, generation);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                std::lock_guard<std::mutex> guard(m_lock);
                m_outgoingStops.Remove(initiatorMuid, type, requestId, generation);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SendChunksUntilStopped(
        foundation::Collections::IVector<midi2::MidiMessage64> const& messages,
        uint32_t const initiatorMuid,
        uint8_t const messageType,
        uint8_t const requestId,
        uint64_t const generation) noexcept
    {
        bool sentAny{ false };

        try
        {
            for (auto const& chunk : SplitSystemExclusiveMessages(messages))
            {
                bool live{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    live = m_outgoingStops.IsLive(initiatorMuid, messageType, requestId, generation) &&
                        m_connection != nullptr;
                }

                if (!live || !m_isEnabled)
                {
                    break;
                }

                if (!Send(chunk))
                {
                    break;
                }

                sentAny = true;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_outgoingStops.Remove(initiatorMuid, messageType, requestId, generation);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return sentAny;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::StopOutgoingTransfers(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        try
        {
            auto const source = message.SourceMuid();

            if (source == nullptr)
            {
                return;
            }

            auto const initiator = source.AsCombined28BitValue();
            auto const getType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry);
            auto const updateType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry);

            if (message.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                // M2-103-UM sections 12.1.2 and 12.2.3: a NAK names what it ends by type, and by
                // Request ID in its first status detail byte, whatever its status code.
                if (!message.HasAcknowledgmentFields())
                {
                    return;
                }

                auto const original = static_cast<uint8_t>(message.OriginalMessageType());

                if (original != getType && original != updateType)
                {
                    return;
                }

                auto const details = message.StatusDetails();

                if (details == nullptr || details.Size() == 0)
                {
                    return;
                }

                std::lock_guard<std::mutex> guard(m_lock);
                m_outgoingStops.Stop(initiator, original, details.GetAt(0));
            }
            else if (message.MessageType() == ci::MidiCapabilityInquiryMessageType::PropertyNotify)
            {
                if (!message.HasPropertyExchangeFields())
                {
                    return;
                }

                auto const status = SafeGetNamedInteger(message.Header(), StatusKey, 0);

                if (status != NotifyStatusTerminate && status != NotifyStatusTimeout)
                {
                    return;
                }

                std::lock_guard<std::mutex> guard(m_lock);
                m_outgoingStops.Stop(initiator, getType, message.RequestId());
                m_outgoingStops.Stop(initiator, updateType, message.RequestId());
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    uint8_t MidiCapabilityInquiryDeviceResponder::NextRequestId() noexcept
    {
        // Zero is legal but is what an implementation that never set one sends, so it is skipped.
        auto const value = m_nextRequestId.fetch_add(1);

        return (value == 0 || value > 0x7F) ? (m_nextRequestId = 1, (uint8_t)1) : value;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TryAllocateUpdateRequestIdLocked(
        uint32_t const initiatorMuid,
        std::wstring const& subscribeId,
        uint8_t& requestId)
    {
        requestId = 0;

        auto& updates = m_outstandingUpdates[initiatorMuid];

        auto const now = GetTickCount64();

        ExpireUnansweredUpdatesLocked(updates, now);

        // Held messages go first, in the order they were held.
        if (!updates.Held.empty() || updates.HeldMessageGoingOut)
        {
            return false;
        }

        return TryTakeUpdateSlotLocked(updates, subscribeId, now, requestId);
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TryTakeUpdateSlotLocked(
        InitiatorUpdates& updates,
        std::wstring const& subscribeId,
        uint64_t const now,
        uint8_t& requestId)
    {
        requestId = 0;

        // M2-103-UM section 5.3: no more unanswered at once than the initiator takes.
        if (updates.Sent.size() >= std::max<size_t>(updates.Limit, 1))
        {
            return false;
        }

        if (!updates.Pool.TryAllocate(requestId))
        {
            return false;
        }

        OutstandingUpdate sent{};
        sent.SubscribeId = subscribeId;
        sent.SentAt = now;

        updates.Sent.insert_or_assign(requestId, sent);

        return true;
    }

    _Use_decl_annotations_
    uint64_t MidiCapabilityInquiryDeviceResponder::ExpireUnansweredUpdatesLocked(
        InitiatorUpdates& updates,
        uint64_t const now) noexcept
    {
        uint64_t nextDue{ 0 };

        for (auto entry = updates.Sent.begin(); entry != updates.Sent.end(); )
        {
            auto const age = now - entry->second.SentAt;

            if (age >= UnansweredSubscriptionMessageLifetimeMilliseconds)
            {
                updates.Pool.Release(entry->first);
                entry = updates.Sent.erase(entry);
            }
            else
            {
                auto const remaining = UnansweredSubscriptionMessageLifetimeMilliseconds - age;

                nextDue = (nextDue == 0 || remaining < nextDue) ? remaining : nextDue;
                entry = std::next(entry);
            }
        }

        return nextDue;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ReleaseUpdateRequestIdLocked(
        uint32_t const initiatorMuid,
        uint8_t const requestId) noexcept
    {
        auto const updates = m_outstandingUpdates.find(initiatorMuid);

        if (updates == m_outstandingUpdates.end())
        {
            return;
        }

        updates->second.Sent.erase(static_cast<uint8_t>(requestId & 0x7F));
        updates->second.Pool.Release(requestId);
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::HandleSubscriptionAnswer(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        try
        {
            auto const source = message.SourceMuid();

            if (source == nullptr)
            {
                return false;
            }

            auto const initiator = source.AsCombined28BitValue();
            auto const isReply = message.MessageType() == ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply;

            uint8_t requestId{ 0 };
            int32_t status{ 0 };

            if (isReply)
            {
                requestId = message.RequestId();
                status = SafeGetNamedInteger(message.Header(), StatusKey, 0);
            }
            else
            {
                // A NAK names the message it refuses by type, and by Request ID in its first
                // status detail byte.
                if (!message.HasAcknowledgmentFields() ||
                    message.OriginalMessageType() != ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry)
                {
                    return false;
                }

                auto const details = message.StatusDetails();

                if (details == nullptr || details.Size() == 0)
                {
                    return false;
                }

                requestId = details.GetAt(0);
            }

            bool wake{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const updates = m_outstandingUpdates.find(initiator);

                if (updates == m_outstandingUpdates.end())
                {
                    return false;
                }

                auto const sent = updates->second.Sent.find(static_cast<uint8_t>(requestId & 0x7F));

                if (sent == updates->second.Sent.end())
                {
                    return false;
                }

                auto const subscribeId = sent->second.SubscribeId;

                ReleaseUpdateRequestIdLocked(initiator, requestId);

                // An initiator that answers an update with an error, 404 included, no longer wants
                // it. A NAK refuses only that one message.
                if (isReply && (status < 200 || status > 299) && !subscribeId.empty())
                {
                    auto const subscriber = m_subscribers.find(subscribeId);

                    if (subscriber != m_subscribers.end() && subscriber->second.InitiatorMuid == initiator)
                    {
                        m_subscribers.erase(subscriber);
                    }
                }

                // The answer makes room for a held message.
                wake = !updates->second.Held.empty();
            }

            if (wake)
            {
                WakeHeldSubscriptionMessageSender();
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
    uint32_t MidiCapabilityInquiryDeviceResponder::MaximumSystemExclusiveSizeFor(
        uint32_t const initiatorMuid) noexcept
    {
        auto maximum = MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize();

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = m_initiatorMaximumSystemExclusiveSizes.find(initiatorMuid);

            if (entry != m_initiatorMaximumSystemExclusiveSizes.end() && entry->second > maximum)
            {
                maximum = entry->second;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return maximum;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SetResourceSubscribable(
        winrt::hstring const& resource,
        bool const canSubscribe) noexcept
    {
        try
        {
            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                SubscriberList ended{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (canSubscribe)
                    {
                        m_subscribableResources.insert(std::wstring{ resource });
                        return;
                    }

                    m_subscribableResources.erase(std::wstring{ resource });

                    ended = TakeSubscribersLocked(std::wstring{ resource }, std::wstring{}, false);
                }

                SendSubscriptionEnd(ended);
            }
            else
            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (canSubscribe)
                {
                    m_subscribableResources.insert(std::wstring{ resource });
                    return;
                }

                m_subscribableResources.erase(std::wstring{ resource });

                // Anyone already subscribed is dropped with it. They are told the next time an update
                // would have gone out, which is the only moment the responder speaks unprompted.
                for (auto entry = m_subscribers.begin(); entry != m_subscribers.end(); )
                {
                    entry = (entry->second.Resource == std::wstring{ resource })
                        ? m_subscribers.erase(entry)
                        : std::next(entry);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    MidiCapabilityInquiryDeviceResponder::SubscriberList MidiCapabilityInquiryDeviceResponder::TakeSubscribersLocked(
        std::wstring const& resource,
        std::wstring const& resourceId,
        bool const matchResourceId)
    {
        SubscriberList taken{};

        for (auto entry = m_subscribers.begin(); entry != m_subscribers.end(); )
        {
            if (entry->second.Resource == resource &&
                (!matchResourceId || entry->second.ResourceId == resourceId))
            {
                taken.emplace_back(entry->first, entry->second);
                entry = m_subscribers.erase(entry);
            }
            else
            {
                entry = std::next(entry);
            }
        }

        return taken;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SendSubscriptionEnd(
        SubscriberList const& ended) noexcept
    {
        if (!m_isEnabled)
        {
            return;
        }

        for (auto const& subscriber : ended)
        {
            try
            {
                if (subscriber.second.InitiatorId == nullptr)
                {
                    continue;
                }

                uint8_t requestId{ 0 };
                bool held{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (!TryAllocateUpdateRequestIdLocked(subscriber.second.InitiatorMuid, std::wstring{}, requestId))
                    {
                        if (m_connection == nullptr)
                        {
                            continue;
                        }

                        // M2-103-UM section 5.3: the end waits its turn, in place of any update
                        // held for the subscription.
                        HoldSubscriptionMessageLocked(subscriber.first, subscriber.second, true);
                        held = true;
                    }
                }

                if (held)
                {
                    WakeHeldSubscriptionMessageSender();
                    continue;
                }

                (void)SendSubscriptionMessage(subscriber.first, subscriber.second, true, std::string{}, requestId);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::IsResourceSubscribable(
        winrt::hstring const& resource) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            return m_subscribableResources.count(std::wstring{ resource }) > 0;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleSubscription(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group) noexcept
    {
        try
        {
            auto const header = message.Header();

            auto const command = SafeGetNamedString(header, CommandKey);
            auto const resource = SafeGetNamedString(header, ResourceNameKey);
            auto const resourceId = SafeGetNamedString(header, ResourceIdKey);
            auto const subscribeId = SafeGetNamedString(header, SubscribeIdKey);

            int32_t status{ 400 };
            winrt::hstring assigned{};

            if (command == winrt::hstring{ CommandStart })
            {
                int32_t totalCount{ -1 };

                const bool haveData = !resource.empty() &&
                    !ResourceDataFor(resource, resourceId, -1, -1, totalCount).empty();

                std::lock_guard<std::mutex> guard(m_lock);

                if (!haveData || m_subscribableResources.count(std::wstring{ resource }) == 0)
                {
                    // 405 is the specification's "this device does not do that with this
                    // resource", which is what an initiator needs to know to fall back to polling.
                    status = 405;
                }
                else
                {
                    if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                    {
                        // M2-103-UM Table 39: at most eight characters. One still in use is skipped,
                        // so a counter that wraps can't hand out an ID someone already holds.
                        for (uint32_t attempt = 0; attempt < 1024 && assigned.empty(); attempt++)
                        {
                            wchar_t buffer[::WindowsMidiServicesCapabilityInquiry::GeneratedSubscribeIdMaximumLength + 1]{};

                            auto const length = ::WindowsMidiServicesCapabilityInquiry::FormatSubscribeId(
                                m_nextSubscribeId++, buffer, ARRAYSIZE(buffer));

                            if (length > 0 && m_subscribers.count(std::wstring{ buffer, length }) == 0)
                            {
                                assigned = winrt::hstring{ buffer, static_cast<uint32_t>(length) };
                            }
                        }
                    }
                    else
                    {
                        assigned = winrt::hstring{ L"s" + std::to_wstring(m_nextSubscribeId++) };
                    }

                    if (assigned.empty())
                    {
                        status = 503;
                    }
                    else
                    {
                        DeviceSubscription added{};

                        added.InitiatorMuid = message.SourceMuid() == nullptr
                            ? 0 : message.SourceMuid().AsCombined28BitValue();
                        added.InitiatorId = message.SourceMuid();
                        added.Resource = resource;
                        added.ResourceId = resourceId;

                        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                        {
                            // Updates and the end of this subscription go out on the group it
                            // arrived on, under the MUID it was addressed to.
                            added.Group = group.Index();

                            if (t_replyScope.Owner == this)
                            {
                                auto const local = m_muids.find(t_replyScope.Key);

                                if (local != m_muids.end())
                                {
                                    added.LocalId = local->second;
                                }
                            }
                        }
                        else
                        {
                            // Updates go out on group zero.
                        }

                        m_subscribers.insert_or_assign(std::wstring{ assigned }, added);

                        status = 200;
                    }
                }
            }
            else if (command == winrt::hstring{ CommandEnd })
            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    // Only the initiator that holds a subscription can end it.
                    auto const existing = m_subscribers.find(std::wstring{ subscribeId });

                    if (existing != m_subscribers.end() &&
                        message.SourceMuid() != nullptr &&
                        existing->second.InitiatorMuid == message.SourceMuid().AsCombined28BitValue())
                    {
                        m_subscribers.erase(existing);
                        status = 200;
                    }
                    else
                    {
                        status = 404;
                    }
                }
                else
                {
                    m_subscribers.erase(std::wstring{ subscribeId });

                    status = 200;
                }
            }

            json::JsonObject replyHeader{};

            replyHeader.SetNamedValue(
                winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(status));

            if (!assigned.empty())
            {
                replyHeader.SetNamedValue(
                    winrt::hstring{ SubscribeIdKey }, json::JsonValue::CreateStringValue(assigned));
            }

            Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                group,
                ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiryReply,
                MuidForReply(),
                message.SourceMuid(),
                message.RequestId(),
                replyHeader,
                nullptr,
                message.SourceMuid() == nullptr
                    ? MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize()
                    : MaximumSystemExclusiveSizeFor(message.SourceMuid().AsCombined28BitValue())));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    uint32_t MidiCapabilityInquiryDeviceResponder::NotifyResourceChanged(
        winrt::hstring const& resource,
        winrt::hstring const& resourceId) noexcept
    {
        uint32_t told{ 0 };

        try
        {
            if (!m_isEnabled || resource.empty())
            {
                return 0;
            }

            std::vector<std::pair<std::wstring, DeviceSubscription>> targets{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                for (auto const& entry : m_subscribers)
                {
                    if (entry.second.Resource != std::wstring{ resource })
                    {
                        continue;
                    }

                    // A subscriber that named no resource id wants whichever one it subscribed
                    // to, so an update for a different one is not theirs.
                    if (entry.second.ResourceId != std::wstring{ resourceId })
                    {
                        continue;
                    }

                    targets.emplace_back(entry.first, entry.second);
                }
            }

            if (targets.empty())
            {
                return 0;
            }

            int32_t totalCount{ -1 };

            auto const data = ResourceDataFor(resource, resourceId, -1, -1, totalCount);

            if (data.empty())
            {
                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    // The resource is gone, so its subscriptions are over.
                    SubscriberList ended{};

                    {
                        std::lock_guard<std::mutex> guard(m_lock);
                        ended = TakeSubscribersLocked(std::wstring{ resource }, std::wstring{ resourceId }, true);
                    }

                    SendSubscriptionEnd(ended);
                }
                else
                {
                    // The subscriptions stay as they are.
                }

                return 0;
            }

            for (auto const& target : targets)
            {
                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    uint8_t requestId{ 0 };
                    bool held{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        if (!TryAllocateUpdateRequestIdLocked(target.second.InitiatorMuid, target.first, requestId))
                        {
                            if (m_connection == nullptr)
                            {
                                continue;
                            }

                            // M2-103-UM section 5.3: the initiator already has as many
                            // unanswered as it takes. The update goes out after an answer, with
                            // the data as it is then.
                            HoldSubscriptionMessageLocked(target.first, target.second, false);
                            held = true;
                        }
                    }

                    if (held)
                    {
                        WakeHeldSubscriptionMessageSender();
                        told++;
                    }
                    else if (SendSubscriptionMessage(target.first, target.second, false, data, requestId))
                    {
                        told++;
                    }
                }
                else
                {
                    json::JsonObject header{};

                    header.SetNamedValue(
                        winrt::hstring{ SubscribeIdKey },
                        json::JsonValue::CreateStringValue(winrt::hstring{ target.first }));

                    header.SetNamedValue(
                        winrt::hstring{ CommandKey },
                        json::JsonValue::CreateStringValue(winrt::hstring{ CommandFull }));

                    if (Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                        0,
                        midi2::MidiGroup((uint8_t)0),
                        ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
                        MuidForReply(),
                        target.second.InitiatorId,
                        NextRequestId(),
                        header,
                        ToByteVector(data),
                        MaximumSystemExclusiveSizeFor(target.second.InitiatorMuid))))
                    {
                        told++;
                    }
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return told;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SendSubscriptionMessage(
        std::wstring const& subscribeId,
        DeviceSubscription const& subscription,
        bool const isEnd,
        std::string const& data,
        uint8_t const requestId) noexcept
    {
        bool sent{ false };

        try
        {
            // M2-103-UM puts command first in a subscription header.
            json::JsonObject header{};

            header.SetNamedValue(
                winrt::hstring{ CommandKey },
                json::JsonValue::CreateStringValue(winrt::hstring{ isEnd ? CommandEnd : CommandFull }));

            header.SetNamedValue(
                winrt::hstring{ SubscribeIdKey },
                json::JsonValue::CreateStringValue(winrt::hstring{ subscribeId }));

            if (isEnd)
            {
                // M2-103-UM Table 39: says the responder ended it, not the initiator.
                header.SetNamedValue(
                    winrt::hstring{ EndedByKey },
                    json::JsonValue::CreateStringValue(winrt::hstring{ EndedByResponder }));
            }

            auto messages = MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                midi2::MidiGroup(subscription.Group),
                ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry,
                subscription.LocalId != nullptr ? subscription.LocalId : MuidForReply(),
                subscription.InitiatorId,
                requestId,
                header,
                isEnd ? foundation::Collections::IVector<uint8_t>{ nullptr } : ToByteVector(data),
                MaximumSystemExclusiveSizeFor(subscription.InitiatorMuid));

            if (messages != nullptr && CountSystemExclusiveMessages(messages) > 1)
            {
                // Sent a chunk at a time, so a NAK or Notify from the initiator stops it.
                uint64_t generation{ 0 };
                auto const updateType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::PropertySubscriptionInquiry);

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    generation = m_outgoingStops.Register(subscription.InitiatorMuid, updateType, requestId);
                }

                sent = SendChunksUntilStopped(messages, subscription.InitiatorMuid, updateType, requestId, generation);
            }
            else
            {
                sent = Send(messages);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        if (!sent)
        {
            try
            {
                std::lock_guard<std::mutex> guard(m_lock);
                ReleaseUpdateRequestIdLocked(subscription.InitiatorMuid, requestId);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }

        return sent;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HoldSubscriptionMessageLocked(
        std::wstring const& subscribeId,
        DeviceSubscription const& subscription,
        bool const isEnd)
    {
        auto& held = m_outstandingUpdates[subscription.InitiatorMuid].Held;

        auto const existing = std::find_if(held.begin(), held.end(),
            [&](HeldSubscriptionMessage const& message) { return message.SubscribeId == subscribeId; });

        if (existing != held.end())
        {
            // A held update reads the data when it goes out, so it already has this change. An
            // end takes its place, and nothing follows an end.
            if (isEnd)
            {
                existing->Subscription = subscription;
                existing->IsEnd = true;
            }

            return;
        }

        HeldSubscriptionMessage message{};
        message.SubscribeId = subscribeId;
        message.Subscription = subscription;
        message.IsEnd = isEnd;

        held.push_back(std::move(message));
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TakeNextHeldMessageLocked(
        uint32_t& initiatorMuid,
        HeldSubscriptionMessage& message,
        uint8_t& requestId,
        uint64_t& waitMilliseconds)
    {
        initiatorMuid = 0;
        message = HeldSubscriptionMessage{};
        requestId = 0;
        waitMilliseconds = 0;

        auto const now = GetTickCount64();

        for (auto& [initiator, updates] : m_outstandingUpdates)
        {
            // An update for a subscription that ended after it was held has no one to go to.
            while (!updates.Held.empty() && !updates.Held.front().IsEnd)
            {
                auto const& front = updates.Held.front();
                auto const subscriber = m_subscribers.find(front.SubscribeId);

                if (subscriber != m_subscribers.end() &&
                    subscriber->second.InitiatorMuid == initiator &&
                    subscriber->second.Resource == front.Subscription.Resource &&
                    subscriber->second.ResourceId == front.Subscription.ResourceId)
                {
                    break;
                }

                updates.Held.pop_front();
            }

            if (updates.Held.empty())
            {
                continue;
            }

            auto const nextDue = ExpireUnansweredUpdatesLocked(updates, now);
            auto const& front = updates.Held.front();

            if (TryTakeUpdateSlotLocked(updates, front.IsEnd ? std::wstring{} : front.SubscribeId, now, requestId))
            {
                initiatorMuid = initiator;
                message = std::move(updates.Held.front());
                updates.Held.pop_front();
                updates.HeldMessageGoingOut = true;

                return true;
            }

            // Every unanswered message is given up on in time, so there's always an end to the wait.
            auto const wait = nextDue > 0 ? nextDue : UnansweredSubscriptionMessageLifetimeMilliseconds;

            waitMilliseconds = (waitMilliseconds == 0 || wait < waitMilliseconds) ? wait : waitMilliseconds;
        }

        return false;
    }

    void MidiCapabilityInquiryDeviceResponder::ClearHeldSubscriptionMessagesLocked() noexcept
    {
        for (auto& entry : m_outstandingUpdates)
        {
            entry.second.Held.clear();
        }
    }

    void MidiCapabilityInquiryDeviceResponder::WakeHeldSubscriptionMessageSender() noexcept
    {
        bool start{ false };

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            if (m_heldMessageSenderRunning)
            {
                if (m_heldMessageSenderWake)
                {
                    m_heldMessageSenderWake.SetEvent();
                }

                return;
            }

            if (!m_heldMessageSenderWake)
            {
                // Without it, the sender still goes on each time an unanswered message is given up on.
                (void)m_heldMessageSenderWake.try_create(wil::EventOptions::None, nullptr);
            }

            start = std::any_of(m_outstandingUpdates.begin(), m_outstandingUpdates.end(),
                [](auto const& entry) { return !entry.second.Held.empty(); });

            m_heldMessageSenderRunning = start;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return;
        }

        if (!start)
        {
            return;
        }

        try
        {
            SendHeldSubscriptionMessages();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                std::lock_guard<std::mutex> guard(m_lock);
                m_heldMessageSenderRunning = false;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::SendHeldSubscriptionMessages()
    {
        auto strongThis{ get_strong() };

        try
        {
            co_await winrt::resume_background();

            for (;;)
            {
                uint32_t initiator{ 0 };
                HeldSubscriptionMessage message{};
                uint8_t requestId{ 0 };
                uint64_t waitMilliseconds{ 0 };
                HANDLE wake{ nullptr };
                bool found{ false };
                bool finished{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (!m_isEnabled || m_connection == nullptr)
                    {
                        // Nothing held goes out once the responder is off or detached.
                        ClearHeldSubscriptionMessagesLocked();
                    }

                    found = TakeNextHeldMessageLocked(initiator, message, requestId, waitMilliseconds);

                    if (!found && waitMilliseconds == 0)
                    {
                        m_heldMessageSenderRunning = false;
                        finished = true;
                    }

                    wake = m_heldMessageSenderWake.get();
                }

                if (finished)
                {
                    co_return;
                }

                if (found)
                {
                    // SendSubscriptionMessage frees the Request ID itself when nothing goes out.
                    bool handedOver{ false };

                    if (message.IsEnd)
                    {
                        handedOver = true;
                        (void)SendSubscriptionMessage(message.SubscribeId, message.Subscription, true, std::string{}, requestId);
                    }
                    else
                    {
                        int32_t totalCount{ -1 };

                        auto const data = ResourceDataFor(
                            winrt::hstring{ message.Subscription.Resource },
                            winrt::hstring{ message.Subscription.ResourceId },
                            -1,
                            -1,
                            totalCount);

                        // A resource with no data left has nothing to send.
                        if (!data.empty())
                        {
                            handedOver = true;
                            (void)SendSubscriptionMessage(message.SubscribeId, message.Subscription, false, data, requestId);
                        }
                    }

                    std::lock_guard<std::mutex> guard(m_lock);

                    if (!handedOver)
                    {
                        ReleaseUpdateRequestIdLocked(initiator, requestId);
                    }

                    auto const updates = m_outstandingUpdates.find(initiator);

                    if (updates != m_outstandingUpdates.end())
                    {
                        updates->second.HeldMessageGoingOut = false;
                    }

                    continue;
                }

                // Everything held waits for an answer, or for an unanswered message to be given up on.
                auto const timeout = std::chrono::milliseconds{ static_cast<int64_t>(std::max<uint64_t>(waitMilliseconds, 1)) };

                if (wake != nullptr)
                {
                    (void)co_await winrt::resume_on_signal(wake, timeout);
                }
                else
                {
                    co_await winrt::resume_after(timeout);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                std::lock_guard<std::mutex> guard(m_lock);

                // Without a sender, held messages would wait for nothing, so they're dropped.
                ClearHeldSubscriptionMessagesLocked();

                for (auto& entry : m_outstandingUpdates)
                {
                    entry.second.HeldMessageGoingOut = false;
                }

                m_heldMessageSenderRunning = false;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SendProfileEnabledReport(
        uint8_t const functionBlockNumber,
        uint8_t const deviceId,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileEnabledReport(
                0, ReportGroupFor(functionBlockNumber), deviceId, GetMuid(functionBlockNumber), profileId, channelCount));
        }
        else
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileEnabledReport(
                0, midi2::MidiGroup((uint8_t)0), deviceId, GetMuid(functionBlockNumber), profileId, channelCount));
        }
    }
    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SendProfileDisabledReport(
        uint8_t const functionBlockNumber,
        uint8_t const deviceId,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileDisabledReport(
                0, ReportGroupFor(functionBlockNumber), deviceId, GetMuid(functionBlockNumber), profileId, channelCount));
        }
        else
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileDisabledReport(
                0, midi2::MidiGroup((uint8_t)0), deviceId, GetMuid(functionBlockNumber), profileId, channelCount));
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SendProfileAddedReport(
        uint8_t const functionBlockNumber,
        uint8_t const deviceId,
        ci::MidiProfileId const& profileId) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileAddedReport(
                0, ReportGroupFor(functionBlockNumber), deviceId, GetMuid(functionBlockNumber), profileId));
        }
        else
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileAddedReport(
                0, midi2::MidiGroup((uint8_t)0), deviceId, GetMuid(functionBlockNumber), profileId));
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SendProfileRemovedReport(
        uint8_t const functionBlockNumber,
        uint8_t const deviceId,
        ci::MidiProfileId const& profileId) noexcept
    {
        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileRemovedReport(
                0, ReportGroupFor(functionBlockNumber), deviceId, GetMuid(functionBlockNumber), profileId));
        }
        else
        {
            return Send(MidiCapabilityInquiryMessageBuilder::BuildProfileRemovedReport(
                0, midi2::MidiGroup((uint8_t)0), deviceId, GetMuid(functionBlockNumber), profileId));
        }
    }


    // ------------------------------------------------------------------ request handling

    namespace
    {
        template<typename TEvent, typename THandler>
        winrt::event_token AddHandler(_Inout_ TEvent& source, _In_ THandler const& handler) noexcept
        {
            if (handler == nullptr)
            {
                return {};
            }

            try
            {
                return source.add(handler);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return {};
            }
        }

        template<typename TEvent>
        void RemoveHandler(_Inout_ TEvent& source, _In_ winrt::event_token const& token) noexcept
        {
            try
            {
                source.remove(token);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    bool MidiCapabilityInquiryDeviceResponder::SupportsRequestHandling() const noexcept
    {
        return Feature_Servicing_MIDICIApiGapClosure::IsEnabled();
    }

    bool MidiCapabilityInquiryDeviceResponder::NakUnansweredInquiries() const noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        return m_nakUnansweredInquiries;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::NakUnansweredInquiries(bool const value) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return;
        }

        m_nakUnansweredInquiries = value;
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquiryDeviceResponder::UnansweredInquiryReceived(
        foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiUnansweredInquiryReceivedEventArgs> const& handler) noexcept
    {
        return AddHandler(m_unansweredInquiryReceivedEvent, handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::UnansweredInquiryReceived(winrt::event_token const& token) noexcept
    {
        RemoveHandler(m_unansweredInquiryReceivedEvent, token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquiryDeviceResponder::MuidInvalidated(
        foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiMuidInvalidatedEventArgs> const& handler) noexcept
    {
        return AddHandler(m_muidInvalidatedEvent, handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::MuidInvalidated(winrt::event_token const& token) noexcept
    {
        RemoveHandler(m_muidInvalidatedEvent, token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquiryDeviceResponder::ProfileChangeRequested(
        foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiProfileChangeRequestedEventArgs> const& handler) noexcept
    {
        return m_profileChangeRequestedHandlers.Add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ProfileChangeRequested(winrt::event_token const& token) noexcept
    {
        m_profileChangeRequestedHandlers.Remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquiryDeviceResponder::PropertySetRequested(
        foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiPropertySetRequestedEventArgs> const& handler) noexcept
    {
        return m_propertySetHandlers.Add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::PropertySetRequested(winrt::event_token const& token) noexcept
    {
        m_propertySetHandlers.Remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiCapabilityInquiryDeviceResponder::MidiMessageReportRequested(
        foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiMessageReportRequestedEventArgs> const& handler) noexcept
    {
        return m_midiMessageReportRequestedHandlers.Add(handler);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::MidiMessageReportRequested(winrt::event_token const& token) noexcept
    {
        m_midiMessageReportRequestedHandlers.Remove(token);
    }

    // ------------------------------------------------------------------ managed profiles

    namespace
    {
        constexpr uint8_t ProfileDeviceIdLastChannel{ 0x0F };
        constexpr uint8_t ProfileDeviceIdGroup{ 0x7E };
        constexpr uint8_t ProfileNoIndex{ 0xFF };
        constexpr uint16_t ProfileMaximumChannelCount{ 0x3FFF };

        constexpr uint8_t ProfileKindChannel{ static_cast<uint8_t>(ci::MidiProfileAddressKind::Channel) };
        constexpr uint8_t ProfileKindGroup{ static_cast<uint8_t>(ci::MidiProfileAddressKind::Group) };
        constexpr uint8_t ProfileKindFunctionBlock{ static_cast<uint8_t>(ci::MidiProfileAddressKind::FunctionBlock) };

        constexpr uint8_t ProfileEnabledReportType{ static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileEnabledReport) };
        constexpr uint8_t ProfileDisabledReportType{ static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileDisabledReport) };
        constexpr uint8_t ProfileAddedReportType{ static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileAddedReport) };
        constexpr uint8_t ProfileRemovedReportType{ static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProfileRemovedReport) };

        ci::MidiProfileId ProfileIdFromBytes(_In_ std::array<uint8_t, 5> const& id)
        {
            return ci::MidiProfileId(id[0], id[1], id[2], id[3], id[4]);
        }

        bool TryProfileIdBytes(_In_ ci::MidiProfileId const& profileId, _Out_ std::array<uint8_t, 5>& id) noexcept
        {
            id = {};

            auto const bytes = ProfileIdBytesOf(profileId);

            if (!bytes.has_value())
            {
                return false;
            }

            for (size_t i = 0; i < id.size(); i++)
            {
                id[i] = bytes.value()[i];
            }

            return true;
        }

        uint8_t ProfileDeviceIdFor(_In_ uint8_t const kind, _In_ uint8_t const channel) noexcept
        {
            if (kind == ProfileKindChannel)
            {
                return channel;
            }

            return kind == ProfileKindGroup ? ProfileDeviceIdGroup : native::DeviceIdFunctionBlock;
        }

        // One Profile Inquiry Reply waiting to be sent.
        struct ProfileInquiryReplyPlan
        {
            uint8_t Group{ 0 };
            uint8_t DeviceId{ 0 };
            std::vector<std::array<uint8_t, 5>> Enabled{};
            std::vector<std::array<uint8_t, 5>> Disabled{};
        };
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TryLocationForMessage(
        LocalBlock const& block,
        uint8_t const group,
        uint8_t const deviceId,
        ProfileLocation& location) noexcept
    {
        location = ProfileLocation{};
        location.Block = block.IsImplicit ? native::DeviceIdFunctionBlock : block.Key;

        if (deviceId <= ProfileDeviceIdLastChannel)
        {
            location.Kind = ProfileKindChannel;
            location.Group = static_cast<uint8_t>(group & 0x0F);
            location.Channel = deviceId;
            return true;
        }

        if (deviceId == ProfileDeviceIdGroup)
        {
            location.Kind = ProfileKindGroup;
            location.Group = static_cast<uint8_t>(group & 0x0F);
            return true;
        }

        if (deviceId == native::DeviceIdFunctionBlock)
        {
            location.Kind = ProfileKindFunctionBlock;

            // The implicit block of a group is known only by its group.
            if (block.IsImplicit)
            {
                location.Group = static_cast<uint8_t>(group & 0x0F);
            }

            return true;
        }

        return false;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TryLocationForAddress(
        ci::MidiProfileAddress const& address,
        ProfileLocation& location) noexcept
    {
        location = ProfileLocation{};

        if (address == nullptr)
        {
            return false;
        }

        try
        {
            auto const self = winrt::get_self<MidiProfileAddress>(address);

            location.Kind = static_cast<uint8_t>(self->Kind());
            location.Block = self->FunctionBlockNumber();
            location.Group = self->InternalGroupIndex().value_or(ProfileNoIndex);
            location.Channel = self->InternalChannelIndex().value_or(ProfileNoIndex);

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::IsValidLocationLocked(
        ProfileLocation const& location) const noexcept
    {
        // Before the blocks are known, any address the factories accept is taken as given.
        if (m_functionBlocks.empty())
        {
            return true;
        }

        // Declared blocks replace the implicit ones.
        if (location.Block == native::DeviceIdFunctionBlock)
        {
            return false;
        }

        for (auto const& declared : m_functionBlocks)
        {
            if (declared.Number != location.Block)
            {
                continue;
            }

            if (location.Kind == ProfileKindFunctionBlock)
            {
                return true;
            }

            return BlockIncludesGroup(declared.FirstGroup, declared.GroupCount, location.Group);
        }

        return false;
    }

    _Use_decl_annotations_
    std::vector<MidiCapabilityInquiryDeviceResponder::ManagedProfile>::iterator MidiCapabilityInquiryDeviceResponder::FindManagedProfileLocked(
        ProfileLocation const& location,
        std::array<uint8_t, 5> const& id)
    {
        auto const key = location.Key();

        return std::find_if(m_managedProfiles.begin(), m_managedProfiles.end(),
            [&](ManagedProfile const& profile)
            {
                return profile.Location.Key() == key && profile.Id == id;
            });
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::IsLocationInUseLocked(
        ProfileLocation const& location) const noexcept
    {
        auto const key = location.Key();

        for (auto const& profile : m_managedProfiles)
        {
            if (profile.Location.Key() == key)
            {
                return true;
            }
        }

        return false;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::QueueProfileReportLocked(
        ManagedProfile const& profile,
        uint8_t const messageType)
    {
        // Nothing is said while the device isn't listening. An inquiry shows the state later.
        if (!m_isEnabled)
        {
            return;
        }

        auto const& location = profile.Location;

        // MUIDs are kept by block number, or by group for an implicit block.
        auto const key = location.Block == native::DeviceIdFunctionBlock ? location.Group : location.Block;

        ProfileReport report{};
        report.MessageType = messageType;
        report.Group = location.Group <= 0x0F ? location.Group : FirstGroupForKeyLocked(key);
        report.DeviceId = ProfileDeviceIdFor(location.Kind, location.Channel);
        report.Id = profile.Id;
        report.ChannelCount = location.Kind == ProfileKindChannel ? profile.ChannelCount : 0;

        auto const entry = m_muids.find(key);

        if (entry != m_muids.end() && entry->second != nullptr)
        {
            report.SourceMuid = entry->second;
        }
        else
        {
            // Drawn on first use, like GetMuid.
            report.SourceMuid = ci::MidiUniqueId::CreateRandom();
            m_muids.insert_or_assign(key, report.SourceMuid);
        }

        m_profileReports.push_back(report);
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::DisableOtherLevelsLocked(
        ManagedProfile const& profile)
    {
        auto const key = profile.Location.Key();

        for (auto& other : m_managedProfiles)
        {
            if (other.Enabled &&
                other.Location.Key() == key &&
                other.Id != profile.Id &&
                native::IsSameProfileIgnoringLevel(other.Id.data(), profile.Id.data()))
            {
                other.Enabled = false;
                QueueProfileReportLocked(other, ProfileDisabledReportType);
            }
        }
    }

    void MidiCapabilityInquiryDeviceResponder::SendQueuedProfileReports() noexcept
    {
        try
        {
            {
                std::lock_guard<std::mutex> guard(m_lock);

                // Whoever is already sending takes the new reports too, so they stay in order.
                if (m_profileReportsSending)
                {
                    return;
                }

                m_profileReportsSending = true;
            }

            for (;;)
            {
                ProfileReport report{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    if (m_profileReports.empty())
                    {
                        m_profileReportsSending = false;
                        return;
                    }

                    report = m_profileReports.front();
                    m_profileReports.pop_front();
                }

                bool sent{ false };

                try
                {
                    auto const group = midi2::MidiGroup(report.Group);
                    auto const profileId = ProfileIdFromBytes(report.Id);

                    switch (report.MessageType)
                    {
                    case ProfileEnabledReportType:
                        sent = Send(MidiCapabilityInquiryMessageBuilder::BuildProfileEnabledReport(
                            0, group, report.DeviceId, report.SourceMuid, profileId, report.ChannelCount));
                        break;

                    case ProfileDisabledReportType:
                        sent = Send(MidiCapabilityInquiryMessageBuilder::BuildProfileDisabledReport(
                            0, group, report.DeviceId, report.SourceMuid, profileId, report.ChannelCount));
                        break;

                    case ProfileAddedReportType:
                        sent = Send(MidiCapabilityInquiryMessageBuilder::BuildProfileAddedReport(
                            0, group, report.DeviceId, report.SourceMuid, profileId));
                        break;

                    case ProfileRemovedReportType:
                        sent = Send(MidiCapabilityInquiryMessageBuilder::BuildProfileRemovedReport(
                            0, group, report.DeviceId, report.SourceMuid, profileId));
                        break;

                    default:
                        break;
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                // The state stays as committed. The next inquiry shows the truth.
                if (!sent)
                {
                    LOG_HR_MSG(E_FAIL, "A profile report could not be sent");
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                std::lock_guard<std::mutex> guard(m_lock);
                m_profileReportsSending = false;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleLegacyProfileInquiry(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            auto const deviceId = message.DeviceId();

            std::vector<std::pair<uint8_t, ProfileSet>> replies{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (deviceId == native::DeviceIdFunctionBlock)
                {
                    // M2-101-UM section 7.6: a whole-block inquiry is answered by every channel and
                    // the group that have profiles, then always by the block. A legacy list has no
                    // group of its own, so it answers on the inquiry group.
                    for (auto const& entry : m_profiles)
                    {
                        if ((entry.first <= ProfileDeviceIdLastChannel || entry.first == ProfileDeviceIdGroup) &&
                            (!entry.second.Enabled.empty() || !entry.second.Disabled.empty()))
                        {
                            replies.emplace_back(entry.first, entry.second);
                        }
                    }
                }

                auto const entry = m_profiles.find(deviceId);

                replies.emplace_back(deviceId, entry != m_profiles.end() ? entry->second : ProfileSet{});
            }

            for (auto const& reply : replies)
            {
                auto enabled = winrt::single_threaded_vector<ci::MidiProfileId>();
                auto disabled = winrt::single_threaded_vector<ci::MidiProfileId>();

                for (auto const& profileId : reply.second.Enabled) { enabled.Append(profileId); }
                for (auto const& profileId : reply.second.Disabled) { disabled.Append(profileId); }

                Send(MidiCapabilityInquiryMessageBuilder::BuildProfileInquiryReply(
                    0, group, reply.first, block.Muid, message.SourceMuid(), enabled, disabled));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleManagedProfileInquiry(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            auto const groupIndex = static_cast<uint8_t>(group.Index() & 0x0F);

            ProfileLocation location{};

            if (!TryLocationForMessage(block, groupIndex, message.DeviceId(), location))
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageMalformed);
                return;
            }

            auto const add = [](ProfileInquiryReplyPlan& reply, ManagedProfile const& profile)
            {
                (profile.Enabled ? reply.Enabled : reply.Disabled).push_back(profile.Id);
            };

            std::vector<ProfileInquiryReplyPlan> replies{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (location.Kind != ProfileKindFunctionBlock)
                {
                    ProfileInquiryReplyPlan reply{};
                    reply.Group = groupIndex;
                    reply.DeviceId = message.DeviceId();

                    for (auto const& profile : m_managedProfiles)
                    {
                        if (profile.Location.Key() == location.Key())
                        {
                            add(reply, profile);
                        }
                    }

                    replies.push_back(std::move(reply));
                }
                else
                {
                    // Ordered by group, then channel.
                    std::map<std::pair<uint8_t, uint8_t>, ProfileInquiryReplyPlan> channels{};
                    std::map<uint8_t, ProfileInquiryReplyPlan> groups{};
                    bool hasGroupProfiles{ false };

                    ProfileInquiryReplyPlan whole{};
                    whole.Group = groupIndex;
                    whole.DeviceId = native::DeviceIdFunctionBlock;

                    for (uint32_t member = block.FirstGroup; member < static_cast<uint32_t>(block.FirstGroup) + block.GroupCount && member < 16; member++)
                    {
                        auto& reply = groups[static_cast<uint8_t>(member)];
                        reply.Group = static_cast<uint8_t>(member);
                        reply.DeviceId = ProfileDeviceIdGroup;
                    }

                    for (auto const& profile : m_managedProfiles)
                    {
                        auto const& at = profile.Location;

                        if (at.Block != location.Block)
                        {
                            continue;
                        }

                        if (at.Kind == ProfileKindFunctionBlock)
                        {
                            if (at.Key() == location.Key())
                            {
                                add(whole, profile);
                            }

                            continue;
                        }

                        if (!BlockIncludesGroup(block.FirstGroup, block.GroupCount, at.Group))
                        {
                            continue;
                        }

                        if (at.Kind == ProfileKindChannel)
                        {
                            auto& reply = channels[{ at.Group, at.Channel }];
                            reply.Group = at.Group;
                            reply.DeviceId = at.Channel;
                            add(reply, profile);
                        }
                        else
                        {
                            add(groups[at.Group], profile);
                            hasGroupProfiles = true;
                        }
                    }

                    for (auto& entry : channels)
                    {
                        replies.push_back(std::move(entry.second));
                    }

                    // When the block has group profiles, every member group answers for itself.
                    if (hasGroupProfiles)
                    {
                        for (auto& entry : groups)
                        {
                            replies.push_back(std::move(entry.second));
                        }
                    }

                    replies.push_back(std::move(whole));
                }
            }

            for (auto const& reply : replies)
            {
                auto enabled = winrt::single_threaded_vector<ci::MidiProfileId>();
                auto disabled = winrt::single_threaded_vector<ci::MidiProfileId>();

                for (auto const& id : reply.Enabled) { enabled.Append(ProfileIdFromBytes(id)); }
                for (auto const& id : reply.Disabled) { disabled.Append(ProfileIdFromBytes(id)); }

                Send(MidiCapabilityInquiryMessageBuilder::BuildProfileInquiryReply(
                    0, midi2::MidiGroup(reply.Group), reply.DeviceId, block.Muid, message.SourceMuid(), enabled, disabled));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleManagedProfileChange(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            auto const arrived = MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds();
            auto const groupIndex = static_cast<uint8_t>(group.Index() & 0x0F);

            ProfileLocation location{};
            std::array<uint8_t, 5> requested{};

            if (!message.HasProfileFields() ||
                !TryProfileIdBytes(message.ProfileId(), requested) ||
                !TryLocationForMessage(block, groupIndex, message.DeviceId(), location))
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageMalformed);
                return;
            }

            bool const turnOn = message.MessageType() == ci::MidiCapabilityInquiryMessageType::SetProfileOn;

            bool inUse{ false };
            int selected{ -1 };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                std::vector<native::ProfileCandidate> candidates{};

                for (auto const& profile : m_managedProfiles)
                {
                    if (profile.Location.Key() == location.Key())
                    {
                        native::ProfileCandidate candidate{};
                        std::copy(profile.Id.begin(), profile.Id.end(), candidate.Id);
                        candidate.Enabled = profile.Enabled;
                        candidates.push_back(candidate);
                    }
                }

                inUse = !candidates.empty();
                selected = native::SelectProfileForChange(requested.data(), turnOn, candidates.data(), candidates.size());
            }

            if (!inUse)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusNotInUse);
                return;
            }

            if (selected < 0)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusProfileNotSupported);
                return;
            }

            // The application decides off the receive thread.
            DecideProfileChange(message, group, block, location, arrived);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::DecideProfileChange(
        ci::MidiCapabilityInquiryMessage message,
        midi2::MidiGroup group,
        LocalBlock block,
        ProfileLocation location,
        uint64_t arrived)
    {
        auto strongThis{ get_strong() };

        bool ownsLocation{ false };
        auto const key = location.Key();

        try
        {
            co_await winrt::resume_background();

            bool const turnOn = message.MessageType() == ci::MidiCapabilityInquiryMessageType::SetProfileOn;

            // Set Profile Off carries reserved bytes, not a count.
            uint16_t const requestedCount = turnOn ? message.ProfileChannelCount() : static_cast<uint16_t>(0);

            std::array<uint8_t, 5> requested{};
            TryProfileIdBytes(message.ProfileId(), requested);

            auto const deadline = native::ProfileDecisionDeadline(arrived);

            // Picks the registration the request means, among those at the location now.
            auto const selectLocked = [&]() -> std::vector<ManagedProfile>::iterator
            {
                std::vector<native::ProfileCandidate> candidates{};
                std::vector<size_t> positions{};

                for (size_t position = 0; position < m_managedProfiles.size(); position++)
                {
                    auto const& entry = m_managedProfiles[position];

                    if (entry.Location.Key() == key)
                    {
                        native::ProfileCandidate candidate{};
                        std::copy(entry.Id.begin(), entry.Id.end(), candidate.Id);
                        candidate.Enabled = entry.Enabled;
                        candidates.push_back(candidate);
                        positions.push_back(position);
                    }
                }

                auto const index = native::SelectProfileForChange(requested.data(), turnOn, candidates.data(), candidates.size());

                return index < 0
                    ? m_managedProfiles.end()
                    : m_managedProfiles.begin() + static_cast<std::ptrdiff_t>(positions[static_cast<size_t>(index)]);
            };

            ManagedProfile snapshot{};
            bool found{ false };
            uint64_t revision{ 0 };

            {
                std::unique_lock<std::mutex> guard(m_lock);

                // One decision at a time for each address.
                while (m_busyProfileLocations.count(key) > 0)
                {
                    auto const now = MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds();

                    if (native::ProfileDecisionExpired(now, deadline))
                    {
                        break;
                    }

                    m_profileLocationFreed.wait_for(guard, std::chrono::milliseconds(deadline - now));
                }

                auto const entry = selectLocked();

                if (entry != m_managedProfiles.end())
                {
                    found = true;
                    snapshot = *entry;
                    revision = m_profileRevision;
                }

                if (m_busyProfileLocations.count(key) == 0)
                {
                    m_busyProfileLocations.insert(key);
                    ownsLocation = true;
                }
                else if (found)
                {
                    // Out of time waiting for the decision before this one. Say how things are.
                    QueueProfileReportLocked(*entry, entry->Enabled ? ProfileEnabledReportType : ProfileDisabledReportType);
                }
            }

            if (!ownsLocation)
            {
                SendQueuedProfileReports();
                co_return;
            }

            bool commit{ false };

            if (!found)
            {
                // Removed while this request waited.
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusProfileNotSupported);
            }
            else
            {
                bool const isChannel = snapshot.Location.Kind == ProfileKindChannel;

                bool const satisfied = turnOn
                    ? (snapshot.Enabled && (!isChannel || requestedCount == 0 || requestedCount == snapshot.ChannelCount))
                    : !snapshot.Enabled;

                bool supported{ true };

                if (turnOn && isChannel)
                {
                    uint16_t current{ 0 };
                    uint16_t maximum{ 0 };

                    auto const details = snapshot.Details.find(native::ProfileDetailsTargetChannelCount);

                    if (details != snapshot.Details.end())
                    {
                        native::TryReadChannelCountDetails(details->second.data(), details->second.size(), &current, &maximum);
                    }

                    supported = native::ProfileWidthIsSupported(requestedCount, snapshot.ChannelCount, maximum);
                }

                if (!satisfied && supported)
                {
                    bool accepted{ false };
                    bool allCompleted{ false };

                    try
                    {
                        auto state = winrt::make_self<MidiDeviceProfileState>();
                        state->InternalInitialize(snapshot.Address, ProfileIdFromBytes(snapshot.Id), snapshot.Enabled, snapshot.ChannelCount);

                        auto request = winrt::make_self<MidiProfileChangeRequest>();
                        request->InternalInitialize(*state, ProfileIdFromBytes(requested), turnOn, requestedCount, message.SourceMuid());

                        auto args = winrt::make_self<MidiProfileChangeRequestedEventArgs>();
                        args->InternalInitialize(*request);

                        // A handler that fails has refused.
                        if (m_profileChangeRequestedHandlers.Invoke(*this, *args))
                        {
                            args->Accept(false);
                        }

                        allCompleted = args->InternalWaitForDeferrals(deadline);
                        accepted = args->InternalFinish();
                    }
                    catch (...)
                    {
                        // Couldn't ask, so nothing changes.
                        LOG_CAUGHT_EXCEPTION();
                        accepted = false;
                    }

                    commit = accepted && allCompleted;
                }
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (found)
                {
                    auto const entry = FindManagedProfileLocked(location, snapshot.Id);

                    if (entry != m_managedProfiles.end())
                    {
                        // A local change made while the application decided wins.
                        if (commit && m_profileRevision == revision)
                        {
                            if (turnOn)
                            {
                                DisableOtherLevelsLocked(*entry);

                                entry->Enabled = true;

                                if (entry->Location.Kind == ProfileKindChannel && requestedCount != 0)
                                {
                                    entry->ChannelCount = requestedCount;
                                }
                            }
                            else
                            {
                                entry->Enabled = false;
                            }

                            m_profileRevision++;
                        }

                        QueueProfileReportLocked(*entry, entry->Enabled ? ProfileEnabledReportType : ProfileDisabledReportType);
                    }
                }

                m_busyProfileLocations.erase(key);
                ownsLocation = false;
            }

            m_profileLocationFreed.notify_all();

            SendQueuedProfileReports();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        if (ownsLocation)
        {
            try
            {
                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    m_busyProfileLocations.erase(key);
                }

                m_profileLocationFreed.notify_all();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleManagedProfileDetails(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            auto const groupIndex = static_cast<uint8_t>(group.Index() & 0x0F);

            ProfileLocation location{};
            std::array<uint8_t, 5> id{};

            if (!message.HasProfileFields() ||
                !message.HasProfileInquiryTarget() ||
                !TryProfileIdBytes(message.ProfileId(), id) ||
                !TryLocationForMessage(block, groupIndex, message.DeviceId(), location))
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageMalformed);
                return;
            }

            auto const target = message.ProfileInquiryTarget();

            bool inUse{ false };
            bool found{ false };
            bool hasData{ false };
            std::vector<uint8_t> data{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                for (auto const& profile : m_managedProfiles)
                {
                    if (profile.Location.Key() == location.Key())
                    {
                        inUse = true;
                        break;
                    }
                }

                auto const entry = FindManagedProfileLocked(location, id);

                if (entry != m_managedProfiles.end())
                {
                    found = true;

                    auto const details = entry->Details.find(target);

                    if (details != entry->Details.end())
                    {
                        hasData = true;
                        data = details->second;

                        // The current count is the real allocation, and zero while disabled.
                        if (target == native::ProfileDetailsTargetChannelCount &&
                            data.size() == native::ProfileDetailsChannelCountByteCount)
                        {
                            uint16_t current{ 0 };
                            uint16_t maximum{ 0 };

                            if (native::TryReadChannelCountDetails(data.data(), data.size(), &current, &maximum))
                            {
                                native::WriteChannelCountDetails(entry->Enabled ? entry->ChannelCount : static_cast<uint16_t>(0), maximum, data.data());
                            }
                        }
                    }
                }
            }

            // The address is checked before the profile, as for Set Profile On and Off.
            if (!inUse)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusNotInUse);
                return;
            }

            if (!found)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusProfileNotSupported);
                return;
            }

            if (!hasData)
            {
                // Target data is never invented.
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusOther);
                return;
            }

            Send(MidiCapabilityInquiryMessageBuilder::BuildProfileDetailsReply(
                0, group, message.DeviceId(), block.Muid, message.SourceMuid(), ProfileIdFromBytes(id), target,
                winrt::single_threaded_vector<uint8_t>(std::move(data))));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::AddProfile(
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId,
        bool const enabled,
        uint16_t const channelCount) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            ProfileLocation location{};
            std::array<uint8_t, 5> id{};

            if (!TryLocationForAddress(address, location) || !TryProfileIdBytes(profileId, id))
            {
                return false;
            }

            // 0x7F asks for the highest level. A device can't have it.
            if (id[0] == native::ProfileIdStandard && id[4] == native::ProfileLevelHighest)
            {
                return false;
            }

            bool const isChannel = location.Kind == ProfileKindChannel;

            if (isChannel && (channelCount == 0 || channelCount > ProfileMaximumChannelCount))
            {
                return false;
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                for (auto const& entry : m_profiles)
                {
                    if (!entry.second.Enabled.empty() || !entry.second.Disabled.empty())
                    {
                        LOG_HR_MSG(E_ILLEGAL_METHOD_CALL, "AddProfile refused: clear the SetProfiles lists first");
                        return false;
                    }
                }

                if (!IsValidLocationLocked(location) ||
                    FindManagedProfileLocked(location, id) != m_managedProfiles.end())
                {
                    return false;
                }

                ManagedProfile profile{};
                profile.Location = location;
                profile.Address = address;
                profile.Id = id;
                profile.Enabled = false;
                profile.ChannelCount = isChannel ? channelCount : static_cast<uint16_t>(0);

                m_profilesAreManaged = true;
                m_profileRevision++;

                QueueProfileReportLocked(profile, ProfileAddedReportType);

                if (enabled)
                {
                    DisableOtherLevelsLocked(profile);

                    profile.Enabled = true;
                    QueueProfileReportLocked(profile, ProfileEnabledReportType);
                }

                m_managedProfiles.push_back(std::move(profile));
            }

            SendQueuedProfileReports();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::RemoveProfile(
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            ProfileLocation location{};
            std::array<uint8_t, 5> id{};

            if (!TryLocationForAddress(address, location) || !TryProfileIdBytes(profileId, id))
            {
                return false;
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = FindManagedProfileLocked(location, id);

                if (entry == m_managedProfiles.end())
                {
                    return false;
                }

                if (entry->Enabled)
                {
                    entry->Enabled = false;
                    QueueProfileReportLocked(*entry, ProfileDisabledReportType);
                }

                QueueProfileReportLocked(*entry, ProfileRemovedReportType);

                m_managedProfiles.erase(entry);
                m_profileRevision++;
            }

            SendQueuedProfileReports();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SetProfileEnabled(
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId,
        bool const enabled) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            ProfileLocation location{};
            std::array<uint8_t, 5> id{};

            if (!TryLocationForAddress(address, location) || !TryProfileIdBytes(profileId, id))
            {
                return false;
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = FindManagedProfileLocked(location, id);

                if (entry == m_managedProfiles.end())
                {
                    return false;
                }

                // Already that way, so there's nothing to report.
                if (entry->Enabled == enabled)
                {
                    return true;
                }

                if (enabled)
                {
                    DisableOtherLevelsLocked(*entry);
                }

                entry->Enabled = enabled;
                m_profileRevision++;

                QueueProfileReportLocked(*entry, enabled ? ProfileEnabledReportType : ProfileDisabledReportType);
            }

            SendQueuedProfileReports();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    foundation::Collections::IVectorView<ci::MidiDeviceProfileState> MidiCapabilityInquiryDeviceResponder::GetProfiles() noexcept
    {
        try
        {
            auto states = winrt::single_threaded_vector<ci::MidiDeviceProfileState>();

            if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                return states.GetView();
            }

            std::vector<ManagedProfile> profiles{};

            {
                std::lock_guard<std::mutex> guard(m_lock);
                profiles = m_managedProfiles;
            }

            for (auto const& profile : profiles)
            {
                auto state = winrt::make_self<MidiDeviceProfileState>();
                state->InternalInitialize(profile.Address, ProfileIdFromBytes(profile.Id), profile.Enabled, profile.ChannelCount);

                states.Append(*state);
            }

            return states.GetView();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                return winrt::single_threaded_vector<ci::MidiDeviceProfileState>().GetView();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SetProfileDetails(
        ci::MidiProfileAddress const& address,
        ci::MidiProfileId const& profileId,
        uint8_t const inquiryTarget,
        foundation::Collections::IIterable<uint8_t> const& targetData) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            ProfileLocation location{};
            std::array<uint8_t, 5> id{};

            if (!TryLocationForAddress(address, location) || !TryProfileIdBytes(profileId, id) || targetData == nullptr)
            {
                return false;
            }

            std::vector<uint8_t> data{};

            for (auto const value : targetData)
            {
                if ((value & 0x80) != 0)
                {
                    return false;
                }

                data.push_back(value);
            }

            uint16_t current{ 0 };
            uint16_t maximum{ 0 };

            bool const isChannelCount = inquiryTarget == native::ProfileDetailsTargetChannelCount;

            if (isChannelCount)
            {
                // Target 0x00 is the channel count of a channel profile, and nothing else.
                if (location.Kind != ProfileKindChannel ||
                    !native::TryReadChannelCountDetails(data.data(), data.size(), &current, &maximum))
                {
                    return false;
                }
            }

            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = FindManagedProfileLocked(location, id);

            if (entry == m_managedProfiles.end())
            {
                return false;
            }

            if (isChannelCount && maximum < entry->ChannelCount)
            {
                return false;
            }

            entry->Details.insert_or_assign(inquiryTarget, std::move(data));

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    uint64_t MidiCapabilityInquiryDeviceResponder::IncomingSetKey(
        uint32_t const peer,
        uint32_t const local,
        uint8_t const requestId) noexcept
    {
        return (static_cast<uint64_t>(peer & 0x0FFFFFFF) << 36) |
            (static_cast<uint64_t>(local & 0x0FFFFFFF) << 8) |
            requestId;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::ExpireIncomingSetsLocked(uint64_t const now)
    {
        for (auto entry = m_incomingSets.begin(); entry != m_incomingSets.end(); )
        {
            bool const stale = !entry->second.Deciding &&
                now >= entry->second.LastChunk &&
                now - entry->second.LastChunk >= IncomingSetChunkWaitMilliseconds;

            entry = stale ? m_incomingSets.erase(entry) : std::next(entry);
        }
    }

    _Use_decl_annotations_
    std::wstring MidiCapabilityInquiryDeviceResponder::EffectiveCanSetLocked(std::wstring const& resource) const
    {
        if (!IsBuiltInResource(resource))
        {
            auto const entry = m_canSet.find(resource);

            if (entry != m_canSet.end())
            {
                return entry->second;
            }
        }

        return std::wstring{ MidiResourceListEntry::CanSetNone() };
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::SendPropertySetReply(
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& local,
        ci::MidiUniqueId const& peer,
        uint8_t const requestId,
        int32_t const status,
        winrt::hstring const& statusMessage) noexcept
    {
        try
        {
            if (local == nullptr || peer == nullptr)
            {
                return;
            }

            json::JsonObject header{};

            header.SetNamedValue(winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(status));

            if (!statusMessage.empty())
            {
                header.SetNamedValue(winrt::hstring{ MessageKey }, json::JsonValue::CreateStringValue(statusMessage));
            }

            auto const maximum = MaximumSystemExclusiveSizeFor(peer.AsCombined28BitValue());

            if (MidiCapabilityInquiryMessageBuilder::GetPropertyChunkCount(header, 0, maximum) == 0)
            {
                // Without this the reply is never sent and the initiator waits out its timeout.
                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_WARNING,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                    TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Set reply header doesn't fit the initiator. Sending 500 instead.", MIDI_SDK_TRACE_MESSAGE_FIELD),
                    TraceLoggingInt32(status, "status"),
                    TraceLoggingUInt32(maximum, "maximum")
                );

                header = json::JsonObject{};
                header.SetNamedValue(winrt::hstring{ StatusKey }, json::JsonValue::CreateNumberValue(500));
            }

            Send(MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
                0,
                group,
                ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiryReply,
                local,
                peer,
                requestId,
                header,
                nullptr,
                maximum));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::RetireIncomingSetForNak(
        ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        try
        {
            if (message.OriginalMessageType() != ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiry ||
                message.SourceMuid() == nullptr ||
                message.DestinationMuid() == nullptr)
            {
                return false;
            }

            auto const details = message.StatusDetails();

            if (details == nullptr || details.Size() < 1)
            {
                return false;
            }

            auto const key = IncomingSetKey(
                message.SourceMuid().AsCombined28BitValue(),
                message.DestinationMuid().AsCombined28BitValue(),
                details.GetAt(0));

            std::lock_guard<std::mutex> guard(m_lock);

            // A Set being decided ends with no reply: the decision finds it gone.
            return m_incomingSets.erase(key) > 0;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::HandleManagedPropertySet(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            auto const peer = message.SourceMuid();

            if (peer == nullptr || block.Muid == nullptr || !message.HasPropertyExchangeFields())
            {
                return;
            }

            auto const requestId = message.RequestId();
            auto const key = IncomingSetKey(peer.AsCombined28BitValue(), block.Muid.AsCombined28BitValue(), requestId);
            auto const now = MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds();
            auto const format = message.SourceVersion();

            std::vector<uint8_t> chunk{};

            if (auto const body = message.Body(); body != nullptr && body.Size() > 0)
            {
                chunk.resize(body.Size());
                body.GetMany(0, chunk);
            }

            int32_t replyStatus{ 0 };
            std::wstring_view replyMessage{};
            bool outOfSequence{ false };
            bool complete{ false };
            IncomingSet completed{};

            // M2-103-UM sections 15.2 and 15.3: the responder does flow control on no resource. It
            // answers on the first chunk, because a flow control sender waits for an ACK after
            // each one. A flowControl that isn't a Boolean is a wrong-typed field, which is 400.
            int32_t flowControlStatus{ 0 };

            if (message.ChunkNumber() == 1)
            {
                auto const header = message.Header();

                if (header != nullptr && header.HasKey(winrt::hstring{ FlowControlKey }))
                {
                    auto const flowControl = header.GetNamedValue(winrt::hstring{ FlowControlKey });

                    if (flowControl.ValueType() != json::JsonValueType::Boolean)
                    {
                        flowControlStatus = 400;
                    }
                    else if (flowControl.GetBoolean())
                    {
                        flowControlStatus = 406;
                    }
                }
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                ExpireIncomingSetsLocked(now);

                auto entry = m_incomingSets.find(key);

                if (entry == m_incomingSets.end())
                {
                    if (m_incomingSets.size() >= MaximumIncomingSetCount)
                    {
                        replyStatus = 500;
                    }
                    else
                    {
                        IncomingSet created{};
                        created.Peer = peer.AsCombined28BitValue();
                        created.Local = block.Muid.AsCombined28BitValue();
                        created.RequestId = requestId;
                        created.Generation = m_nextIncomingSetGeneration++;
                        created.Format = format;
                        created.Limit = m_receivablePropertySetMaximumSize.load();
                        created.HeaderText = message.HeaderText();
                        created.Header = message.Header();
                        created.LastChunk = now;

                        entry = m_incomingSets.emplace(key, std::move(created)).first;
                    }
                }
                else if (entry->second.Finished || entry->second.Deciding)
                {
                    // Answered already, or still being decided. Only one reply goes out.
                    return;
                }

                if (replyStatus == 0)
                {
                    auto& incoming = entry->second;

                    if (incoming.Format != format)
                    {
                        // One request can't change format between chunks. It's dropped unanswered.
                        m_incomingSets.erase(entry);
                        return;
                    }

                    incoming.LastChunk = now;

                    if (flowControlStatus != 0)
                    {
                        // Answered now. Later chunks of this Set are ignored.
                        replyStatus = flowControlStatus;
                        replyMessage = flowControlStatus == 406 ? std::wstring_view{ FlowControlNotSupported } : std::wstring_view{};
                        incoming.Finished = true;
                        incoming.Body.clear();
                    }
                    else
                    {
                        switch (incoming.Sequence.Accept(message.ChunkNumber(), message.ChunkCount(), chunk.size(), incoming.Limit))
                        {
                        case native::ChunkAcceptance::More:
                            incoming.Body.insert(incoming.Body.end(), chunk.begin(), chunk.end());
                            break;

                        case native::ChunkAcceptance::Complete:
                            incoming.Body.insert(incoming.Body.end(), chunk.begin(), chunk.end());
                            incoming.Deciding = true;
                            complete = true;
                            completed = incoming;
                            break;

                        case native::ChunkAcceptance::TooLarge:
                            replyStatus = 413;
                            incoming.Finished = true;
                            incoming.Body.clear();
                            break;

                        case native::ChunkAcceptance::Incomplete:
                            replyStatus = native::PropertyStatusIncompleteData;
                            m_incomingSets.erase(entry);
                            break;

                        case native::ChunkAcceptance::OutOfSequence:
                        default:
                            outOfSequence = true;
                            incoming.Finished = true;
                            incoming.Body.clear();
                            break;
                        }
                    }
                }
            }

            if (replyStatus != 0)
            {
                SendPropertySetReply(group, block.Muid, peer, requestId, replyStatus, winrt::hstring{ replyMessage });
                return;
            }

            if (outOfSequence)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusChunksOutOfSequence);
                return;
            }

            if (!complete)
            {
                return;
            }

            PendingSet pending{};
            pending.Key = key;
            pending.Generation = completed.Generation;
            pending.Peer = peer;
            pending.Local = block.Muid;
            pending.Group = group;
            pending.RequestId = requestId;
            pending.LastChunk = message.ChunkNumber();
            pending.Arrived = now;

            auto const status = CheckPropertySet(completed, message, group, block, pending);

            if (status != 0)
            {
                bool owned{ false };

                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    auto const entry = m_incomingSets.find(key);

                    if (entry != m_incomingSets.end() && entry->second.Generation == completed.Generation)
                    {
                        m_incomingSets.erase(entry);
                        owned = true;
                    }
                }

                // A negative status is a request the responder drops without a reply.
                if (owned && status > 0)
                {
                    SendPropertySetReply(group, block.Muid, peer, requestId, status, winrt::hstring{});
                }

                return;
            }

            DecidePropertySet(std::move(pending));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    int32_t MidiCapabilityInquiryDeviceResponder::CheckPropertySet(
        IncomingSet const& incoming,
        ci::MidiCapabilityInquiryMessage const& /*message*/,
        midi2::MidiGroup const& group,
        LocalBlock const& /*block*/,
        PendingSet& pending) noexcept
    {
        try
        {
            auto const header = incoming.Header;

            if (header == nullptr)
            {
                return 400;
            }

            auto const isType = [&header](std::wstring_view const name, json::JsonValueType const type)
            {
                return header.GetNamedValue(winrt::hstring{ name }).ValueType() == type;
            };

            // 400: the header doesn't say what to set, or says it with the wrong types.
            if (!header.HasKey(winrt::hstring{ ResourceNameKey }) || !isType(ResourceNameKey, json::JsonValueType::String))
            {
                return 400;
            }

            for (auto const name : { ResourceIdKey, MediaTypeKey, MutualEncodingKey })
            {
                if (header.HasKey(winrt::hstring{ name }) && !isType(name, json::JsonValueType::String))
                {
                    return 400;
                }
            }

            if (header.HasKey(winrt::hstring{ SetPartialKey }) && !isType(SetPartialKey, json::JsonValueType::Boolean))
            {
                return 400;
            }

            auto const resource = header.GetNamedString(winrt::hstring{ ResourceNameKey });
            auto const resourceId = header.GetNamedString(winrt::hstring{ ResourceIdKey }, L"");
            auto const isPartial = header.GetNamedBoolean(winrt::hstring{ SetPartialKey }, false);
            auto const mediaType = header.GetNamedString(winrt::hstring{ MediaTypeKey }, winrt::hstring{ JsonMediaType });
            auto const encoding = header.GetNamedString(winrt::hstring{ MutualEncodingKey }, winrt::hstring{ AsciiEncoding });

            if (resource.empty())
            {
                return 400;
            }

            // 405: identity and catalog resources are the responder's own.
            if (IsBuiltInResource(resource))
            {
                return 405;
            }

            auto const storageKey = ResourceKey(resource, resourceId);

            bool hasData{ false };
            std::string stored{};
            std::wstring canSet{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const data = m_resources.find(storageKey);

                if (data != m_resources.end())
                {
                    hasData = true;
                    stored = data->second;

                    auto const revision = m_resourceRevisions.find(storageKey);
                    pending.Revision = revision != m_resourceRevisions.end() ? revision->second : 0;
                }

                canSet = EffectiveCanSetLocked(std::wstring{ resource });
            }

            bool const writable = canSet != std::wstring_view{ MidiResourceListEntry::CanSetNone() };

            // 404: nothing by that name. A writable resource with no data yet exists when no resId is named.
            if (!hasData && !(writable && resourceId.empty()))
            {
                return 404;
            }

            // 405: not writable, or only whole values can be written.
            if (!writable || (isPartial && canSet != std::wstring_view{ MidiResourceListEntry::CanSetPartial() }))
            {
                return 405;
            }

            // 415: the responder stores JSON text only.
            if (!native::MediaTypesMatch(mediaType.c_str(), mediaType.size(), JsonMediaType.data(), JsonMediaType.size()) ||
                encoding != winrt::hstring{ AsciiEncoding })
            {
                return 415;
            }

            std::string bodyText(incoming.Body.begin(), incoming.Body.end());
            auto const text = winrt::to_hstring(bodyText);

            json::JsonValue parsed{ nullptr };

            if (!json::JsonValue::TryParse(text, parsed) || parsed == nullptr)
            {
                return 400;
            }

            json::IJsonValue newValue{ nullptr };

            if (isPartial)
            {
                if (parsed.ValueType() != json::JsonValueType::Object)
                {
                    return 400;
                }

                std::vector<std::pair<std::vector<std::wstring>, json::IJsonValue>> changes{};

                for (auto const& pair : parsed.GetObject())
                {
                    std::vector<std::wstring> tokens{};

                    if (!TryParseJsonPointer(pair.Key(), tokens))
                    {
                        return 400;
                    }

                    auto const type = pair.Value().ValueType();

                    if (type != json::JsonValueType::String &&
                        type != json::JsonValueType::Number &&
                        type != json::JsonValueType::Boolean)
                    {
                        return 400;
                    }

                    // Two paths where one is inside the other leave the result undefined.
                    for (auto const& earlier : changes)
                    {
                        auto const shorter = (std::min)(earlier.first.size(), tokens.size());

                        if (std::equal(tokens.begin(), tokens.begin() + shorter, earlier.first.begin()))
                        {
                            return 400;
                        }
                    }

                    changes.emplace_back(std::move(tokens), pair.Value());
                }

                if (hasData)
                {
                    json::JsonValue target{ nullptr };

                    if (json::JsonValue::TryParse(winrt::to_hstring(stored), target) && target != nullptr)
                    {
                        for (auto const& change : changes)
                        {
                            if (!TrySetJsonPointerValue(target, change.first, 0, change.second))
                            {
                                return 400;
                            }
                        }

                        newValue = target;
                    }
                }
            }
            else
            {
                newValue = parsed;
            }

            pending.Resource = resource;
            pending.ResourceId = resourceId;
            pending.IsPartial = isPartial;
            pending.CanApply = hasData && newValue != nullptr;

            if (pending.CanApply)
            {
                pending.NewValue = ToSevenBitJson(newValue.Stringify());
            }

            auto request = winrt::make_self<MidiPropertySetRequest>();
            request->InternalSetResource(resource, resourceId, isPartial);
            request->InternalSetHeader(incoming.HeaderText, header);
            request->InternalSetEncoding(winrt::hstring{ JsonMediaType }, winrt::hstring{ AsciiEncoding });
            request->InternalSetBody(incoming.Body, text, parsed);
            request->InternalSetAddressing(pending.Peer, pending.Local, group, incoming.RequestId);
            pending.Request = *request;

            // How long the application can take depends on what the initiator understands.
            bool hasDiscoveryFormat{ false };
            uint8_t discoveryFormat{ 0 };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const known = m_peerDiscoveryFormats.find(incoming.Peer);

                if (known != m_peerDiscoveryFormats.end())
                {
                    hasDiscoveryFormat = true;
                    discoveryFormat = known->second;
                }
            }

            auto const policy = native::PropertySetTimeoutWaitPolicyFor(incoming.Format, false, hasDiscoveryFormat, discoveryFormat);

            if (policy == native::PropertySetTimeoutWaitPolicy::Invalid)
            {
                return -1;
            }

            pending.TimeoutWaitAllowed = policy == native::PropertySetTimeoutWaitPolicy::Allowed;

            return 0;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return 500;
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::RaisePropertySetRequested(
        winrt::com_ptr<MidiPropertySetRequestedEventArgs> args)
    {
        auto strongThis{ get_strong() };

        bool threw{ false };

        try
        {
            co_await winrt::resume_background();

            threw = m_propertySetHandlers.Invoke(*this, *args);
        }
        catch (...)
        {
            // A handler that fails refuses the Set.
            LOG_CAUGHT_EXCEPTION();
            threw = true;
        }

        args->InternalEndDispatch(threw);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::DecidePropertySet(PendingSet pending)
    {
        auto strongThis{ get_strong() };

        // Ends the Set if it's still this one's to end. False when a NAK, a MUID change or
        // the peer leaving retired it, in which case nothing is sent.
        auto const takeOwnership = [&]()
        {
            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = m_incomingSets.find(pending.Key);

            if (entry == m_incomingSets.end() || entry->second.Generation != pending.Generation)
            {
                return false;
            }

            m_incomingSets.erase(entry);
            return true;
        };

        try
        {
            co_await winrt::resume_background();

            auto args = winrt::make_self<MidiPropertySetRequestedEventArgs>();
            args->InternalInitialize(pending.Request);
            args->InternalSetCanApply(pending.CanApply);
            args->InternalSetReplyLimit(MaximumSystemExclusiveSizeFor(pending.Peer.AsCombined28BitValue()));

            // Held until every handler returns, so a deferral taken in a handler is counted in time.
            args->InternalBeginDispatch();
            RaisePropertySetRequested(args);

            uint32_t attempted{ 0 };
            uint32_t sent{ 0 };

            while (true)
            {
                auto const deadline = native::PropertySetDecisionDeadline(pending.Arrived, pending.TimeoutWaitAllowed, sent);
                auto const next = pending.TimeoutWaitAllowed
                    ? native::PropertySetNextTimeoutWait(pending.Arrived, attempted)
                    : UINT64_MAX;

                if (args->InternalWaitUntil((std::min)(next, deadline)))
                {
                    break;
                }

                auto const now = MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds();

                if (now >= deadline)
                {
                    break;
                }

                if (now >= next)
                {
                    attempted++;

                    bool live{ false };

                    {
                        std::lock_guard<std::mutex> guard(m_lock);

                        auto const entry = m_incomingSets.find(pending.Key);
                        live = entry != m_incomingSets.end() && entry->second.Generation == pending.Generation;
                    }

                    if (!live)
                    {
                        break;
                    }

                    // Timeout Wait: the decision needs another 10 seconds.
                    auto details = winrt::single_threaded_vector<uint8_t>({
                        pending.RequestId,
                        static_cast<uint8_t>(pending.LastChunk & 0x7F),
                        static_cast<uint8_t>((pending.LastChunk >> 7) & 0x7F),
                        0,
                        0 });

                    if (Send(MidiCapabilityInquiryMessageBuilder::InternalBuildAcknowledgmentForReceiver(
                        0,
                        pending.Group,
                        false,
                        native::DeviceIdFunctionBlock,
                        pending.Local,
                        pending.Peer,
                        ci::MidiCapabilityInquiryMessageType::PropertySetDataInquiry,
                        native::AcknowledgmentStatusTimeoutWait,
                        native::PropertySetTimeoutWaitUnits,
                        details,
                        winrt::hstring{},
                        MaximumSystemExclusiveSizeFor(pending.Peer.AsCombined28BitValue()))))
                    {
                        sent++;
                    }
                }
            }

            auto const outcome = args->InternalFinish();
            auto const& decision = outcome.Decision;

            int32_t status{ 0 };
            winrt::hstring statusMessage{};
            bool commit{ false };
            bool notify{ false };

            if (decision.IsRefused())
            {
                status = decision.Status;

                switch (decision.SdkRefusal)
                {
                case native::PropertySetSdkRefusal::InvalidResponse: statusMessage = SetRefusalInvalidResponse; break;
                case native::PropertySetSdkRefusal::ConflictingResponses: statusMessage = SetRefusalConflictingResponses; break;
                case native::PropertySetSdkRefusal::HandlerFailed: statusMessage = SetRefusalHandlerFailed; break;
                default: statusMessage = outcome.Message; break;
                }
            }
            else if (outcome.Unsettled)
            {
                status = native::PropertyStatusTimeout;
            }
            else if (!decision.HasSelection)
            {
                // Nobody answered. The SDK writes the value when it holds the data.
                commit = pending.CanApply;
                status = commit ? 0 : 405;
            }
            else if (decision.Status == 201)
            {
                status = 201;
                statusMessage = outcome.Message;
            }
            else if (!decision.Apply)
            {
                status = 200;
                statusMessage = outcome.Message;
            }
            else
            {
                commit = true;
                statusMessage = outcome.Message;
            }

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_incomingSets.find(pending.Key);

                if (entry == m_incomingSets.end() || entry->second.Generation != pending.Generation)
                {
                    // Retired while the application decided. Nothing is sent and nothing applied.
                    co_return;
                }

                m_incomingSets.erase(entry);

                if (commit)
                {
                    auto const canSet = EffectiveCanSetLocked(std::wstring{ pending.Resource });
                    auto const storageKey = ResourceKey(pending.Resource, pending.ResourceId);
                    auto const data = m_resources.find(storageKey);
                    auto const revision = m_resourceRevisions.find(storageKey);
                    auto const current = revision != m_resourceRevisions.end() ? revision->second : 0;

                    if (canSet == std::wstring_view{ MidiResourceListEntry::CanSetNone() } ||
                        (pending.IsPartial && canSet != std::wstring_view{ MidiResourceListEntry::CanSetPartial() }))
                    {
                        // Write permission was taken away while the application decided.
                        status = 405;
                        statusMessage = winrt::hstring{};
                    }
                    else if (data == m_resources.end() || current != pending.Revision)
                    {
                        // The data changed while the application decided, so the value is stale.
                        status = 500;
                        statusMessage = winrt::hstring{};
                    }
                    else
                    {
                        data->second = pending.NewValue;
                        m_resourceRevisions.insert_or_assign(storageKey, ++m_resourceRevisionCounter);
                        status = 200;
                        notify = true;
                    }
                }
            }

            SendPropertySetReply(pending.Group, pending.Local, pending.Peer, pending.RequestId, status, statusMessage);

            if (notify)
            {
                NotifyResourceChanged(pending.Resource, pending.ResourceId);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                if (takeOwnership())
                {
                    SendPropertySetReply(pending.Group, pending.Local, pending.Peer, pending.RequestId, 500, winrt::hstring{});
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SetResourceCanSet(
        winrt::hstring const& resource,
        winrt::hstring const& canSet) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            if (IsBuiltInResource(resource))
            {
                return false;
            }

            auto const none = MidiResourceListEntry::CanSetNone();
            auto const full = MidiResourceListEntry::CanSetFull();
            auto const partial = MidiResourceListEntry::CanSetPartial();

            if (canSet != none && canSet != full && canSet != partial)
            {
                return false;
            }

            std::lock_guard<std::mutex> guard(m_lock);

            if (canSet == none)
            {
                // Pending writes to the resource are refused when their decision ends.
                m_canSet.erase(std::wstring{ resource });
            }
            else
            {
                m_canSet.insert_or_assign(std::wstring{ resource }, std::wstring{ canSet });
                m_setsAreManaged = true;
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
    winrt::hstring MidiCapabilityInquiryDeviceResponder::GetResourceCanSet(winrt::hstring const& resource) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return MidiResourceListEntry::CanSetNone();
        }

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            return winrt::hstring{ EffectiveCanSetLocked(std::wstring{ resource }) };
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return MidiResourceListEntry::CanSetNone();
        }
    }

    uint32_t MidiCapabilityInquiryDeviceResponder::ReceivablePropertySetMaximumSize() const noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return 0;
        }

        return m_receivablePropertySetMaximumSize.load();
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::TrySetReceivablePropertySetMaximumSize(uint32_t const byteCount) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        if (byteCount == 0 || byteCount > native::MaximumPropertyTransferByteCount)
        {
            return false;
        }

        m_receivablePropertySetMaximumSize = byteCount;

        return true;
    }
}
