// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>
#include <cstdint>
#include <optional>

namespace midi2monitor
{
    enum class SearchMessageKind
    {
        ChannelVoice,
        System,
        PacketType
    };

    struct MessageSearch
    {
        SearchMessageKind Kind;
        uint8_t Code;
        std::optional<uint8_t> Number{};

        constexpr bool Matches(_In_ uint32_t word0) const noexcept
        {
            auto const type = word0 >> 28;
            switch (Kind)
            {
            case SearchMessageKind::ChannelVoice:
                // Statuses 8 through E are shared by both channel voice formats.
                return (type == 0x4 || (type == 0x2 && Code >= 0x8 && Code <= 0xE)) &&
                    ((word0 >> 20) & 0xF) == Code &&
                    (!Number || ((word0 >> 8) & 0x7F) == *Number);
            case SearchMessageKind::System:
                return type == 0x1 && ((word0 >> 16) & 0xFF) == Code;
            case SearchMessageKind::PacketType:
                return type == Code;
            }
            return false;
        }
    };
}
