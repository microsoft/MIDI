// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

#include <array>
#include <bitset>
#include <vector>

#include "MidiCiTransaction.h"

// The rules for a MIDI Message Report (M2-101-UM section 9): which inquiries are well formed, which
// groups and channels one asks about, which state messages belong in the reply, and how the reply is
// split into connection calls. Nothing here reads a clock, so deadlines can be checked with made-up
// times. Only PlanReportCalls allocates.

namespace WindowsMidiServicesCapabilityInquiry
{
    // M2-101-UM NAK status code: Error, Retry Suggested. A report that can't be produced ends with it.
    inline constexpr uint8_t NakStatusErrorRetrySuggested{ 0x40 };

    // Device ID for every channel in use on the group the inquiry arrived on.
    inline constexpr uint8_t ReportDeviceIdGroup{ 0x7E };

    // The application has this long from the inquiry's arrival to supply the state, deferrals included.
    inline constexpr uint64_t ReportDecisionBudgetMilliseconds{ 2000 };

    // The most state messages one report may hold, not counting Begin and End, sent or received.
    inline constexpr uint32_t MaximumReportMessageCount{ 65536 };

    inline constexpr uint8_t ReportSystemBits{ 0x07 };
    inline constexpr uint8_t ReportChannelControllerBits{ 0x3F };
    inline constexpr uint8_t ReportNoteDataBits{ 0x1F };

    inline uint64_t ReportDecisionDeadline(
        _In_ uint64_t const requestArrived
    ) noexcept
    {
        return AddMillisecondsSaturating(requestArrived, ReportDecisionBudgetMilliseconds);
    }

    inline bool ReportDecisionExpired(
        _In_ uint64_t const now,
        _In_ uint64_t const deadline
    ) noexcept
    {
        return now >= deadline;
    }


    // ------------------------------------------------------------------ inquiries

    struct ReportRequest
    {
        uint8_t DeviceId{ 0 };
        uint8_t DataControl{ 0 };
        uint8_t System{ 0 };
        uint8_t ChannelController{ 0 };
        uint8_t NoteData{ 0 };
    };

    inline bool IsReportDeviceId(_In_ uint8_t const deviceId) noexcept
    {
        return deviceId <= 0x0F || deviceId == ReportDeviceIdGroup || deviceId == DeviceIdFunctionBlock;
    }

    inline bool IsReportDataControl(_In_ uint8_t const dataControl) noexcept
    {
        return dataControl == MessageDataControlNone ||
            dataControl == MessageDataControlNonDefault ||
            dataControl == MessageDataControlFull;
    }

    // Reads a MIDI Message Report Inquiry (0x42) from its System Exclusive data, starting at the
    // Universal System Exclusive ID. Returns false for one that is malformed: too short, a reserved
    // Device ID or data control value, a reserved bitmap bit, or System messages asked of anything
    // but a whole function block.
    inline bool TryReadReportRequest(
        _In_reads_(size) uint8_t const* const data,
        _In_ size_t const size,
        _Out_ ReportRequest& request
    ) noexcept
    {
        request = ReportRequest{};

        if (data == nullptr || size < CommonHeaderByteCount + 5)
        {
            return false;
        }

        ReportRequest read{};
        read.DeviceId = data[OffsetDeviceId];
        read.DataControl = data[CommonHeaderByteCount];
        read.System = data[CommonHeaderByteCount + 1];
        read.ChannelController = data[CommonHeaderByteCount + 3];
        read.NoteData = data[CommonHeaderByteCount + 4];

        if (!IsReportDeviceId(read.DeviceId) ||
            !IsReportDataControl(read.DataControl) ||
            (read.System & ~ReportSystemBits) != 0 ||
            (read.ChannelController & ~ReportChannelControllerBits) != 0 ||
            (read.NoteData & ~ReportNoteDataBits) != 0)
        {
            return false;
        }

        if (read.System != 0 && read.DeviceId != DeviceIdFunctionBlock)
        {
            return false;
        }

        request = read;
        return true;
    }


