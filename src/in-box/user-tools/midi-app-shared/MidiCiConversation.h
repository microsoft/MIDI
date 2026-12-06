// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Every MIDI-CI message that went out or came in on one group, read with the catalog and grouped
// into rows: a request, the replies that answer it, and the messages nobody asked for. Property
// Exchange chunks are kept together in one row, and a request with no answer times out.
//
// How a reply is matched comes from the catalog (matchBy), so a new message pairs correctly
// without code. Proposed API: Windows.Devices.Midi2.CapabilityInquiry.
// MidiCapabilityInquiryTransactionLog. Plain C++ apart from Windows.Data.Json, no pch.
// Not thread safe: use it from one thread.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Windows.Data.Json.h>

#include "MidiCiCatalog.h"
#include "MidiCiFieldCodec.h"
#include "MidiSysEx7Assembler.h"

namespace midiapp::ci
{
    enum class MessageDirection : uint8_t
    {
        Sent,
        Received,
    };

    struct ConversationMessage
    {
        // counted from 1, in the order the conversation saw them
        uint32_t Number{ 0 };

        MessageDirection Direction{ MessageDirection::Received };
        uint8_t Group{ 0 };
        uint64_t Timestamp{ 0 };

        DecodedMessage Decoded{};

        // as they arrived, with anything wrong with them; empty for a message this app sent
        std::vector<SysEx7Packet> Packets{};
        std::vector<SysEx7Problem> PacketProblems{};
        bool Complete{ true };

        // the row the message belongs to
        uint32_t Row{ 0 };
    };

    enum class RowKind : uint8_t
    {
        // a message that expects an answer
        Request,

        // answers an earlier request
        Reply,

        // a device saying something changed, nobody asked
        Report,

        // anything else: a reply nothing here asked for, a message the catalog doesn't know
        Unasked,
    };

    enum class RowState : uint8_t
    {
        // a request with no answer yet, or a reply with more chunks to come
        Waiting,

        // a request that got at least one answer, still open for more
        Answered,

        // closed
        Done,

        // a request that timed out with no answer
        NoReply,

        // chunks never all arrived
        Incomplete,
    };

    struct ConversationRow
    {
        // counted from 1
        uint32_t Number{ 0 };

        RowKind Kind{ RowKind::Unasked };
        RowState State{ RowState::Done };
        MessageDirection Direction{ MessageDirection::Received };
        uint8_t Group{ 0 };

        // the messages in the row, in arrival order; more than one only for chunks
        std::vector<uint32_t> Messages{};

        // for a reply, the request row it answers
        uint32_t Answers{ 0 };

        // the match was the best guess, as for a version 1 NAK, which doesn't say what it answers
        bool Guessed{ false };

        // for a request, its reply rows
        std::vector<uint32_t> Replies{};

        uint64_t FirstTimestamp{ 0 };
        uint64_t LastTimestamp{ 0 };

        // Property Exchange only
        bool HasChunks{ false };
        uint16_t ChunkCount{ 0 };
        bool ChunksOutOfOrder{ false };
        std::vector<uint16_t> MissingChunks{};
    };

    class MidiCapabilityInquiryConversation
    {
    public:
        explicit MidiCapabilityInquiryConversation(_In_ MidiCapabilityInquiryCatalog const& catalog) noexcept :
            m_catalog(catalog)
        {
        }

        // Adds a message. A payload that isn't MIDI-CI is ignored and 0 comes back; otherwise the
        // number of the row it went into, which may be an existing row (a chunk, or a request that
        // got its answer). Rows whose state changed are added to changedRows.
        uint32_t Add(
            _In_ MessageDirection direction,
            _In_ uint8_t group,
            _In_ uint64_t timestamp,
            _In_ AssembledSysEx7 const& sysEx,
            _Inout_ std::vector<uint32_t>& changedRows) noexcept;

        // Closes requests older than timeoutTicks: no answer becomes NoReply, answered ones stop
        // taking more answers, and chunks that never all came are marked Incomplete.
        void Expire(
            _In_ uint64_t now,
            _In_ uint64_t timeoutTicks,
            _Inout_ std::vector<uint32_t>& changedRows) noexcept;

        void Clear() noexcept;

        std::vector<ConversationRow> const& Rows() const noexcept { return m_rows; }
        std::vector<ConversationMessage> const& Messages() const noexcept { return m_messages; }

        ConversationRow const* Row(_In_ uint32_t number) const noexcept;
        ConversationMessage const* Message(_In_ uint32_t number) const noexcept;

        // The first message of a row, which is what the row is named for.
        ConversationMessage const* FirstMessage(_In_ ConversationRow const& row) const noexcept;

        // A Property Exchange row's header, from its first chunk, as text and read as JSON.
        std::wstring HeaderText(_In_ ConversationRow const& row) const noexcept;
        ::winrt::Windows::Data::Json::JsonObject Header(_In_ ConversationRow const& row) const noexcept;

        // A Property Exchange row's body, every chunk's piece joined in chunk order.
        std::vector<uint8_t> JoinedBody(_In_ ConversationRow const& row) const noexcept;

    private:
        uint32_t FindChunkRow(_In_ ConversationMessage const& message) const noexcept;
        uint32_t FindRequest(_In_ ConversationMessage const& message, _Out_ bool& guessed) const noexcept;
        void UpdateChunks(_Inout_ ConversationRow& row) noexcept;

        MidiCapabilityInquiryCatalog const& m_catalog;
        std::vector<ConversationMessage> m_messages{};
        std::vector<ConversationRow> m_rows{};
    };

    // Answering a device's own Subscribe message. Once something subscribes, the device sends
    // Subscribe (0x38) to say the property changed ("full", "partial", "notify") or that the
    // subscription is over ("end"), and it expects a Reply to Subscribe (0x39) with the same
    // request ID. An app that doesn't answer may be unsubscribed. Proposed API:
    // Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquirySubscriptionResponder.
    //
    // True when the message is a Subscribe sent to thisMuid (not broadcast) and it's the last
    // chunk, so a reply is due now. A "start" sent to this app also counts: this app has no
    // properties of its own, so the reply says so.
    bool NeedsSubscriptionReply(_In_ DecodedMessage const& message, _In_ uint32_t thisMuid) noexcept;

    // The reply's payload, without F0 and F7: status 200 for a change or an end, 404 for a
    // request to subscribe to one of this app's properties. False when the message isn't one
    // NeedsSubscriptionReply accepts or the catalog has no Reply to Subscribe.
    bool BuildSubscriptionReply(
        _In_ MidiCapabilityInquiryCatalog const& catalog,
        _In_ DecodedMessage const& message,
        _In_ uint32_t thisMuid,
        _Out_ std::vector<uint8_t>& payload) noexcept;
}
