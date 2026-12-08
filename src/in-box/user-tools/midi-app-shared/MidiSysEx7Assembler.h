// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Joins 7-bit SysEx UMP packets (message type 3) into whole messages, one group at a time, and
// keeps the packets each message came in. When a sender gets it wrong, the message is still handed
// back, marked with what went wrong, instead of being dropped: that's the point of a tool that
// shows device makers what their device sent.
//
// UMP spec 7.7.1: between the start and end packets of a SysEx on a group, only System Real Time
// messages may come on that same group; anything else on that group ends the SysEx. Messages on
// other groups, and groupless ones (message types 0 and F), don't affect it.
//
// Proposed API: Windows.Devices.Midi2.Utilities.Messages.MidiSystemExclusive7Assembler.
// Plain C++ with no pch and no WinRT, so the unit tests compile it as it ships. Not thread safe:
// feed it from one thread.

#include <sal.h>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace midiapp
{
    struct SysEx7Packet
    {
        uint32_t Word0{ 0 };
        uint32_t Word1{ 0 };
        uint64_t Timestamp{ 0 };
    };

    enum class SysEx7ProblemKind : uint8_t
    {
        // a continue or end with no start before it
        NoStart,

        // a start, or a complete packet, while another SysEx was still open on the group
        StartedAgain,

        // something other than System Real Time came on the group before the end
        Interrupted,

        // a packet said it held more than 6 bytes
        BadByteCount,

        // the message grew past the most this will hold
        TooLong,

        // a packet's status wasn't complete, start, continue or end
        BadStatus,

        // a byte had its top bit set
        NotSevenBit,
    };

    struct SysEx7Problem
    {
        SysEx7ProblemKind Kind{ SysEx7ProblemKind::NoStart };

        // which packet of the message, counted from 0
        uint32_t PacketIndex{ 0 };
    };

    struct AssembledSysEx7
    {
        uint8_t Group{ 0 };

        // without F0 and F7
        std::vector<uint8_t> Payload{};

        std::vector<SysEx7Packet> Packets{};
        std::vector<SysEx7Problem> Problems{};

        // false when the message never got its end packet
        bool Complete{ false };
    };

    class MidiSystemExclusive7Assembler
    {
    public:
        static constexpr size_t DefaultMaximumBytes{ 1024 * 1024 };

        // The most packets one message may take: one byte in each, plus a start and an end that
        // carry none. A message past it is handed back as TooLong, the same as one with too many
        // bytes.
        static constexpr size_t MaximumPacketsFor(_In_ size_t maximumBytes) noexcept
        {
            return maximumBytes + 2;
        }

        explicit MidiSystemExclusive7Assembler(_In_ size_t maximumBytes = DefaultMaximumBytes) noexcept :
            m_maximumBytes(maximumBytes)
        {
        }

        // Feeds one UMP message of any type. Words are the message's own, 1 to 4 of them. Any
        // SysEx this finishes, or gives up on, is appended to finished.
        void Add(
            _In_ std::span<uint32_t const> words,
            _In_ uint64_t timestamp,
            _Inout_ std::vector<AssembledSysEx7>& finished) noexcept;

        // Hands back every SysEx still waiting for its end, marked incomplete, and forgets them.
        void Flush(_Inout_ std::vector<AssembledSysEx7>& finished) noexcept;

        void Reset() noexcept;

    private:
        struct Open
        {
            bool Active{ false };
            AssembledSysEx7 Message{};
        };

        void Finish(_In_ uint8_t group, _In_ bool complete, _Inout_ std::vector<AssembledSysEx7>& finished);

        std::array<Open, 16> m_groups{};
        size_t m_maximumBytes{ DefaultMaximumBytes };
    };
}
