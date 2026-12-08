// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "MidiSysEx7Assembler.h"

namespace midiapp
{
    namespace
    {
        constexpr uint8_t MessageTypeOf(uint32_t word0) noexcept { return static_cast<uint8_t>(word0 >> 28); }
        constexpr uint8_t GroupOf(uint32_t word0) noexcept { return static_cast<uint8_t>((word0 >> 24) & 0x0F); }

        constexpr uint8_t MessageTypeUtility{ 0x0 };
        constexpr uint8_t MessageTypeSystem{ 0x1 };
        constexpr uint8_t MessageTypeSysEx7{ 0x3 };
        constexpr uint8_t MessageTypeStream{ 0xF };

        constexpr uint8_t StatusComplete{ 0x0 };
        constexpr uint8_t StatusStart{ 0x1 };
        constexpr uint8_t StatusContinue{ 0x2 };
        constexpr uint8_t StatusEnd{ 0x3 };
    }

    void MidiSystemExclusive7Assembler::Finish(uint8_t group, bool complete, std::vector<AssembledSysEx7>& finished)
    {
        auto& open = m_groups[group & 0x0F];

        if (!open.Active)
        {
            return;
        }

        open.Message.Complete = complete;
        finished.push_back(std::move(open.Message));
        open = Open{};
    }

    _Use_decl_annotations_
    void MidiSystemExclusive7Assembler::Add(std::span<uint32_t const> words, uint64_t timestamp, std::vector<AssembledSysEx7>& finished) noexcept
    {
        try
        {
            if (words.empty())
            {
                return;
            }

            auto const type = MessageTypeOf(words[0]);

            if (type == MessageTypeUtility || type == MessageTypeStream)
            {
                return;
            }

            auto const group = GroupOf(words[0]);
            auto& open = m_groups[group];

            if (type != MessageTypeSysEx7)
            {
                // System Real Time (F8 to FF) may sit inside a SysEx; anything else on this group
                // ends it
                bool const realTime = type == MessageTypeSystem && ((words[0] >> 16) & 0xFF) >= 0xF8;

                if (open.Active && !realTime)
                {
                    open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::Interrupted, static_cast<uint32_t>(open.Message.Packets.size()) });
                    Finish(group, false, finished);
                }

                return;
            }

            SysEx7Packet packet{};
            packet.Word0 = words[0];
            packet.Word1 = words.size() > 1 ? words[1] : 0;
            packet.Timestamp = timestamp;

            auto const status = static_cast<uint8_t>((packet.Word0 >> 20) & 0x0F);
            auto byteCount = static_cast<uint8_t>((packet.Word0 >> 16) & 0x0F);

            uint8_t const bytes[6]
            {
                static_cast<uint8_t>((packet.Word0 >> 8) & 0xFF),
                static_cast<uint8_t>(packet.Word0 & 0xFF),
                static_cast<uint8_t>((packet.Word1 >> 24) & 0xFF),
                static_cast<uint8_t>((packet.Word1 >> 16) & 0xFF),
                static_cast<uint8_t>((packet.Word1 >> 8) & 0xFF),
                static_cast<uint8_t>(packet.Word1 & 0xFF),
            };

            if (status == StatusComplete || status == StatusStart)
            {
                if (open.Active)
                {
                    open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::StartedAgain, static_cast<uint32_t>(open.Message.Packets.size()) });
                    Finish(group, false, finished);
                }

                open.Active = true;
                open.Message.Group = group;
            }
            else if (!open.Active)
            {
                // A continue or end with nothing open. Keep it, so what arrived can be seen.
                open.Active = true;
                open.Message.Group = group;
                open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::NoStart, 0 });
            }

            auto const index = static_cast<uint32_t>(open.Message.Packets.size());

            if (byteCount > 6)
            {
                open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::BadByteCount, index });
                byteCount = 6;
            }

            // A sender can repeat continue packets with no bytes in them forever, which the byte
            // limit alone never stops.
            if (open.Message.Payload.size() + byteCount > m_maximumBytes ||
                open.Message.Packets.size() >= MaximumPacketsFor(m_maximumBytes))
            {
                open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::TooLong, index });
                Finish(group, false, finished);
                return;
            }

            bool reportedEightBit{ false };

            for (uint8_t i = 0; i < byteCount; i++)
            {
                if (bytes[i] >= 0x80 && !reportedEightBit)
                {
                    open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::NotSevenBit, index });
                    reportedEightBit = true;
                }

                open.Message.Payload.push_back(bytes[i]);
            }

            open.Message.Packets.push_back(packet);

            if (status == StatusComplete || status == StatusEnd)
            {
                Finish(group, true, finished);
            }
            else if (status != StatusStart && status != StatusContinue)
            {
                // statuses 4 to F are not SysEx7 packets at all
                open.Message.Problems.push_back(SysEx7Problem{ SysEx7ProblemKind::BadStatus, index });
                Finish(group, false, finished);
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MidiSystemExclusive7Assembler::Flush(std::vector<AssembledSysEx7>& finished) noexcept
    {
        try
        {
            for (uint8_t group = 0; group < 16; group++)
            {
                Finish(group, false, finished);
            }
        }
        catch (...)
        {
        }
    }

    void MidiSystemExclusive7Assembler::Reset() noexcept
    {
        m_groups = {};
    }
}
