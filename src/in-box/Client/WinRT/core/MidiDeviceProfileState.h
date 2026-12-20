// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiDeviceProfileState.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiDeviceProfileState : MidiDeviceProfileStateT<MidiDeviceProfileState>
    {
        MidiDeviceProfileState() = default;

        // MidiProfileAddress has no setters, so the stored address can be shared.
        ci::MidiProfileAddress Address() const noexcept { return m_address; }
        ci::MidiProfileId ProfileId() const noexcept { return NewProfileId(m_profileId); }
        bool IsEnabled() const noexcept { return m_isEnabled; }
        uint16_t ChannelCount() const noexcept { return m_channelCount; }

        // Not projected.
        void InternalInitialize(
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ bool const isEnabled,
            _In_ uint16_t const channelCount) noexcept
        {
            m_address = address;
            m_profileId = ProfileIdBytesOf(profileId);
            m_isEnabled = isEnabled;
            m_channelCount = channelCount;
        }

    private:
        ci::MidiProfileAddress m_address{ nullptr };
        std::optional<MidiProfileIdBytes> m_profileId{};
        bool m_isEnabled{ false };
        uint16_t m_channelCount{ 0 };
    };
}
