// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProfileAddress.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileAddress : MidiProfileAddressT<MidiProfileAddress>
    {
        MidiProfileAddress() = default;

        static ci::MidiProfileAddress CreateChannel(
            _In_ uint8_t const functionBlockNumber,
            _In_ midi2::MidiGroup const& group,
            _In_ midi2::MidiChannel const& channel) noexcept;

        static ci::MidiProfileAddress CreateGroup(
            _In_ uint8_t const functionBlockNumber,
            _In_ midi2::MidiGroup const& group) noexcept;

        static ci::MidiProfileAddress CreateFunctionBlock(
            _In_ uint8_t const functionBlockNumber) noexcept;

        static ci::MidiProfileAddress CreateImplicitFunctionBlock(
            _In_ midi2::MidiGroup const& group) noexcept;

        ci::MidiProfileAddressKind Kind() const noexcept { return m_kind; }
        uint8_t FunctionBlockNumber() const noexcept { return m_functionBlockNumber; }
        midi2::MidiGroup Group() const noexcept { return NewGroup(m_groupIndex); }
        midi2::MidiChannel Channel() const noexcept { return NewChannel(m_channelIndex); }
        uint8_t DeviceId() const noexcept;

        bool IsSameAddressAs(_In_ ci::MidiProfileAddress const& other) const noexcept;

        winrt::hstring ToString() const noexcept;

        // Not projected. Checks the same rules as the public factories and returns null when they
        // are not met.
        static ci::MidiProfileAddress InternalCreate(
            _In_ ci::MidiProfileAddressKind const kind,
            _In_ uint8_t const functionBlockNumber,
            _In_ std::optional<uint8_t> const groupIndex,
            _In_ std::optional<uint8_t> const channelIndex) noexcept;

        std::optional<uint8_t> InternalGroupIndex() const noexcept { return m_groupIndex; }
        std::optional<uint8_t> InternalChannelIndex() const noexcept { return m_channelIndex; }

    private:
        ci::MidiProfileAddressKind m_kind{ ci::MidiProfileAddressKind::FunctionBlock };
        uint8_t m_functionBlockNumber{ 0 };
        std::optional<uint8_t> m_groupIndex{};
        std::optional<uint8_t> m_channelIndex{};
    };
}

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::factory_implementation
{
    struct MidiProfileAddress : MidiProfileAddressT<MidiProfileAddress, implementation::MidiProfileAddress>
    {
    };
}
