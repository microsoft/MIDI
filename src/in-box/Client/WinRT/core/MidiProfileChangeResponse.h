// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProfileChangeResponse.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileChangeResponse : MidiProfileChangeResponseT<MidiProfileChangeResponse>
    {
        MidiProfileChangeResponse() = default;

        ci::MidiCapabilityInquiryStatus Status() const noexcept { return m_status; }
        ci::MidiUniqueId ResponderMuid() const noexcept { return NewMuid(m_responderMuid); }
        ci::MidiCapabilityInquiryMessage Nak() const noexcept { return NewMessage(m_nak); }

        // MidiProfileAddress has no setters, so the stored address can be shared.
        ci::MidiProfileAddress Address() const noexcept { return m_address; }
        bool RequestedStateReached() const noexcept { return m_requestedStateReached; }
        ci::MidiCapabilityInquiryMessage Report() const noexcept { return NewMessage(m_report); }

        // Not projected.
        void InternalSetStatus(_In_ ci::MidiCapabilityInquiryStatus const value) noexcept { m_status = value; }
        void InternalSetResponderMuid(_In_ ci::MidiUniqueId const& value) noexcept { m_responderMuid = MuidValueOf(value); }
        void InternalSetNak(_In_ ci::MidiCapabilityInquiryMessage const& value) noexcept { m_nak = MessageBytesOf(value); }
        void InternalSetAddress(_In_ ci::MidiProfileAddress const& value) noexcept { m_address = value; }
        void InternalSetRequestedStateReached(_In_ bool const value) noexcept { m_requestedStateReached = value; }
        void InternalSetReport(_In_ ci::MidiCapabilityInquiryMessage const& value) noexcept { m_report = MessageBytesOf(value); }

    private:
        ci::MidiCapabilityInquiryStatus m_status{ ci::MidiCapabilityInquiryStatus::Failed };
        std::optional<uint32_t> m_responderMuid{};
        std::optional<std::vector<uint8_t>> m_nak{};

        ci::MidiProfileAddress m_address{ nullptr };
        bool m_requestedStateReached{ false };
        std::optional<std::vector<uint8_t>> m_report{};
    };
}
