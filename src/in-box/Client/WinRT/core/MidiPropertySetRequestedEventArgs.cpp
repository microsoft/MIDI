// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiPropertySetRequestedEventArgs.h"
#include "CapabilityInquiry.MidiPropertySetRequestedEventArgs.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    _Use_decl_annotations_
    bool MidiPropertySetRequestedEventArgs::TrySetResponse(
        int32_t const /*status*/,
        winrt::hstring const& /*statusMessage*/,
        bool const /*applyToResource*/) noexcept
    {
        return false;
    }
}
