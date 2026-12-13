// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What a script's message object does to the four words behind it: kinds, friendly fields,
// raw fields, bits and bytes, and reset (MIDI Script contract, sections 5 and 15.4 to 15.13).
// Pure: no QuickJS. The field locations come from the API catalog, and the word count, group
// and channel facts come from the Windows MIDI Services SDK through midiapp::UmpMessageFacts.
//
// Every function reads the words each time it's called, so it always describes what's in memory
// now, even after a script changed m.words directly.

#include <sal.h>

#include <cstdint>
#include <optional>

#include "MidiScriptTypes.h"

namespace midiscript
{
    struct MessageOptions
    {
        bool FullScale{ false };
        bool VelocityZeroIsNoteOff{ true };
    };

    // What became of a write. Anything but Written is "ignored and counted".
    enum class WriteOutcome : uint8_t
    {
        Written,
        NotThere,
        ReadOnly,
        VelocityOnNoteOff,
    };

    namespace message
    {
        inline constexpr uint32_t WordsPerMessage{ 4 };

        constexpr uint8_t TypeOf(_In_ uint32_t firstWord) noexcept
        {
            return static_cast<uint8_t>(firstWord >> 28);
        }

        catalog::Layout const& LayoutOf(_In_ uint32_t firstWord) noexcept;

        // From the SDK: 1 to 4. 0 only when the SDK couldn't be asked.
        uint8_t WordCount(_In_ uint32_t firstWord) noexcept;

        Kind KindOf(_In_reads_(4) uint32_t const* words, _In_ MessageOptions const& options) noexcept;

        // Protocol::None reads as undefined.
        Protocol ProtocolOf(_In_ uint32_t firstWord) noexcept;

        std::optional<uint8_t> ValueBits(_In_ uint32_t firstWord) noexcept;

        // A whole number (it may be negative for a relative controller), or nothing when the
        // message doesn't have the field.
        std::optional<double> ReadField(_In_reads_(4) uint32_t const* words, _In_ Field field, _In_ MessageOptions const& options) noexcept;

        // value is a number, not NaN. It may be a fraction or infinite: section 15.4 applies.
        WriteOutcome WriteField(_Inout_updates_(4) uint32_t* words, _In_ Field field, _In_ double value, _In_ MessageOptions const& options) noexcept;

        std::optional<uint32_t> ReadRaw(_In_reads_(4) uint32_t const* words, _In_ Raw raw) noexcept;

        // value already holds the low 32 bits of the number. It's cut to the field's width.
        WriteOutcome WriteRaw(_Inout_updates_(4) uint32_t* words, _In_ Raw raw, _In_ uint32_t value) noexcept;

        // Section 15.10. The arguments are JavaScript numbers; anything that isn't a whole number
        // in range reads as nothing and writes as false (ignored).
        std::optional<uint32_t> GetBits(_In_reads_(4) uint32_t const* words, _In_ double word, _In_ double high, _In_ double low) noexcept;
        bool SetBits(_Inout_updates_(4) uint32_t* words, _In_ double word, _In_ double high, _In_ double low, _In_ uint32_t value) noexcept;
        std::optional<uint32_t> GetByte(_In_reads_(4) uint32_t const* words, _In_ double n) noexcept;
        bool SetByte(_Inout_updates_(4) uint32_t* words, _In_ double n, _In_ uint32_t value) noexcept;

        // Section 15.7. False, with the words unchanged, when that kind can't be made this way.
        // protocol is empty when the script left it out.
        bool Reset(_Inout_updates_(4) uint32_t* words, _In_ double kind, _In_ std::optional<double> protocol) noexcept;

        // The low 32 bits of a finite number, the way (value >>> 0) works in JavaScript. The
        // caller has already refused NaN and the infinities.
        uint32_t LowBits(_In_ double value) noexcept;

        // True when value is a whole number from low to high.
        bool IsWholeIn(_In_ double value, _In_ double low, _In_ double high) noexcept;

        // For the host's note tracking (section 15.12), whatever the script's own options are.
        struct NoteEvent
        {
            enum class Type : uint8_t
            {
                None,
                NoteOn,
                NoteOff,
                AllNotesOff,
            };

            Type What{ Type::None };
            uint8_t Group{ 0 };
            uint8_t Channel{ 0 };
            uint8_t Note{ 0 };
            Protocol MessageProtocol{ Protocol::None };
        };

        NoteEvent NoteEventOf(_In_reads_(4) uint32_t const* words) noexcept;

        // The note off reset(Kind.NoteOff, protocol) makes, for that group, channel and note.
        void MakeNoteOff(_Out_writes_(4) uint32_t* words, _In_ Protocol protocol, _In_ uint8_t group, _In_ uint8_t channel, _In_ uint8_t note) noexcept;
    }
}
