// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What each UMP message type is: how many words it takes, and whether it has a group and a
// channel. The Windows MIDI Services SDK is the one source of these facts. It's asked once for
// each of the 16 types, and the answers are kept in a table, so reading a fact on the message
// path costs no WinRT call and no allocation.
//
// This header is free of pch.h, WinRT and XAML, so pure code and the unit tests can include it.

#include <sal.h>
#include <cstdint>

namespace midiapp
{
    struct UmpTypeFacts
    {
        // 1 to 4. 0 only when the SDK couldn't be asked.
        uint8_t WordCount{ 0 };
        bool HasGroup{ false };
        bool HasChannel{ false };
    };

    class UmpMessageFacts final
    {
    public:
        // Asks the SDK about all 16 message types and keeps the answers. Call it once before
        // messages start to flow. Safe from any thread: the first call builds the table, and
        // the rest wait for it and return the same result. False when the SDK couldn't answer,
        // and then every type reads as 0 words with no group and no channel.
        static bool Initialize() noexcept;

        // The facts for a message type, 0 to 15. Higher bits are ignored.
        static UmpTypeFacts const& ForType(_In_ uint8_t messageType) noexcept;

        // The message type is the top 4 bits of the first word.
        static constexpr uint8_t MessageType(_In_ uint32_t firstWord) noexcept
        {
            return static_cast<uint8_t>(firstWord >> 28);
        }

        static uint8_t WordCount(_In_ uint32_t firstWord) noexcept
        {
            return ForType(MessageType(firstWord)).WordCount;
        }

        static bool HasGroup(_In_ uint32_t firstWord) noexcept
        {
            return ForType(MessageType(firstWord)).HasGroup;
        }

        static bool HasChannel(_In_ uint32_t firstWord) noexcept
        {
            return ForType(MessageType(firstWord)).HasChannel;
        }

        // The group and channel are 4-bit fields. These read and write the bits whatever the
        // type, so check HasGroup or HasChannel first.
        static constexpr uint8_t GroupIndex(_In_ uint32_t firstWord) noexcept
        {
            return static_cast<uint8_t>((firstWord >> 24) & 0x0F);
        }

        // An index over 15 leaves the word as it is.
        static constexpr uint32_t WithGroupIndex(_In_ uint32_t firstWord, _In_ uint8_t groupIndex) noexcept
        {
            return groupIndex > 15 ? firstWord : ((firstWord & 0xF0FFFFFFu) | (static_cast<uint32_t>(groupIndex) << 24));
        }

        static constexpr uint8_t ChannelIndex(_In_ uint32_t firstWord) noexcept
        {
            return static_cast<uint8_t>((firstWord >> 16) & 0x0F);
        }

        // An index over 15 leaves the word as it is.
        static constexpr uint32_t WithChannelIndex(_In_ uint32_t firstWord, _In_ uint8_t channelIndex) noexcept
        {
            return channelIndex > 15 ? firstWord : ((firstWord & 0xFFF0FFFFu) | (static_cast<uint32_t>(channelIndex) << 16));
        }
    };
}
