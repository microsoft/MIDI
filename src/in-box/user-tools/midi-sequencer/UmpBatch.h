// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Sending several messages in one call to the service. Messages for one destination that come one
// after another with the same timestamp leave together, in the order they came, so the service
// gets them all at once and sends them at the same moment. A call holds whole messages only, never
// part of one, and no more words than the connection takes in one call.
//
// When a call fails, every message in it is lost, and the rest of that timestamp's messages are
// dropped too rather than sent out of context. A SysEx message that lost a packet is cut short:
// its remaining packets are dropped up to its end, and Sequencer never makes up an end packet.
//
// No WinRT, no connection and no pch, so the unit tests drive it with a fake sink. It isn't
// thread safe: its owner keeps it behind a lock.

#include <sal.h>

#include <bitset>
#include <cstdint>
#include <memory>

namespace midisequencer
{
    // Where a call goes. In the app, it's IMidiEndpointConnectionRaw::SendMidiMessagesRaw.
    class IUmpSink
    {
    public:
        virtual ~IUmpSink() = default;

        // The words are one or more whole messages. True when the service took them all.
        virtual bool SendWords(
            _In_ uint64_t timestamp,
            _In_ uint32_t wordCount,
            _In_reads_(wordCount) uint32_t const* words) noexcept = 0;
    };

    // Which SysEx messages lost a packet. A 7-bit SysEx message is followed by its group, and an
    // 8-bit one by its group and stream id.
    class SysExGaps final
    {
    public:
        // Whether a packet can go out. One that continues or ends a message that lost a packet
        // can't. A new message on the same group or stream starts clean.
        bool Admit(_In_ uint32_t firstWord) noexcept;

        // A packet was dropped, so the rest of its message will be too.
        void Lost(_In_ uint32_t firstWord) noexcept;

    private:
        // 16 groups of 7-bit SysEx, then 16 groups of 256 streams of 8-bit SysEx.
        std::bitset<16 + 16 * 256> m_broken{};
    };

    class UmpBatcher final
    {
    public:
        static constexpr uint32_t LargestMessageWords{ 4 };

        // The room is allocated here and never again. A limit under 4 words is taken as 4, so a
        // message always fits.
        UmpBatcher(_In_ IUmpSink& sink, _In_ uint32_t maxWords);

        UmpBatcher(UmpBatcher const&) = delete;
        UmpBatcher& operator=(UmpBatcher const&) = delete;

        // One whole message of 1 to 4 words, counted by the caller from its type. What's waiting
        // is sent first when the timestamp changes or this message wouldn't fit. False when the
        // message was dropped now. One that's kept can still be lost when its call fails.
        bool Add(
            _In_ uint64_t timestamp,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint32_t wordCount) noexcept;

        // Sends what's waiting. Afterward, a timestamp whose call failed can be sent again.
        void Flush() noexcept;

        bool HasPending() const noexcept { return m_wordCount != 0; }
        uint32_t MaxWords() const noexcept { return m_capacity; }

        // Calls made to the sink, messages it took, and messages dropped or lost.
        uint64_t Calls() const noexcept { return m_calls; }
        uint64_t Sent() const noexcept { return m_sent; }
        uint64_t Dropped() const noexcept { return m_dropped; }

    private:
        void SendPending() noexcept;
        void Drop(_In_ uint32_t firstWord) noexcept;

        IUmpSink& m_sink;
        uint32_t m_capacity{ 0 };

        // The waiting words, and where each waiting message starts in them.
        std::unique_ptr<uint32_t[]> m_words{};
        std::unique_ptr<uint32_t[]> m_starts{};
        uint32_t m_wordCount{ 0 };
        uint32_t m_messageCount{ 0 };
        uint64_t m_timestamp{ 0 };

        // Set when a call fails, until the timestamp changes or Flush.
        bool m_failed{ false };
        uint64_t m_failedTimestamp{ 0 };

        SysExGaps m_gaps{};

        uint64_t m_calls{ 0 };
        uint64_t m_sent{ 0 };
        uint64_t m_dropped{ 0 };
    };
}
