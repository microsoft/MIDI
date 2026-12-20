// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiPropertyExchangeCodec.g.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiPropertyExchangeCodec
    {
        MidiPropertyExchangeCodec() = default;

        static bool TryEncodeMcoded7(
            _In_ foundation::Collections::IIterable<uint8_t> const& data,
            _Out_ foundation::Collections::IVectorView<uint8_t>& encoded) noexcept;

        static bool TryDecodeMcoded7(
            _In_ foundation::Collections::IIterable<uint8_t> const& encoded,
            _Out_ foundation::Collections::IVectorView<uint8_t>& data) noexcept;
    };
}

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::factory_implementation
{
    struct MidiPropertyExchangeCodec : MidiPropertyExchangeCodecT<MidiPropertyExchangeCodec, implementation::MidiPropertyExchangeCodec, winrt::static_lifetime>
    {
    };
}
