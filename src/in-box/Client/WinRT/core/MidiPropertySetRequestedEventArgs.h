// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiPropertySetRequestedEventArgs.g.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiPropertySetRequestedEventArgs : MidiPropertySetRequestedEventArgsT<MidiPropertySetRequestedEventArgs>
    {
        MidiPropertySetRequestedEventArgs() = default;

        // MidiPropertySetRequest has no setters and copies on read, so the stored request can be shared.
        ci::MidiPropertySetRequest Request() const noexcept { return m_request; }

        // Records the handler's answer to the request. Returns false when no answer can be recorded.
        bool TrySetResponse(
            _In_ int32_t const status,
            _In_ winrt::hstring const& statusMessage,
            _In_ bool const applyToResource) noexcept;

        foundation::Deferral GetDeferral() noexcept { return nullptr; }

        // Not projected.
        void InternalInitialize(_In_ ci::MidiPropertySetRequest const& request) noexcept { m_request = request; }

    private:
        ci::MidiPropertySetRequest m_request{ nullptr };
    };
}
