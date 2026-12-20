// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProfileDetailsResponse.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileDetailsResponse : MidiProfileDetailsResponseT<MidiProfileDetailsResponse>
    {
        MidiProfileDetailsResponse() = default;

        ci::MidiCapabilityInquiryStatus Status() const noexcept { return m_status; }
        ci::MidiUniqueId ResponderMuid() const noexcept { return NewMuid(m_responderMuid); }
        ci::MidiCapabilityInquiryMessage Nak() const noexcept { return NewMessage(m_nak); }

        // MidiProfileAddress has no setters, so the stored address can be shared.
        ci::MidiProfileAddress Address() const noexcept { return m_address; }
        ci::MidiProfileId ProfileId() const noexcept { return NewProfileId(m_profileId); }
        uint8_t InquiryTarget() const noexcept { return m_inquiryTarget; }
        foundation::Collections::IVectorView<uint8_t> TargetData() const noexcept { return NewByteView(m_targetData); }

        // Not projected.
        void InternalSetStatus(_In_ ci::MidiCapabilityInquiryStatus const value) noexcept { m_status = value; }
        void InternalSetResponderMuid(_In_ ci::MidiUniqueId const& value) noexcept { m_responderMuid = MuidValueOf(value); }
        void InternalSetNak(_In_ ci::MidiCapabilityInquiryMessage const& value) noexcept { m_nak = MessageBytesOf(value); }

        void InternalSetDetails(
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ uint8_t const inquiryTarget,
            _In_ std::vector<uint8_t> const& targetData)
        {
            m_address = address;
            m_profileId = ProfileIdBytesOf(profileId);
            m_inquiryTarget = inquiryTarget;
            m_targetData = targetData;
        }

    private:
        ci::MidiCapabilityInquiryStatus m_status{ ci::MidiCapabilityInquiryStatus::Failed };
        std::optional<uint32_t> m_responderMuid{};
        std::optional<std::vector<uint8_t>> m_nak{};

        ci::MidiProfileAddress m_address{ nullptr };
        std::optional<MidiProfileIdBytes> m_profileId{};
        uint8_t m_inquiryTarget{ 0 };
        std::vector<uint8_t> m_targetData{};
    };
}
