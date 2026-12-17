// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <algorithm>
#include <set>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "MidiCiConversation.h"
#include "MidiCiPropertyBody.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp::ci
{
    namespace
    {
        bool IsWide(uint8_t deviceId) noexcept
        {
            return deviceId == DeviceIdGroup || deviceId == DeviceIdFunctionBlock;
        }

        bool Contains(std::vector<std::wstring> const& list, std::wstring const& value) noexcept
        {
            return std::find(list.begin(), list.end(), value) != list.end();
        }
    }

    _Use_decl_annotations_
    ConversationRow const* MidiCapabilityInquiryConversation::Row(uint32_t number) const noexcept
    {
        return (number == 0 || number > m_rows.size()) ? nullptr : &m_rows[number - 1];
    }

    _Use_decl_annotations_
    ConversationMessage const* MidiCapabilityInquiryConversation::Message(uint32_t number) const noexcept
    {
        return (number == 0 || number > m_messages.size()) ? nullptr : &m_messages[number - 1];
    }

    _Use_decl_annotations_
    ConversationMessage const* MidiCapabilityInquiryConversation::FirstMessage(ConversationRow const& row) const noexcept
    {
        return row.Messages.empty() ? nullptr : Message(row.Messages.front());
    }

    void MidiCapabilityInquiryConversation::Clear() noexcept
    {
        m_messages.clear();
        m_rows.clear();
    }

    _Use_decl_annotations_
    uint32_t MidiCapabilityInquiryConversation::FindChunkRow(ConversationMessage const& message) const noexcept
    {
        auto const& decoded = message.Decoded;
        auto const requestId = decoded.Number(L"requestId");
        auto const chunkNumber = decoded.Number(L"chunkNumber");

        if (decoded.Definition == nullptr || !requestId.has_value() || !chunkNumber.has_value() || *chunkNumber <= 1)
        {
            return 0;
        }

        for (auto row = m_rows.rbegin(); row != m_rows.rend(); ++row)
        {
            if (!row->HasChunks || row->Direction != message.Direction || row->Group != message.Group)
            {
                continue;
            }

            auto const first = FirstMessage(*row);

            if (first == nullptr ||
                first->Decoded.SubId2 != decoded.SubId2 ||
                first->Decoded.SourceMuid != decoded.SourceMuid ||
                first->Decoded.DestinationMuid != decoded.DestinationMuid ||
                first->Decoded.Number(L"requestId") != requestId)
            {
                continue;
            }

            // still collecting: the chunk that says it is the last hasn't come
            bool lastSeen{ false };

            for (auto const number : row->Messages)
            {
                auto const chunk = Message(number);

                if (chunk == nullptr)
                {
                    continue;
                }

                auto const count = chunk->Decoded.Number(L"chunkCount").value_or(0);
                auto const thisChunk = chunk->Decoded.Number(L"chunkNumber").value_or(0);

                if (count != 0 && thisChunk >= count)
                {
                    lastSeen = true;
                }
            }

            return lastSeen ? 0 : row->Number;
        }

        return 0;
    }

    _Use_decl_annotations_
    uint32_t MidiCapabilityInquiryConversation::FindRequest(ConversationMessage const& message, bool& guessed) const noexcept
    {
        guessed = false;

        auto const& decoded = message.Decoded;
        auto const definition = decoded.Definition;

        if (definition == nullptr || definition->Answers.empty())
        {
            return 0;
        }

        bool const anything = Contains(definition->Answers, L"*");

        // a NAK or ACK in the first message format doesn't say what it answers
        auto const original = decoded.Number(L"originalSubId2");

        for (auto row = m_rows.rbegin(); row != m_rows.rend(); ++row)
        {
            if (row->Kind != RowKind::Request ||
                row->Direction == message.Direction ||
                row->Group != message.Group ||
                (row->State != RowState::Waiting && row->State != RowState::Answered))
            {
                continue;
            }

            auto const request = FirstMessage(*row);

            if (request == nullptr || request->Decoded.Definition == nullptr)
            {
                continue;
            }

            auto const& asked = request->Decoded;

            if (!anything && !Contains(definition->Answers, asked.Definition->Id))
            {
                continue;
            }

            bool const muidsMatch =
                (asked.SourceMuid == decoded.DestinationMuid || decoded.DestinationMuid == BroadcastMuid) &&
                (asked.DestinationMuid == decoded.SourceMuid || asked.DestinationMuid == BroadcastMuid);

            if (!muidsMatch)
            {
                continue;
            }

            bool acceptsMany = asked.DestinationMuid == BroadcastMuid;

            switch (definition->Match)
            {
            case MatchBy::MuidAndRequestId:
                if (asked.Number(L"requestId") != decoded.Number(L"requestId"))
                {
                    continue;
                }
                break;

            case MatchBy::MuidMessageAndDeviceId:
                // an inquiry to a group or function block is answered for each channel in it
                if (decoded.DeviceId != asked.DeviceId && !IsWide(asked.DeviceId))
                {
                    continue;
                }
                acceptsMany = acceptsMany || IsWide(asked.DeviceId);
                break;

            case MatchBy::MuidAndOriginalMessage:
                if (original.has_value())
                {
                    if (*original != asked.SubId2)
                    {
                        continue;
                    }

                    // for Property Exchange, the details start with the request ID
                    if (auto const requestId = asked.Number(L"requestId"); requestId.has_value())
                    {
                        auto const details = decoded.Find(L"details");

                        if (details != nullptr && details->Present && details->Length > 0 &&
                            decoded.Payload[details->Offset] != *requestId)
                        {
                            continue;
                        }
                    }
                }
                else
                {
                    guessed = true;
                }
                break;

            default:
                break;
            }

            if (!acceptsMany)
            {
                // one answer of each kind; a second is something nobody asked for
                bool alreadyAnswered{ false };

                for (auto const replyNumber : row->Replies)
                {
                    auto const reply = Row(replyNumber);
                    auto const replyMessage = reply == nullptr ? nullptr : FirstMessage(*reply);

                    if (replyMessage != nullptr && replyMessage->Decoded.SubId2 == decoded.SubId2)
                    {
                        alreadyAnswered = true;
                        break;
                    }
                }

                if (alreadyAnswered)
                {
                    continue;
                }
            }

            return row->Number;
        }

        return 0;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryConversation::UpdateChunks(ConversationRow& row) noexcept
    {
        try
        {
            std::set<uint16_t> seen{};
            uint16_t count{ 0 };
            uint16_t previous{ 0 };

            row.ChunksOutOfOrder = false;

            for (auto const number : row.Messages)
            {
                auto const message = Message(number);

                if (message == nullptr)
                {
                    continue;
                }

                auto const chunk = static_cast<uint16_t>(message->Decoded.Number(L"chunkNumber").value_or(0));
                count = std::max(count, static_cast<uint16_t>(message->Decoded.Number(L"chunkCount").value_or(0)));

                if (chunk <= previous)
                {
                    row.ChunksOutOfOrder = true;
                }

                previous = chunk;
                seen.insert(chunk);
            }

            row.ChunkCount = count;
            row.MissingChunks.clear();

            for (uint16_t chunk = 1; chunk <= count; chunk++)
            {
                if (seen.find(chunk) == seen.end())
                {
                    row.MissingChunks.push_back(chunk);
                }
            }

            if (row.Kind != RowKind::Request)
            {
                bool const complete = count != 0 && previous >= count && row.MissingChunks.empty();
                row.State = complete ? RowState::Done : RowState::Waiting;
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    uint32_t MidiCapabilityInquiryConversation::Add(
        MessageDirection direction,
        uint8_t group,
        uint64_t timestamp,
        AssembledSysEx7 const& sysEx,
        std::vector<uint32_t>& changedRows) noexcept
    {
        try
        {
            auto decoded = DecodeCapabilityInquiryMessage(m_catalog, sysEx.Payload);

            if (!decoded.IsCapabilityInquiry)
            {
                return 0;
            }

            ConversationMessage message{};
            message.Number = static_cast<uint32_t>(m_messages.size() + 1);
            message.Direction = direction;
            message.Group = group & 0x0F;
            message.Timestamp = timestamp;
            message.Decoded = std::move(decoded);
            message.Packets = sysEx.Packets;
            message.PacketProblems = sysEx.Problems;
            message.Complete = sysEx.Complete;

            bool const hasChunks = message.Decoded.Number(L"chunkNumber").has_value();

            if (hasChunks)
            {
                if (auto const rowNumber = FindChunkRow(message); rowNumber != 0)
                {
                    auto& row = m_rows[rowNumber - 1];
                    message.Row = rowNumber;
                    row.Messages.push_back(message.Number);
                    row.LastTimestamp = timestamp;
                    m_messages.push_back(std::move(message));
                    UpdateChunks(row);
                    changedRows.push_back(rowNumber);
                    return rowNumber;
                }
            }

            bool guessed{ false };
            auto const requestNumber = FindRequest(message, guessed);
            auto const definition = message.Decoded.Definition;

            ConversationRow row{};
            row.Number = static_cast<uint32_t>(m_rows.size() + 1);
            row.Direction = direction;
            row.Group = message.Group;
            row.FirstTimestamp = row.LastTimestamp = timestamp;
            row.Messages.push_back(message.Number);
            row.HasChunks = hasChunks;

            if (requestNumber != 0)
            {
                row.Kind = RowKind::Reply;
                row.Answers = requestNumber;
                row.Guessed = guessed;
            }
            else if (definition != nullptr && definition->IsRequest && !(direction == MessageDirection::Received && Contains(definition->Answers, definition->Id)))
            {
                // A message that answers itself, like Profile Specific Data, is a request only when this
                // app sent it. One that arrives with nothing to answer is data nobody asked for, and this
                // app has no answer to give it.
                row.Kind = RowKind::Request;
            }
            else if (definition != nullptr && definition->IsReport)
            {
                row.Kind = RowKind::Report;
            }
            else
            {
                row.Kind = RowKind::Unasked;
            }

            row.State = row.Kind == RowKind::Request ? RowState::Waiting : RowState::Done;

            message.Row = row.Number;
            m_messages.push_back(std::move(message));
            m_rows.push_back(std::move(row));

            auto& added = m_rows.back();

            if (added.HasChunks)
            {
                UpdateChunks(added);
            }

            if (requestNumber != 0)
            {
                auto& request = m_rows[requestNumber - 1];
                request.Replies.push_back(added.Number);
                request.State = RowState::Answered;
                request.LastTimestamp = timestamp;
                changedRows.push_back(requestNumber);
            }

            changedRows.push_back(added.Number);
            return added.Number;
        }
        catch (...)
        {
        }

        return 0;
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryConversation::Expire(uint64_t now, uint64_t timeoutTicks, std::vector<uint32_t>& changedRows) noexcept
    {
        try
        {
            for (auto& row : m_rows)
            {
                if (row.Kind == RowKind::Request)
                {
                    if (now - row.FirstTimestamp < timeoutTicks || now < row.FirstTimestamp)
                    {
                        continue;
                    }

                    if (row.State == RowState::Waiting)
                    {
                        row.State = RowState::NoReply;
                        changedRows.push_back(row.Number);
                    }
                    else if (row.State == RowState::Answered)
                    {
                        row.State = RowState::Done;
                        changedRows.push_back(row.Number);
                    }
                }
                else if (row.State == RowState::Waiting && now >= row.LastTimestamp && now - row.LastTimestamp >= timeoutTicks)
                {
                    row.State = RowState::Incomplete;
                    changedRows.push_back(row.Number);
                }
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    std::wstring MidiCapabilityInquiryConversation::HeaderText(ConversationRow const& row) const noexcept
    {
        try
        {
            for (auto const number : row.Messages)
            {
                auto const message = Message(number);
                auto const header = message == nullptr ? nullptr : message->Decoded.Find(L"header");

                if (header != nullptr && header->Present && header->Length > 0)
                {
                    return header->Text;
                }
            }
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    json::JsonObject MidiCapabilityInquiryConversation::Header(ConversationRow const& row) const noexcept
    {
        try
        {
            json::JsonObject header{ nullptr };

            if (json::JsonObject::TryParse(HeaderText(row), header))
            {
                return header;
            }
        }
        catch (...)
        {
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> MidiCapabilityInquiryConversation::JoinedBody(ConversationRow const& row) const noexcept
    {
        std::vector<uint8_t> body{};

        try
        {
            std::vector<ConversationMessage const*> chunks{};

            for (auto const number : row.Messages)
            {
                if (auto const message = Message(number); message != nullptr)
                {
                    chunks.push_back(message);
                }
            }

            std::stable_sort(chunks.begin(), chunks.end(), [](auto const* a, auto const* b)
            {
                return a->Decoded.Number(L"chunkNumber").value_or(0) < b->Decoded.Number(L"chunkNumber").value_or(0);
            });

            for (auto const* chunk : chunks)
            {
                auto const field = chunk->Decoded.Find(L"body");

                if (field != nullptr && field->Present)
                {
                    auto const bytes = chunk->Decoded.BytesOf(*field);
                    body.insert(body.end(), bytes.begin(), bytes.end());
                }
            }
        }
        catch (...)
        {
        }

        return body;
    }

    _Use_decl_annotations_
    bool NeedsSubscriptionReply(DecodedMessage const& message, uint32_t thisMuid) noexcept
    {
        if (message.Definition == nullptr || message.Definition->Id != L"PropertySubscriptionInquiry" || thisMuid == 0 || message.DestinationMuid != thisMuid)
        {
            return false;
        }

        if (!message.Problems.empty() || !message.Number(L"requestId").has_value())
        {
            return false;
        }

        // the reply goes after the last chunk; 0 chunks means the sender didn't know yet, so it waits
        auto const count = message.Number(L"chunkCount").value_or(1);
        auto const number = message.Number(L"chunkNumber").value_or(1);

        return count != 0 && number == count;
    }

    _Use_decl_annotations_
    bool BuildSubscriptionReply(MidiCapabilityInquiryCatalog const& catalog, DecodedMessage const& message, uint32_t thisMuid, std::vector<uint8_t>& payload) noexcept
    {
        payload.clear();

        try
        {
            auto const reply = catalog.FindMessage(L"PropertySubscriptionInquiryReply");

            if (reply == nullptr || !NeedsSubscriptionReply(message, thisMuid))
            {
                return false;
            }

            // the command is in the first chunk's header; a later chunk without one is a change
            std::wstring command{};

            if (auto const header = message.Find(L"header"); header != nullptr && !header->Text.empty())
            {
                json::JsonObject parsed{ nullptr };

                if (json::JsonObject::TryParse(header->Text, parsed) && parsed.HasKey(L"command") && parsed.Lookup(L"command").ValueType() == json::JsonValueType::String)
                {
                    command = parsed.GetNamedString(L"command");
                }
            }

            json::JsonObject answer{};
            answer.Insert(L"status", json::JsonValue::CreateNumberValue(command == L"start" ? 404 : 200));

            if (command == L"start")
            {
                answer.Insert(L"message", json::JsonValue::CreateStringValue(L"This app has no properties to subscribe to."));
            }

            auto const text = std::wstring{ answer.Stringify() };

            FieldValues values{};
            values[L"requestId"].Number = message.Number(L"requestId");
            values[L"header"].Bytes = ToAsciiJson(text);
            values[L"chunkCount"].Number = 1;
            values[L"chunkNumber"].Number = 1;
            values[L"body"].Bytes = std::vector<uint8_t>{};

            EncodeHeader header{};
            header.DeviceId = message.DeviceId;
            header.Version = message.Version;
            header.SourceMuid = thisMuid;
            header.DestinationMuid = message.SourceMuid;

            std::vector<EncodeProblem> problems{};
            return EncodeCapabilityInquiryMessage(catalog, *reply, header, values, payload, problems);
        }
        catch (...)
        {
        }

        payload.clear();
        return false;
    }
}
