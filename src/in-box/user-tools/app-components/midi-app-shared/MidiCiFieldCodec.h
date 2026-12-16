// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Reads a MIDI-CI message into labeled fields, each with where its bytes are, and builds one from
// field values. Everything it knows comes from the catalog.
//
// Proposed API: Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryMessageLayout
// (Decode) and MidiCapabilityInquiryMessageEncoder (Encode). MidiCapabilityInquiryMessage in the
// API gives values but not positions, and has no fields for Process Inquiry or the reply to
// Discovery; this covers both. Plain C++ with no pch, so the unit tests compile it as it ships.

#include <sal.h>

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "MidiCiCatalog.h"

namespace midiapp::ci
{
    inline constexpr uint8_t UniversalNonRealTime{ 0x7E };
    inline constexpr uint8_t SubId1CapabilityInquiry{ 0x0D };
    inline constexpr uint8_t DeviceIdGroup{ 0x7E };
    inline constexpr uint8_t DeviceIdFunctionBlock{ 0x7F };
    inline constexpr uint32_t BroadcastMuid{ 0x0FFFFFFF };
    inline constexpr size_t CommonHeaderByteCount{ 13 };

    enum class DecodeProblemKind : uint8_t
    {
        TooShort,
        NotUniversalSysEx,
        NotCapabilityInquiry,
        UnknownMessage,
        FieldPastEnd,
        LengthPastEnd,
        ExtraBytes,
        NotSevenBit,
        NotJson,
        NewerVersion,
    };

    struct DecodeProblem
    {
        DecodeProblemKind Kind{ DecodeProblemKind::TooShort };
        std::wstring FieldId{};
        uint32_t Offset{ 0 };
        uint32_t Expected{ 0 };
        uint32_t Actual{ 0 };
    };

    struct DecodedField
    {
        FieldDefinition const* Definition{ nullptr };

        // into the message payload, which starts at the 7E and leaves out F0 and F7
        uint32_t Offset{ 0 };
        uint32_t Length{ 0 };

        // false when the field arrived in a later message format than this message uses
        bool Present{ true };

        // the message stopped part way through this field
        bool Truncated{ false };

        bool HasNumber{ false };
        uint64_t Number{ 0 };

        // ASCII text, for Text, Json and a PropertyBody sent as text
        std::wstring Text{};

        std::vector<DecodedField> Items{};

        std::wstring const& Id() const noexcept;
    };

    struct DecodedMessage
    {
        // the payload as it arrived, without F0 and F7
        std::vector<uint8_t> Payload{};

        bool IsCapabilityInquiry{ false };
        uint8_t DeviceId{ 0 };
        uint8_t SubId2{ 0 };
        uint8_t Version{ 0 };
        uint32_t SourceMuid{ 0 };
        uint32_t DestinationMuid{ 0 };

        // null for a message the catalog doesn't describe
        MessageDefinition const* Definition{ nullptr };

        std::vector<DecodedField> Header{};
        std::vector<DecodedField> Fields{};

        // Bytes no field describes: everything after the header for an unknown message, or
        // anything after the last field. Empty when there are none.
        uint32_t UndescribedOffset{ 0 };
        uint32_t UndescribedLength{ 0 };

        std::vector<DecodeProblem> Problems{};

        DecodedField const* Find(_In_ std::wstring_view id) const noexcept;
        std::optional<uint64_t> Number(_In_ std::wstring_view id) const noexcept;
        std::span<uint8_t const> BytesOf(_In_ DecodedField const& field) const noexcept;
    };

    // Payload without F0 and F7. Never throws; a message that can't be read is returned with its
    // problems and whatever could be read.
    DecodedMessage DecodeCapabilityInquiryMessage(
        _In_ MidiCapabilityInquiryCatalog const& catalog,
        _In_ std::span<uint8_t const> payload) noexcept;

    // How a value reads. Value is the number or bytes as shown; Meaning is the name from the
    // catalog, when it has one; RangeMeaning is what the range the value is in means, for codes
    // like NAK status where both matter. Units are left to the app, which has the words for them.
    struct FieldValueText
    {
        std::wstring Value{};
        std::wstring Meaning{};
        std::wstring RangeMeaning{};
    };

    FieldValueText DescribeFieldValue(
        _In_ MidiCapabilityInquiryCatalog const& catalog,
        _In_ DecodedMessage const& message,
        _In_ DecodedField const& field) noexcept;

    // "74 3C 48 2E"
    std::wstring HexBytes(_In_ std::span<uint8_t const> bytes) noexcept;

    // "0x05D21E74"
    std::wstring MuidText(_In_ uint32_t muid) noexcept;

    // One place on a graph, as fractions of its width and height: 0 is the left or the bottom,
    // 1 is the right or the top.
    struct PlotSample
    {
        double In{ 0.0 };
        double Out{ 0.0 };
    };

    // The numbers of a list the catalog says to draw as a curve, in order, with the first at the
    // left edge, the last at the right edge and the others spread evenly between. A number past
    // the field's PlotMaximum is drawn at the top. Empty when the field isn't drawn or holds fewer
    // than two numbers.
    std::vector<PlotSample> PlotSamplesOf(_In_ DecodedField const& list) noexcept;

    // ---------------------------------------------------------------------------------- building

    // A value for one field: a number, or bytes (for Bytes, Text, Json, PropertyBody, profile and
    // manufacturer IDs), or items for a List.
    struct FieldValue
    {
        std::optional<uint64_t> Number{};
        std::optional<std::vector<uint8_t>> Bytes{};
        std::vector<FieldValue> Items{};
        bool IsList{ false };
    };

    using FieldValues = std::map<std::wstring, FieldValue, std::less<>>;

    struct EncodeHeader
    {
        uint8_t DeviceId{ DeviceIdFunctionBlock };
        uint8_t Version{ 0x02 };
        uint32_t SourceMuid{ 0 };
        uint32_t DestinationMuid{ BroadcastMuid };
    };

    enum class EncodeProblemKind : uint8_t
    {
        MissingValue,
        ValueTooLarge,
        WrongLength,
        NotSevenBit,
        DeviceIdNotAllowed,
    };

    struct EncodeProblem
    {
        EncodeProblemKind Kind{ EncodeProblemKind::MissingValue };
        std::wstring FieldId{};
    };

    // Builds the payload, without F0 and F7. Fields added after header.Version are left out.
    // Lengths and counts that other fields hold are filled in. A missing value takes the field's
    // default when that's a number, else it's a problem and the field is written as zero. False
    // when there are problems; the payload is built either way so it can be shown.
    bool EncodeCapabilityInquiryMessage(
        _In_ MidiCapabilityInquiryCatalog const& catalog,
        _In_ MessageDefinition const& message,
        _In_ EncodeHeader const& header,
        _In_ FieldValues const& values,
        _Out_ std::vector<uint8_t>& payload,
        _Out_ std::vector<EncodeProblem>& problems) noexcept;

    // 7 bit helpers, lowest group first, as MIDI-CI sends them
    uint32_t ReadSevenBitValue(_In_ std::span<uint8_t const> bytes) noexcept;
    void AppendSevenBitValue(_Inout_ std::vector<uint8_t>& bytes, _In_ uint64_t value, _In_ size_t byteCount);
}
