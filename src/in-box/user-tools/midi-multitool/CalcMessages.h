// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI messages the Multitool shows under its answers: notes as MIDI 2.0 and MIDI 1.0 UMP
// and as MIDI 1.0 bytes, and text the Scratch Pad reads. Plain C++ with no WinRT or XAML, so the
// unit tests compile it unchanged.
//
// Source: M2-104-UM v1.1.2. MIDI 2.0 Note On and Note Off are message type 0x4, two words, with
// a 16-bit velocity and an attribute (type 3 is Pitch 7.9). MIDI 1.0 channel voice in UMP is
// message type 0x2, one word, carrying the MIDI 1.0 bytes after the group. Velocities go from 7
// to 16 bits with min-center-max scaling (M2-115).

#include <sal.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace midicalc
{
    // How messages are shown and handed to the Scratch Pad. The value is saved, so only add.
    enum class MessageFormat : int32_t
    {
        Midi2 = 0,          // MIDI 2.0 Protocol UMP
        Midi1Ump = 1,       // MIDI 1.0 Protocol UMP
        Midi1Bytes = 2,     // MIDI 1.0 bytes, as a MIDI 1.0 cable carries them
    };

    inline constexpr int32_t MessageFormatCount = 3;

    // Where messages go. Both count from 0; people count them from 1.
    struct MessageAddress
    {
        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };
    };

    // The MIDI 2.0 Note On attribute types.
    inline constexpr uint8_t NoteAttributeNone = 0x00;
    inline constexpr uint8_t NoteAttributePitch79 = 0x03;

    // A 7-bit velocity as MIDI 2.0's 16 bits (M2-115 min-center-max): 64 is 0x8000, 127 is 0xFFFF.
    uint16_t Velocity16(_In_ uint8_t velocity7) noexcept;

    std::array<uint32_t, 2> Midi2NoteOn(
        _In_ MessageAddress address,
        _In_ uint8_t note,
        _In_ uint16_t velocity,
        _In_ uint8_t attributeType = NoteAttributeNone,
        _In_ uint16_t attribute = 0) noexcept;

    std::array<uint32_t, 2> Midi2NoteOff(_In_ MessageAddress address, _In_ uint8_t note, _In_ uint16_t velocity) noexcept;

    uint32_t Midi1UmpNoteOn(_In_ MessageAddress address, _In_ uint8_t note, _In_ uint8_t velocity) noexcept;
    uint32_t Midi1UmpNoteOff(_In_ MessageAddress address, _In_ uint8_t note, _In_ uint8_t velocity) noexcept;

    // The MIDI 1.0 bytes in a MIDI 1.0 channel voice UMP (message type 0x2): two or three
    // bytes, by status. Nothing for any other word.
    std::vector<uint8_t> Midi1BytesOfUmp(_In_ uint32_t word);

    // A message as the Multitool shows it: words for UMP, bytes for MIDI 1.0 bytes. A message
    // with nothing in the chosen format, such as a Set Chord Name as bytes, has neither.
    struct MidiMessage
    {
        std::wstring Label{};
        std::vector<uint32_t> Words{};
        std::vector<uint8_t> Bytes{};

        // Ends what the others start, such as a Note Off. Play sends it after holding the notes.
        bool Release{ false };

        // When Play sends it, in milliseconds after the first; for notes played one after another,
        // such as tab. Without it, Play sends it at once, or after the hold when it's a Release.
        std::optional<uint32_t> AtMilliseconds{};
    };

    // A note going on, then off, in the chosen format. velocity is MIDI 1.0's 1 to 127. A
    // MIDI 2.0 Note On with pitch carries it as a Pitch 7.9 attribute, for a note between keys.
    MidiMessage NoteOnMessage(
        _In_ MessageFormat format,
        _In_ MessageAddress address,
        _In_ uint8_t note,
        _In_ uint8_t velocity,
        _In_ std::optional<uint16_t> pitch79,
        _In_ std::wstring label);

    MidiMessage NoteOffMessage(_In_ MessageFormat format, _In_ MessageAddress address, _In_ uint8_t note, _In_ std::wstring label);

    // "40903C00 C9240000"
    std::wstring FormatWords(_In_ std::span<uint32_t const> words);

    // "90 3C 64"
    std::wstring FormatBytes(_In_ std::span<uint8_t const> bytes);

    // The messages as the Scratch Pad's editor takes them: each label as a # comment, then the
    // words or bytes on their own line. Messages with nothing in the format are left out.
    std::wstring ScratchPadText(_In_ std::span<MidiMessage const> messages, _In_ MessageFormat format);

    // Hex typed or pasted the way the Scratch Pad takes it: values separated by spaces, commas or
    // line breaks, each with or without 0x, and # or // starting a comment that runs to the end
    // of the line. For bytes, a run of digits without spaces is read two at a time ("903C64").
    struct ParsedHex
    {
        std::vector<uint32_t> Values{};

        // the first piece that isn't hex, or is too long; empty when everything was read
        std::wstring BadToken{};

        bool Succeeded() const noexcept { return BadToken.empty(); }
    };

    ParsedHex ParseHexBytes(_In_ std::wstring_view text);
    ParsedHex ParseHexWords(_In_ std::wstring_view text);

    // ---- what comes in ----

    // The incoming messages the Multitool listens for: notes, for naming a chord and tapping a
    // tempo, and MIDI Clock, for measuring one.
    enum class InputKind : int32_t
    {
        NoteOn = 0,
        NoteOff = 1,
        Clock = 2,
        Start = 3,
        Stop = 4,
    };

    struct InputMessage
    {
        InputKind Kind{ InputKind::NoteOn };
        uint8_t Note{ 0 };
    };

    // A UMP's first word read as one of those, in either protocol: a MIDI 1.0 Note On with velocity 0 is a
    // Note Off, as MIDI 1.0 says. Nothing for any other message.
    std::optional<InputMessage> ReadInputMessage(_In_ uint32_t firstWord) noexcept;
}