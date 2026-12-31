// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What a .syx file holds, worked out before it's sent. Plain C++, no pch, no WinRT, so the unit
// tests compile it exactly as it ships.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

namespace midisysextool
{
    enum class SysExIdKind : uint8_t
    {
        None = 0,                   // no complete message, or one too short to carry an ID
        Manufacturer = 1,           // a one or three byte manufacturer ID
        UniversalNonRealTime = 2,   // 7E
        UniversalRealTime = 3,      // 7F
        NonCommercial = 4           // 7D, for research and education
    };

    enum class SysExFileProblem : uint8_t
    {
        None = 0,
        Empty = 1,                  // the file has no bytes at all
        NoMessages = 2,             // bytes, but no F0 ... F7 message
        OutsideMessage = 3,         // a byte that isn't inside any F0 ... F7 message
        StartInsideMessage = 4,     // F0 before the open message got its F7
        StatusInsideMessage = 5,    // a status byte other than real time inside a message
        EndOutsideMessage = 6,      // F7 with no F0 before it
        Unterminated = 7            // the file ends before the last message's F7
    };

    struct SysExFileFacts
    {
        uint64_t FileBytes{ 0 };

        // complete F0 ... F7 messages
        uint32_t Messages{ 0 };

        // the bytes between each F0 and F7, so neither of those
        uint64_t DataBytes{ 0 };

        // the longest complete message, F0 and F7 included
        uint64_t LargestMessageBytes{ 0 };

        // From the first complete message. The ID is one byte, or three when it starts with 00.
        SysExIdKind IdKind{ SysExIdKind::None };
        std::vector<uint8_t> Id{};

        // how many different IDs the complete messages carry; more than one means a mixed file
        uint32_t DistinctIds{ 0 };

        // Universal messages only: the device ID and the two sub-IDs, each with whether every
        // message agrees on it. A message may be too short to have a second sub-ID.
        bool HasDeviceId{ false };
        uint8_t DeviceId{ 0 };
        bool DeviceIdsDiffer{ false };

        bool HasSubId1{ false };
        uint8_t SubId1{ 0 };
        bool HasSubId2{ false };
        uint8_t SubId2{ 0 };
        bool SubIdsDiffer{ false };

        // Manufacturer messages only: the bytes after the ID that every message has in common, up
        // to MaximumHeaderBytes. Manufacturers usually put a device ID and a model ID here, but
        // the layout is theirs, so the bytes are reported rather than named.
        std::vector<uint8_t> CommonHeader{};

        // the first thing wrong with the file, and the offset of the byte that showed it
        SysExFileProblem Problem{ SysExFileProblem::None };
        uint64_t ProblemOffset{ 0 };
        uint8_t ProblemByte{ 0 };

        // F8 to FF, which may appear anywhere and are passed through
        uint64_t RealTimeBytes{ 0 };

        bool IsSendable() const noexcept { return Problem == SysExFileProblem::None && Messages > 0; }
    };

    // Reads a file a chunk at a time, so a firmware image of many megabytes never has to be held
    // in memory all at once.
    class SysExFileScanner
    {
    public:
        static constexpr size_t MaximumHeaderBytes = 3;

        void Append(_In_ std::span<uint8_t const> bytes) noexcept;

        // Call once, after the last Append.
        SysExFileFacts Finish() noexcept;

    private:
        void NoteProblem(_In_ SysExFileProblem problem, _In_ uint8_t value) noexcept;
        void CompleteMessage() noexcept;

        // enough to see the ID, the universal device ID and sub-IDs, or the manufacturer's header
        static constexpr size_t LeadBytes = 3 + MaximumHeaderBytes;

        SysExFileFacts m_facts{};
        uint64_t m_offset{ 0 };

        bool m_inside{ false };
        uint64_t m_messageBytes{ 0 };
        uint8_t m_lead[LeadBytes]{};
        size_t m_leadCount{ 0 };

        bool m_headerStarted{ false };
        std::set<uint32_t> m_ids{};
    };
}
