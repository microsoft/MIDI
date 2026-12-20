// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProcessInquiryCapabilitiesResponse.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProcessInquiryCapabilitiesResponse : MidiProcessInquiryCapabilitiesResponseT<MidiProcessInquiryCapabilitiesResponse>
    {
        MidiProcessInquiryCapabilitiesResponse() = default;

        ci::MidiCapabilityInquiryStatus Status() const noexcept { return m_status; }
        ci::MidiUniqueId ResponderMuid() const noexcept { return NewMuid(m_responderMuid); }
        ci::MidiCapabilityInquiryMessage Nak() const noexcept { return NewMessage(m_nak); }

        bool SupportsMidiMessageReport() const noexcept { return m_supportsMidiMessageReport; }

        // Not projected.
        void InternalSetStatus(_In_ ci::MidiCapabilityInquiryStatus const value) noexcept { m_status = value; }
        void InternalSetResponderMuid(_In_ ci::MidiUniqueId const& value) noexcept { m_responderMuid = MuidValueOf(value); }
        void InternalSetNak(_In_ ci::MidiCapabilityInquiryMessage const& value) noexcept { m_nak = MessageBytesOf(value); }
        void InternalSetSupportsMidiMessageReport(_In_ bool const value) noexcept { m_supportsMidiMessageReport = value; }

    private:
        ci::MidiCapabilityInquiryStatus m_status{ ci::MidiCapabilityInquiryStatus::Failed };
        std::optional<uint32_t> m_responderMuid{};
        std::optional<std::vector<uint8_t>> m_nak{};

        bool m_supportsMidiMessageReport{ false };
    };
}
