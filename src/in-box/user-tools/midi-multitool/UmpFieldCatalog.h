// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Every Universal MIDI Packet message, field by field, for the UMP fields page. Plain C++ with
// no WinRT or XAML, so the unit tests compile it unchanged.
//
// Source: M2-104-UM v1.1.2, the UMP Format and MIDI 2.0 Protocol specification. Names are
// resource keys: a field's name is "UmpField" + Key, a message's is "UmpMessage" + NameKey.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace midicalc
{
    // The specification version the table covers. Raise it when the table catches up with a
    // newer one.
    inline constexpr std::wstring_view UmpSpecificationVersion{ L"1.1.2" };

    // What a field is for, which picks its color.
    enum class UmpFieldRole : uint8_t
    {
        Header,     // message type, status, opcode, format
        Address,    // group, channel, note, index, bank: where the message goes or what it changes
        Value,      // the data the message carries
        Option,     // flags and attributes that change how the value is read
        Reserved,   // sent as zero
        Unused,     // "undefined" in the specification: any value, and receivers ignore it
    };

    struct UmpField
    {
        std::wstring_view Key{};
        uint8_t Bits{ 0 };
        UmpFieldRole Role{ UmpFieldRole::Reserved };

        // 1 or more for a field that is one of a numbered set, such as data byte 3. The name's
        // resource has a {0} for it.
        int32_t Number{ 0 };

        // The specification's short form, shown in place of the name when the field is too
        // narrow for it, such as "MT" or "a".
        std::wstring_view Abbreviation{};

        // The value every message of this kind has here, such as the message type.
        std::optional<uint32_t> Fixed{};
    };

    // One message of a layout that several messages share, with its status value as text.
    struct UmpSharedLayoutMessage
    {
        std::wstring_view Status{};
        std::wstring_view NameKey{};
    };

    struct UmpMessageLayout
    {
        uint8_t MessageType{ 0 };
        std::wstring_view NameKey{};
        uint8_t Words{ 1 };

        // From the most significant bit of the first word. Fields can run on from one word into
        // the next; together they fill every bit of every word.
        std::vector<UmpField> Fields{};

        // Messages that share this layout and differ only in their status.
        std::vector<UmpSharedLayoutMessage> SharedBy{};
    };

    // How many 32-bit words a message of this type has.
    uint8_t UmpWordsForMessageType(_In_ uint8_t messageType) noexcept;

    // Every message, grouped and ordered by message type.
    std::vector<UmpMessageLayout> const& UmpMessageLayouts();
}
