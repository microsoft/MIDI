// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiMessageReportResponse.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    // One state message of a report, kept as plain words so every read hands out new packets.
    struct MidiMessageReportPacket
    {
        uint64_t Timestamp{ 0 };
        uint8_t WordCount{ 0 };
        std::array<uint32_t, 4> Words{};
    };

    struct MidiMessageReportResponse : MidiMessageReportResponseT<MidiMessageReportResponse>
    {
        MidiMessageReportResponse() = default;

        ci::MidiCapabilityInquiryStatus Status() const noexcept { return m_status; }
        ci::MidiUniqueId ResponderMuid() const noexcept { return NewMuid(m_responderMuid); }
        ci::MidiCapabilityInquiryMessage Nak() const noexcept { return NewMessage(m_nak); }

        midi2::MidiGroup Group() const noexcept { return NewGroup(m_groupIndex); }
        uint8_t DeviceId() const noexcept { return m_deviceId; }

        ci::MidiMessageReportSystemMessages SystemMessages() const noexcept { return m_systemMessages; }
        ci::MidiMessageReportChannelControllerMessages ChannelControllerMessages() const noexcept { return m_channelControllerMessages; }
        ci::MidiMessageReportNoteDataMessages NoteDataMessages() const noexcept { return m_noteDataMessages; }

        foundation::Collections::IVectorView<midi2::IMidiUniversalPacket> Messages() const noexcept;

        bool WasLimitExceeded() const noexcept { return m_wasLimitExceeded; }

        // Not projected.
        void InternalSetStatus(_In_ ci::MidiCapabilityInquiryStatus const value) noexcept { m_status = value; }
        void InternalSetResponderMuid(_In_ ci::MidiUniqueId const& value) noexcept { m_responderMuid = MuidValueOf(value); }
        void InternalSetNak(_In_ ci::MidiCapabilityInquiryMessage const& value) noexcept { m_nak = MessageBytesOf(value); }

        void InternalSetReportFields(
            _In_ midi2::MidiGroup const& group,
            _In_ uint8_t const deviceId,
            _In_ ci::MidiMessageReportSystemMessages const systemMessages,
            _In_ ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
            _In_ ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept
        {
            m_groupIndex = GroupIndexOf(group);
            m_deviceId = deviceId;
            m_systemMessages = systemMessages;
            m_channelControllerMessages = channelControllerMessages;
            m_noteDataMessages = noteDataMessages;
        }

        void InternalSetMessages(_In_ std::vector<MidiMessageReportPacket> const& value) { m_messages = value; }
        void InternalSetWasLimitExceeded(_In_ bool const value) noexcept { m_wasLimitExceeded = value; }

    private:
        ci::MidiCapabilityInquiryStatus m_status{ ci::MidiCapabilityInquiryStatus::Failed };
        std::optional<uint32_t> m_responderMuid{};
        std::optional<std::vector<uint8_t>> m_nak{};

        std::optional<uint8_t> m_groupIndex{};
        uint8_t m_deviceId{ 0 };
        ci::MidiMessageReportSystemMessages m_systemMessages{ ci::MidiMessageReportSystemMessages::None };
        ci::MidiMessageReportChannelControllerMessages m_channelControllerMessages{ ci::MidiMessageReportChannelControllerMessages::None };
        ci::MidiMessageReportNoteDataMessages m_noteDataMessages{ ci::MidiMessageReportNoteDataMessages::None };
        std::vector<MidiMessageReportPacket> m_messages{};
        bool m_wasLimitExceeded{ false };
    };
}