    // ------------------------------------------------------------------ registrations and scope

    // What an application said it can report on one group. Bit 0 of Channels is channel index 0.
    struct ReportRegistration
    {
        uint8_t Group{ 0 };
        uint16_t Channels{ 0 };
        uint8_t System{ 0 };
        uint8_t ChannelController{ 0 };
        uint8_t NoteData{ 0 };
    };

    inline bool IsReportRegistrationRemoval(
        _In_ uint16_t const channels,
        _In_ uint8_t const system,
        _In_ uint8_t const channelController,
        _In_ uint8_t const noteData
    ) noexcept
    {
        return channels == 0 && system == 0 && channelController == 0 && noteData == 0;
    }

    // Reserved bits are refused, and so are channel families with no channel to report them on.
    inline bool IsValidReportRegistration(
        _In_ uint16_t const channels,
        _In_ uint32_t const system,
        _In_ uint32_t const channelController,
        _In_ uint32_t const noteData
    ) noexcept
    {
        if ((system & ~static_cast<uint32_t>(ReportSystemBits)) != 0 ||
            (channelController & ~static_cast<uint32_t>(ReportChannelControllerBits)) != 0 ||
            (noteData & ~static_cast<uint32_t>(ReportNoteDataBits)) != 0)
        {
            return false;
        }

        return channels != 0 || (channelController == 0 && noteData == 0);
    }

    // One group of a report: the channels and families it covers.
    struct ReportGroupSelection
    {
        uint8_t Group{ 0 };
        uint16_t Channels{ 0 };
        uint8_t System{ 0 };
        uint8_t ChannelController{ 0 };
        uint8_t NoteData{ 0 };
    };

    struct ReportScope
    {
        // Ascending by group. Only groups with at least one selected family are here.
        std::array<ReportGroupSelection, 16> Groups{};
        size_t GroupCount{ 0 };

        // The union of the selected families, which is what Begin carries.
        uint8_t System{ 0 };
        uint8_t ChannelController{ 0 };
        uint8_t NoteData{ 0 };

        bool IsEmpty() const noexcept { return GroupCount == 0; }
    };

    enum class ReportScopeResult
    {
        Selected,

        // The addressed channel or group isn't in use. The inquiry gets NAK 0x03.
        NotInUse,
    };

    // Chooses what an inquiry is about. registrations holds the block's registrations, at most one
    // per group. A channel (00-0F) or the group (7E) is on the group the inquiry arrived on; the
    // block (7F) covers every registered group. Families are what was asked for and registered,
    // per group. Nothing is added that the inquiry didn't ask for.
    inline ReportScopeResult SelectReportScope(
        _In_reads_(registrationCount) ReportRegistration const* const registrations,
        _In_ size_t const registrationCount,
        _In_ uint8_t const inquiryGroup,
        _In_ ReportRequest const& request,
        _Out_ ReportScope& scope
    ) noexcept
    {
        scope = ReportScope{};

        bool const isChannel = request.DeviceId <= 0x0F;
        bool const isBlock = request.DeviceId == DeviceIdFunctionBlock;
        bool addressInUse{ false };

        for (uint8_t group = 0; group < 16; group++)
        {
            if (!isBlock && group != inquiryGroup)
            {
                continue;
            }

            ReportRegistration const* registration{ nullptr };

            for (size_t i = 0; registrations != nullptr && i < registrationCount; i++)
            {
                if (registrations[i].Group == group)
                {
                    registration = &registrations[i];
                    break;
                }
            }

            if (registration == nullptr)
            {
                continue;
            }

            uint16_t channels = registration->Channels;

            if (isChannel)
            {
                channels &= static_cast<uint16_t>(1u << request.DeviceId);

                if (channels == 0)
                {
                    continue;
                }
            }

            addressInUse = true;

            ReportGroupSelection selection{};
            selection.Group = group;
            selection.System = isBlock ? static_cast<uint8_t>(request.System & registration->System) : 0;

            if (channels != 0)
            {
                selection.ChannelController = static_cast<uint8_t>(request.ChannelController & registration->ChannelController);
                selection.NoteData = static_cast<uint8_t>(request.NoteData & registration->NoteData);
            }

            if ((selection.ChannelController | selection.NoteData) != 0)
            {
                selection.Channels = channels;
            }

            if ((selection.System | selection.ChannelController | selection.NoteData) == 0)
            {
                continue;
            }

            scope.System |= selection.System;
            scope.ChannelController |= selection.ChannelController;
            scope.NoteData |= selection.NoteData;
            scope.Groups[scope.GroupCount++] = selection;
        }

        return addressInUse ? ReportScopeResult::Selected : ReportScopeResult::NotInUse;
    }

