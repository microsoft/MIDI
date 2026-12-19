// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiMessageReportRequestedEventArgs.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiMessageReportRequestedEventArgs : MidiMessageReportRequestedEventArgsT<MidiMessageReportRequestedEventArgs>
    {
        MidiMessageReportRequestedEventArgs() = default;

        ci::MidiCapabilityInquiryMessage Request() const noexcept { return NewMessage(m_request); }
        midi2::MidiGroup InquiryGroup() const noexcept { return NewGroup(m_inquiryGroupIndex); }
        uint8_t FunctionBlockNumber() const noexcept { return m_functionBlockNumber; }
        foundation::Collections::IVectorView<ci::MidiMessageReportGroup> ReportGroups() const noexcept;
        uint32_t MaximumMessageCount() const noexcept { return m_maximumMessageCount; }

        // Takes one complete set of state messages for the report. Returns false when the messages
        // can't be taken.
        bool TrySetMessages(
            _In_ foundation::Collections::IIterable<midi2::IMidiUniversalPacket> const& messages) noexcept;

        // Ends the request without a report. Returns false when the request can no longer be ended.
        bool Abort() noexcept;

        foundation::Deferral GetDeferral() noexcept { return nullptr; }

        // Not projected. MidiMessageReportGroup has no setters and copies on read, so the groups can
        // be shared.
        void InternalInitialize(
            _In_ ci::MidiCapabilityInquiryMessage const& request,
            _In_ midi2::MidiGroup const& inquiryGroup,
            _In_ uint8_t const functionBlockNumber,
            _In_ std::vector<ci::MidiMessageReportGroup> const& reportGroups,
            _In_ uint32_t const maximumMessageCount)
        {
            m_request = MessageBytesOf(request);
            m_inquiryGroupIndex = GroupIndexOf(inquiryGroup);
            m_functionBlockNumber = functionBlockNumber;
            m_reportGroups = reportGroups;
            m_maximumMessageCount = maximumMessageCount;
        }

    private:
        std::optional<std::vector<uint8_t>> m_request{};
        std::optional<uint8_t> m_inquiryGroupIndex{};
        uint8_t m_functionBlockNumber{ 0 };
        std::vector<ci::MidiMessageReportGroup> m_reportGroups{};
        uint32_t m_maximumMessageCount{ 0 };
    };
}
