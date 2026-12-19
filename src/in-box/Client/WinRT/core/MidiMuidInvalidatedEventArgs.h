// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiMuidInvalidatedEventArgs.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiMuidInvalidatedEventArgs : MidiMuidInvalidatedEventArgsT<MidiMuidInvalidatedEventArgs>
    {
        MidiMuidInvalidatedEventArgs() = default;

        ci::MidiUniqueId InvalidatedMuid() const noexcept { return NewMuid(m_invalidatedMuid); }

        // Null when no replacement is known.
        ci::MidiUniqueId ReplacementMuid() const noexcept { return NewMuid(m_replacementMuid); }

        bool IsLocal() const noexcept { return m_isLocal; }

        // Null when the identity was not tied to one group.
        midi2::MidiGroup Group() const noexcept { return NewGroup(m_groupIndex); }

        // Null when the identity was not tied to a function block.
        foundation::IReference<uint8_t> FunctionBlockNumber() const noexcept
        {
            if (!m_functionBlockNumber.has_value())
            {
                return nullptr;
            }

            try
            {
                return winrt::box_value(m_functionBlockNumber.value()).as<foundation::IReference<uint8_t>>();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        // Not projected.
        void InternalInitialize(
            _In_ ci::MidiUniqueId const& invalidatedMuid,
            _In_ ci::MidiUniqueId const& replacementMuid,
            _In_ bool const isLocal,
            _In_ midi2::MidiGroup const& group,
            _In_ std::optional<uint8_t> const functionBlockNumber) noexcept
        {
            m_invalidatedMuid = MuidValueOf(invalidatedMuid);
            m_replacementMuid = MuidValueOf(replacementMuid);
            m_isLocal = isLocal;
            m_groupIndex = GroupIndexOf(group);
            m_functionBlockNumber = functionBlockNumber;
        }

    private:
        std::optional<uint32_t> m_invalidatedMuid{};
        std::optional<uint32_t> m_replacementMuid{};
        bool m_isLocal{ false };
        std::optional<uint8_t> m_groupIndex{};
        std::optional<uint8_t> m_functionBlockNumber{};
    };
}
