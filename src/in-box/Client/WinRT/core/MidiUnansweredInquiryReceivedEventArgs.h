// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiUnansweredInquiryReceivedEventArgs.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

#include <atomic>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiUnansweredInquiryReceivedEventArgs : MidiUnansweredInquiryReceivedEventArgsT<MidiUnansweredInquiryReceivedEventArgs>
    {
        MidiUnansweredInquiryReceivedEventArgs() = default;

        ci::MidiCapabilityInquiryMessage Message() const noexcept { return NewMessage(m_message); }
        midi2::MidiGroup Group() const noexcept { return NewGroup(m_groupIndex); }
        uint64_t Timestamp() const noexcept { return m_timestamp; }

        // Starts false. Once any handler claims the inquiry, it stays claimed.
        bool Handled() const noexcept { return m_handled.load(); }
        void Handled(_In_ bool const value) noexcept
        {
            if (value)
            {
                m_handled.store(true);
            }
        }

        // Not projected.
        void InternalInitialize(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ uint64_t const timestamp) noexcept
        {
            m_message = MessageBytesOf(message);
            m_groupIndex = GroupIndexOf(group);
            m_timestamp = timestamp;
        }

    private:
        std::optional<std::vector<uint8_t>> m_message{};
        std::optional<uint8_t> m_groupIndex{};
        uint64_t m_timestamp{ 0 };
        std::atomic<bool> m_handled{ false };
    };
}
