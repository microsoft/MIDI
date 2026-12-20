// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiMessageReportGroup.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiMessageReportGroup : MidiMessageReportGroupT<MidiMessageReportGroup>
    {
        MidiMessageReportGroup() = default;

        midi2::MidiGroup Group() const noexcept { return NewGroup(m_groupIndex); }

        // Bit 0 is channel index 0.
        uint16_t ChannelMask() const noexcept { return m_channelMask; }

        ci::MidiMessageReportSystemMessages SystemMessages() const noexcept { return m_systemMessages; }
        ci::MidiMessageReportChannelControllerMessages ChannelControllerMessages() const noexcept { return m_channelControllerMessages; }
        ci::MidiMessageReportNoteDataMessages NoteDataMessages() const noexcept { return m_noteDataMessages; }

        // Not projected.
        void InternalInitialize(
            _In_ midi2::MidiGroup const& group,
            _In_ uint16_t const channelMask,
            _In_ ci::MidiMessageReportSystemMessages const systemMessages,
            _In_ ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
            _In_ ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept
        {
            m_groupIndex = GroupIndexOf(group);
            m_channelMask = channelMask;
            m_systemMessages = systemMessages;
            m_channelControllerMessages = channelControllerMessages;
            m_noteDataMessages = noteDataMessages;
        }

    private:
        std::optional<uint8_t> m_groupIndex{};
        uint16_t m_channelMask{ 0 };
        ci::MidiMessageReportSystemMessages m_systemMessages{ ci::MidiMessageReportSystemMessages::None };
        ci::MidiMessageReportChannelControllerMessages m_channelControllerMessages{ ci::MidiMessageReportChannelControllerMessages::None };
        ci::MidiMessageReportNoteDataMessages m_noteDataMessages{ ci::MidiMessageReportNoteDataMessages::None };
    };
}
