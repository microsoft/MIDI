// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProfileChangeRequest.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileChangeRequest : MidiProfileChangeRequestT<MidiProfileChangeRequest>
    {
        MidiProfileChangeRequest() = default;

        // MidiDeviceProfileState has no setters and copies on read, so the stored state can be shared.
        ci::MidiDeviceProfileState Profile() const noexcept { return m_profile; }
        ci::MidiProfileId RequestedProfileId() const noexcept { return NewProfileId(m_requestedProfileId); }
        bool TurnOnRequested() const noexcept { return m_turnOnRequested; }
        uint16_t RequestedChannelCount() const noexcept { return m_requestedChannelCount; }
        ci::MidiUniqueId InitiatorMuid() const noexcept { return NewMuid(m_initiatorMuid); }

        // Not projected.
        void InternalInitialize(
            _In_ ci::MidiDeviceProfileState const& profile,
            _In_ ci::MidiProfileId const& requestedProfileId,
            _In_ bool const turnOnRequested,
            _In_ uint16_t const requestedChannelCount,
            _In_ ci::MidiUniqueId const& initiatorMuid) noexcept
        {
            m_profile = profile;
            m_requestedProfileId = ProfileIdBytesOf(requestedProfileId);
            m_turnOnRequested = turnOnRequested;
            m_requestedChannelCount = requestedChannelCount;
            m_initiatorMuid = MuidValueOf(initiatorMuid);
        }

    private:
        ci::MidiDeviceProfileState m_profile{ nullptr };
        std::optional<MidiProfileIdBytes> m_requestedProfileId{};
        bool m_turnOnRequested{ false };
        uint16_t m_requestedChannelCount{ 0 };
        std::optional<uint32_t> m_initiatorMuid{};
    };
}
