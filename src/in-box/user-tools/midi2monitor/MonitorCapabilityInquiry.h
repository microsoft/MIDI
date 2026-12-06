// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Names MIDI-CI messages. The capture worker joins 7-bit SysEx packets into whole messages, and
// when one turns out to be MIDI-CI, it's read with the MIDI-CI catalog that MIDI Explorer uses
// too (midi-app-shared\MidiCiCatalog). The row for the packet that finished the message then
// shows the message's name, and its tooltip shows the fields.

#include <span>

#include "MidiSysEx7Assembler.h"

namespace midi2monitor
{
    // What a row shows for a MIDI-CI message. Made once, on the capture worker thread, and never
    // changed after, so every thread can read it.
    struct CapabilityInquiryDescription
    {
        std::wstring Title{};
        uint32_t SourceMuid{ 0 };
        uint32_t DestinationMuid{ 0 };
        uint8_t Version{ 0 };

        // "Field: value - meaning", one per line
        std::wstring FieldsText{};
    };

    // Null unless the payload (without F0 and F7) is a MIDI-CI message.
    std::shared_ptr<CapabilityInquiryDescription const> DescribeCapabilityInquiry(
        _In_ std::span<uint8_t const> payload) noexcept;

    // "0x05D21E74", or the broadcast MUID marked as such
    std::wstring CapabilityInquiryMuidText(_In_ uint32_t muid) noexcept;

    // Joins SysEx packets per source and group. Capture worker thread only.
    class CapabilityInquiryTracker
    {
    public:
        // Feeds one message. Returns the description when this message finished a MIDI-CI SysEx.
        std::shared_ptr<CapabilityInquiryDescription const> Add(
            _In_ uint16_t sourceSlot,
            _In_ std::span<uint32_t const> words,
            _In_ uint64_t timestamp) noexcept;

        void Reset() noexcept;

    private:
        // MIDI-CI messages are far smaller than this; a bigger SysEx is something else
        static constexpr size_t MaximumMessageBytes{ 256 * 1024 };

        std::unordered_map<uint16_t, ::midiapp::MidiSystemExclusive7Assembler> m_assemblers{};
        std::vector<::midiapp::AssembledSysEx7> m_finished{};
    };
}
