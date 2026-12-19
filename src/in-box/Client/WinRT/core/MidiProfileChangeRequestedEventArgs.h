// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProfileChangeRequestedEventArgs.g.h"

#include <atomic>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileChangeRequestedEventArgs : MidiProfileChangeRequestedEventArgsT<MidiProfileChangeRequestedEventArgs>
    {
        MidiProfileChangeRequestedEventArgs() = default;

        ci::MidiProfileChangeRequest Request() const noexcept { return m_request; }

        // Starts true. Once any handler refuses the change, it stays refused.
        bool Accept() const noexcept { return m_accept.load(); }
        void Accept(_In_ bool const value) noexcept
        {
            if (!value)
            {
                m_accept.store(false);
            }
        }

        foundation::Deferral GetDeferral() noexcept { return nullptr; }

        // Not projected.
        void InternalInitialize(_In_ ci::MidiProfileChangeRequest const& request) noexcept { m_request = request; }

    private:
        ci::MidiProfileChangeRequest m_request{ nullptr };
        std::atomic<bool> m_accept{ true };
    };
}