    // Begin may report fewer families than were asked for, never more.
    inline bool IsReportBeginWithinRequest(
        _In_ ReportRequest const& request,
        _In_ uint8_t const system,
        _In_ uint8_t const channelController,
        _In_ uint8_t const noteData
    ) noexcept
    {
        return (system & ~request.System) == 0 &&
            (channelController & ~request.ChannelController) == 0 &&
            (noteData & ~request.NoteData) == 0;
    }


    // ------------------------------------------------------------------ state messages

    enum class ReportPacketKind
    {
        Invalid,
        System,
        Midi1ChannelVoice,
        Midi2ChannelVoice,
    };

    // What one state message is, and which families allow it.
    struct ReportPacketInfo
    {
        ReportPacketKind Kind{ ReportPacketKind::Invalid };
        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };

        // Any one of these bits, selected, allows the message.
        uint8_t System{ 0 };
        uint8_t ChannelController{ 0 };
        uint8_t NoteData{ 0 };

        bool IsNoteOn{ false };
        bool IsNoteOff{ false };
        uint8_t Note{ 0 };
    };

    // Reads one packet. Only System Common messages that carry state, MIDI 1.0 Channel Voice and
    // MIDI 2.0 Channel Voice messages that have a report family are anything but Invalid. Relative
    // controllers and per-note management carry no absolute state, so they're Invalid too.
    inline ReportPacketInfo ClassifyReportPacket(
        _In_reads_(wordCount) uint32_t const* const words,
        _In_ size_t const wordCount
    ) noexcept
    {
        ReportPacketInfo info{};

        if (words == nullptr || wordCount == 0)
        {
            return info;
        }

        auto const word0 = words[0];
        auto const messageType = static_cast<uint8_t>((word0 >> 28) & 0x0F);
        auto const group = static_cast<uint8_t>((word0 >> 24) & 0x0F);
        auto const byte2 = static_cast<uint8_t>((word0 >> 16) & 0xFF);
        auto const byte3 = static_cast<uint8_t>((word0 >> 8) & 0xFF);
        auto const byte4 = static_cast<uint8_t>(word0 & 0xFF);
        auto const opcode = static_cast<uint8_t>((byte2 >> 4) & 0x0F);
        auto const channel = static_cast<uint8_t>(byte2 & 0x0F);

        info.Group = group;

        if (messageType == 0x1)
        {
            if (wordCount != 1 || ((byte3 | byte4) & 0x80) != 0)
            {
                return info;
            }

            switch (byte2)
            {
            case 0xF1: info.System = SystemMessageMtcQuarterFrame; break;
            case 0xF2: info.System = SystemMessageSongPosition; break;
            case 0xF3: info.System = SystemMessageSongSelect; break;
            default: return info;
            }

            info.Kind = ReportPacketKind::System;
            return info;
        }

        if (messageType == 0x2)
        {
            if (wordCount != 1 || ((byte3 | byte4) & 0x80) != 0)
            {
                return info;
            }

            info.Channel = channel;

            switch (opcode)
            {
            case 0x8:
                info.NoteData = NoteDataNotes;
                info.IsNoteOff = true;
                info.Note = byte3;
                break;

            case 0x9:
                // Velocity 0 is a Note Off in MIDI 1.0.
                info.NoteData = NoteDataNotes;
                info.IsNoteOn = byte4 != 0;
                info.IsNoteOff = byte4 == 0;
                info.Note = byte3;
                break;

            case 0xA: info.NoteData = NoteDataPolyPressure; break;

            case 0xB:
                info.ChannelController = ChannelControllerControlChange;

                // The parts of a Bank Select, RPN or NRPN sequence are allowed with the family they
                // serve, even when ordinary controllers weren't asked for.
                switch (byte3)
                {
                case 0: case 32: info.ChannelController |= ChannelControllerProgramChange; break;
                case 101: case 100: info.ChannelController |= ChannelControllerRegistered; break;
                case 99: case 98: info.ChannelController |= ChannelControllerAssignable; break;
                case 6: case 38: info.ChannelController |= ChannelControllerRegistered | ChannelControllerAssignable; break;
                default: break;
                }
                break;

            case 0xC: info.ChannelController = ChannelControllerProgramChange; break;
            case 0xD: info.ChannelController = ChannelControllerChannelPressure; break;
            case 0xE: info.ChannelController = ChannelControllerPitchBend; break;
            default: return info;
            }

            info.Kind = ReportPacketKind::Midi1ChannelVoice;
            return info;
        }

        if (messageType == 0x4)
        {
            if (wordCount != 2)
            {
                return info;
            }

            info.Channel = channel;

            switch (opcode)
            {
            case 0x0: info.NoteData = NoteDataRegisteredPerNoteController; break;
            case 0x1: info.NoteData = NoteDataAssignablePerNoteController; break;
            case 0x2: info.ChannelController = ChannelControllerRegistered; break;
            case 0x3: info.ChannelController = ChannelControllerAssignable; break;
            case 0x6: info.NoteData = NoteDataPerNotePitchBend; break;
            case 0x8: info.NoteData = NoteDataNotes; info.IsNoteOff = true; break;
            case 0x9: info.NoteData = NoteDataNotes; info.IsNoteOn = true; break;
            case 0xA: info.NoteData = NoteDataPolyPressure; break;
            case 0xB: info.ChannelController = ChannelControllerControlChange; break;
            case 0xC: info.ChannelController = ChannelControllerProgramChange; break;
            case 0xD: info.ChannelController = ChannelControllerChannelPressure; break;
            case 0xE: info.ChannelController = ChannelControllerPitchBend; break;
            default: return info;
            }

            // Note numbers, controller indexes and RPN or NRPN banks are seven bits.
            bool const byte3IsSevenBit = opcode != 0xC && opcode != 0xD && opcode != 0xE;
            bool const byte4IsSevenBit = opcode == 0x2 || opcode == 0x3;

            if ((byte3IsSevenBit && (byte3 & 0x80) != 0) || (byte4IsSevenBit && (byte4 & 0x80) != 0))
            {
                return info;
            }

            info.Note = byte3;
            info.Kind = ReportPacketKind::Midi2ChannelVoice;
            return info;
        }

        return info;
    }

    inline bool IsReportPacketAllowed(
        _In_ ReportPacketInfo const& info,
        _In_ uint8_t const system,
        _In_ uint8_t const channelController,
        _In_ uint8_t const noteData
    ) noexcept
    {
        if (info.Kind == ReportPacketKind::Invalid)
        {
            return false;
        }

        return (info.System & system) != 0 ||
            (info.ChannelController & channelController) != 0 ||
            (info.NoteData & noteData) != 0;
    }

    // Every Note On in a report needs its Note Off before End.
    class ReportNoteTracker
    {
    public:
        void Apply(_In_ ReportPacketInfo const& info) noexcept
        {
            if (!info.IsNoteOn && !info.IsNoteOff)
            {
                return;
            }

            auto const index = (static_cast<size_t>(info.Group) * 16 + info.Channel) * 128 + (info.Note & 0x7F);

            if (info.IsNoteOn && !m_active.test(index))
            {
                m_active.set(index);
                m_activeCount++;
            }
            else if (info.IsNoteOff && m_active.test(index))
            {
                m_active.reset(index);
                m_activeCount--;
            }
        }

        bool AllReleased() const noexcept { return m_activeCount == 0; }

    private:
        std::bitset<16 * 16 * 128> m_active{};
        uint32_t m_activeCount{ 0 };
    };

    // Checks a provider's state messages, in order, against the report's scope.
    class ReportPacketValidator
    {
    public:
        explicit ReportPacketValidator(_In_ ReportScope const& scope) noexcept
        {
            for (size_t i = 0; i < scope.GroupCount; i++)
            {
                auto const& selection = scope.Groups[i];
                m_groups[selection.Group & 0x0F] = selection;
                m_present[selection.Group & 0x0F] = true;
            }
        }

        // False for a message that doesn't belong in the report. Once false, it stays false.
        bool Accept(
            _In_reads_(wordCount) uint32_t const* const words,
            _In_ size_t const wordCount
        ) noexcept
        {
            if (m_failed)
            {
                return false;
            }

            auto const info = ClassifyReportPacket(words, wordCount);

            if (info.Kind == ReportPacketKind::Invalid || !m_present[info.Group])
            {
                m_failed = true;
                return false;
            }

            auto const& selection = m_groups[info.Group];

            if (info.Kind == ReportPacketKind::System)
            {
                if ((info.System & selection.System) == 0)
                {
                    m_failed = true;
                    return false;
                }

                return true;
            }

            if ((selection.Channels & (1u << info.Channel)) == 0 ||
                !IsReportPacketAllowed(info, 0, selection.ChannelController, selection.NoteData))
            {
                m_failed = true;
                return false;
            }

            // The two Channel Voice protocols don't mix on a group (M2-104-UM section 7.4).
            auto& protocol = m_protocols[info.Group];

            if (protocol == ReportPacketKind::Invalid)
            {
                protocol = info.Kind;
            }
            else if (protocol != info.Kind)
            {
                m_failed = true;
                return false;
            }

            m_notes.Apply(info);
            return true;
        }

        // True when every message was accepted and every note was released.
        bool Finish() const noexcept
        {
            return !m_failed && m_notes.AllReleased();
        }

    private:
        std::array<ReportGroupSelection, 16> m_groups{};
        std::array<bool, 16> m_present{};
        std::array<ReportPacketKind, 16> m_protocols{};
        ReportNoteTracker m_notes{};
        bool m_failed{ false };
    };


    // ------------------------------------------------------------------ sending

    // Splits a report into connection calls of at most maxWords each. Begin, each state message and
    // End are indivisible, and each call holds as many whole ones as fit. calls receives the word
    // count of each call. Returns false, with calls empty, when one of them can't fit in a call.
    inline bool PlanReportCalls(
        _In_ uint32_t const maxWords,
        _In_ uint32_t const beginWords,
        _In_reads_(unitCount) uint8_t const* const unitWordCounts,
        _In_ size_t const unitCount,
        _In_ uint32_t const endWords,
        _Inout_ std::vector<uint32_t>& calls)
    {
        calls.clear();

        if (maxWords == 0 || beginWords == 0 || endWords == 0 || beginWords > maxWords || endWords > maxWords ||
            (unitCount != 0 && unitWordCounts == nullptr))
        {
            return false;
        }

        uint32_t current{ beginWords };

        auto const add = [&](uint32_t const words) -> bool
        {
            if (words == 0 || words > maxWords)
            {
                return false;
            }

            if (current + words > maxWords)
            {
                calls.push_back(current);
                current = 0;
            }

            current += words;
            return true;
        };

        for (size_t i = 0; i < unitCount; i++)
        {
            if (!add(unitWordCounts[i]))
            {
                calls.clear();
                return false;
            }
        }

        if (!add(endWords))
        {
            calls.clear();
            return false;
        }

        calls.push_back(current);
        return true;
    }
}
