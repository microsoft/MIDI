// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Property Exchange bodies and headers: the encodings a header can name, JSON as MIDI-CI needs it
// (ASCII, with everything else escaped), and JSON laid out for people to read.
//
// Proposed API: helpers on Windows.Devices.Midi2.CapabilityInquiry.MidiPropertyExchangeResponse
// and the message builder. Plain C++ apart from Windows.Data.Json, no pch.

#include <sal.h>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <winrt/Windows.Data.Json.h>

namespace midiapp::ci
{
    enum class PropertyBodyEncoding : uint8_t
    {
        Ascii,
        Mcoded7,
        ZlibMcoded7,

        // a name the header gave that this doesn't know
        Other,
    };

    // M2-103 6.1.7: each 7 bytes become 8, the high bits first, the first byte's at bit 6.
    std::vector<uint8_t> EncodeMcoded7(_In_ std::span<uint8_t const> data);

    // False when the data can't be Mcoded7 (a top bit set); output has what could be read.
    bool DecodeMcoded7(_In_ std::span<uint8_t const> data, _Out_ std::vector<uint8_t>& output);

    // The encoding a header names in "mutualEncoding". ASCII when it names none.
    PropertyBodyEncoding EncodingFromHeader(_In_opt_ ::winrt::Windows::Data::Json::JsonObject const& header) noexcept;

    struct DecodedPropertyBody
    {
        PropertyBodyEncoding Encoding{ PropertyBodyEncoding::Ascii };

        // false when the encoding couldn't be undone; Bytes then hold what was sent
        bool Decoded{ true };

        std::vector<uint8_t> Bytes{};

        // the bytes as text, when they are text
        std::wstring Text{};

        // the body read as JSON, or null when it isn't JSON
        ::winrt::Windows::Data::Json::IJsonValue Json{ nullptr };
    };

    // Undoes a zlib stream (RFC 1950): its two byte header, the deflate data, and the Adler-32
    // check at the end, which has to match. False for anything damaged or larger than
    // MaximumZlibBodySize.
    inline constexpr size_t MaximumZlibBodySize{ 16 * 1024 * 1024 };
    bool DecodeZlib(_In_ std::span<uint8_t const> data, _Out_ std::vector<uint8_t>& output) noexcept;

    // Undoes the encoding the header names: Mcoded7, or zlib and then Mcoded7.
    DecodedPropertyBody DecodePropertyBody(
        _In_opt_ ::winrt::Windows::Data::Json::JsonObject const& header,
        _In_ std::span<uint8_t const> body) noexcept;

    // JSON as MIDI-CI sends it: plain ASCII, every other character as a \u escape.
    std::vector<uint8_t> ToAsciiJson(_In_ std::wstring_view json);

    // Indented two spaces, one value to a line, keys in the order the device sent them. Works on
    // the text, because Windows.Data.Json doesn't keep key order. Text that isn't JSON comes back
    // laid out as far as it goes.
    std::wstring PrettyJson(_In_ std::wstring_view jsonText);
}
