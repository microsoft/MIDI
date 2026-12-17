// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI-CI catalog: a data file that describes every MIDI-CI message, the fields in each one,
// the names of their values, the Property Exchange resources with a friendly view, and the
// published profiles. MIDI Explorer reads and builds MIDI-CI messages from it, so a new message
// is a change to the file, not to code.
//
// Written the way it would look in the Windows MIDI Services API, so it can move there later.
// Proposed API: Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryCatalog and the
// definition types below. Plain C++ apart from Windows.Data.Json, with no pch and no WIL, so the
// unit tests compile it exactly as it ships. The format is described in
// docs/kb/midi-ci-catalog-format.md.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace midiapp::ci
{
    // The building blocks a field is made of. These are the only part of the format that needs
    // code, so add to them rarely, and only at the end: catalog files name them as text, not
    // numbers, but saved conversations record them.
    enum class FieldType : uint8_t
    {
        UInt7,
        UInt14,             // two bytes, seven bits each, lowest first
        UInt28,             // four bytes, seven bits each, lowest first
        Muid,               // a UInt28 that names a MIDI-CI device
        ManufacturerId,     // three bytes
        ProfileId,          // five bytes
        Bytes,              // a fixed length, a length from another field, or the rest
        Text,               // ASCII
        Json,               // ASCII JSON, such as a Property Exchange header
        PropertyBody,       // a Property Exchange body, in the encoding its header names
        Flags7,             // one byte of named bits
        MessageRef,         // one byte naming a MIDI-CI message by its Sub-ID #2
        List,               // a count from another field, of one building block
        Bitmap,             // a fixed length, seven bits a byte, one bit per value from First up
        UInt21,             // three bytes, seven bits each, lowest first
    };

    // What a field is about, which is how the app colors it.
    enum class FieldKind : uint8_t
    {
        Frame,
        Address,
        Muid,
        Identity,
        Value,
        Json,
        Body,
    };

    enum class FieldDisplay : uint8_t
    {
        Decimal,
        Hex,
        OneBased,

        // the number, then its name: for values such as note numbers, where both matter
        DecimalAndMeaning,
    };

    // How a list of numbers is drawn, besides being listed.
    enum class FieldPlot : uint8_t
    {
        None,

        // A line on a graph, from the first number at the left edge to the last at the right
        // edge, with the numbers spread evenly between. PlotMaximum is the top of the graph.
        Curve,
    };

    // One named value, or a named range of values. Title text may hold {0}: for a range, the
    // value's place in the range counted from 1, unless the set says to use the value itself.
    struct MapEntry
    {
        uint32_t From{ 0 };
        uint32_t To{ 0 };
        bool IsRange{ false };
        std::wstring Title{};
        std::wstring TitleResource{};
        std::wstring Description{};
        std::wstring DescriptionResource{};
    };

    struct ValueSet
    {
        std::wstring Id{};
        bool IsFlags{ false };
        bool RangeShowsValue{ false };
        std::vector<MapEntry> Entries{};
    };

    struct FieldDefinition
    {
        std::wstring Id{};
        std::wstring Title{};
        std::wstring TitleResource{};
        std::wstring Description{};
        std::wstring DescriptionResource{};
        FieldType Type{ FieldType::UInt7 };
        FieldKind Kind{ FieldKind::Value };
        FieldDisplay Display{ FieldDisplay::Decimal };

        // for Bytes and Text: a fixed length, else LengthFrom, else the rest of the message
        uint32_t Length{ 0 };
        std::wstring LengthFrom{};
        std::wstring CountFrom{};

        // when building a message, this field is the length or count of another one
        std::wstring LengthOf{};
        std::wstring CountOf{};

        // the message format version that added the field; 0 for every version
        uint8_t SinceVersion{ 0 };

        // a named value set, or values listed on the field itself
        std::wstring ValueSetId{};
        std::shared_ptr<ValueSet> InlineValues{};

        std::wstring Unit{};
        bool Prominent{ false };

        // JSON text of the default, which may be one of the names the app fills in: $app.muid,
        // $device.muid, $session.nextRequestId
        std::wstring Default{};

        // for List and Bitmap
        std::shared_ptr<FieldDefinition> Item{};

        // for Bitmap: the value bit 0 of the first byte stands for
        uint32_t First{ 0 };

        // for List: as many items as fit, up to the end of the data the list is in, instead of a
        // count from another field
        bool ToEnd{ false };

        // for List of numbers: draw them as a graph as well as in rows. A number of PlotMaximum
        // or more is at the top of the graph.
        FieldPlot Plot{ FieldPlot::None };
        uint32_t PlotMaximum{ 0 };

        // for Bytes: read them with a layout the catalog gives elsewhere. "profileDetails" is the
        // details layout of the profile in this message's profileId field, for the inquiry target
        // in its target field. "profileSpecificData" is the layout that profile gives to its
        // Profile Specific Data.
        std::wstring LayoutFrom{};
    };

    enum class MessageCategory : uint8_t
    {
        Management,
        Profiles,
        PropertyExchange,
        ProcessInquiry,
    };

    // How a reply is matched to the request it answers.
    enum class MatchBy : uint8_t
    {
        None,
        MuidAndMessage,
        MuidAndRequestId,
        MuidMessageAndDeviceId,
        MuidAndOriginalMessage,
    };

    struct MessageDefinition
    {
        std::wstring Id{};
        uint8_t SubId2{ 0 };
        MessageCategory Category{ MessageCategory::Management };
        std::wstring Title{};
        std::wstring TitleResource{};
        std::wstring Description{};
        std::wstring DescriptionResource{};

        // which Device ID values the message may use: "channel", "group", "functionBlock"
        bool AllowsChannel{ false };
        bool AllowsGroup{ false };
        bool AllowsFunctionBlock{ false };

        bool MayBroadcast{ false };

        // offered on the list of requests to send
        bool IsRequest{ false };

        // sent by a device to report a change; listed even when nothing asked for it
        bool IsReport{ false };

        bool ChangesDevice{ false };
        bool Chunked{ false };
        std::wstring Form{};

        // an icon for the request list: a Segoe Fluent Icons code point in hex, such as "E721"
        std::wstring Icon{};

        // ids of the messages this one answers; "*" for any
        std::vector<std::wstring> Answers{};
        MatchBy Match{ MatchBy::None };

        // requests worth offering from a reply, already filled in
        std::vector<std::wstring> FollowUps{};

        std::vector<FieldDefinition> Fields{};

        bool BuiltIn{ false };
    };

    struct ResourceColumn
    {
        std::wstring Path{};
        std::wstring Title{};
        std::wstring TitleResource{};
        std::wstring BytesFrom{};
        std::wstring Default{};
        bool Optional{ false };
    };

    enum class ResourceView : uint8_t
    {
        Properties,
        Table,
    };

    struct ResourceDefinition
    {
        std::wstring Resource{};
        std::wstring Title{};
        std::wstring TitleResource{};
        ResourceView View{ ResourceView::Properties };
        std::wstring SdkType{};
        std::wstring Schema{};
        std::vector<ResourceColumn> Columns{};
        std::vector<std::wstring> Checks{};
        bool BuiltIn{ false };
    };

    // What a reply to Profile Details Inquiry holds for one inquiry target, as its profile's
    // specification lays it out.
    struct ProfileDetailLayout
    {
        uint8_t Target{ 0 };
        std::wstring Title{};
        std::wstring TitleResource{};
        std::vector<FieldDefinition> Fields{};
    };

    // A request worth offering for one profile, already filled in: one of the catalog's messages,
    // with the values the profile's specification gives it.
    struct ProfileRequest
    {
        std::wstring Id{};

        // the id of the message this sends
        std::wstring Message{};

        std::wstring Title{};
        std::wstring TitleResource{};
        std::wstring Description{};
        std::wstring DescriptionResource{};

        // a Segoe Fluent Icons code point in hex, such as "E8FD"
        std::wstring Icon{};

        // the Device ID to send to, such as 0 for channel 1; unset leaves it to the form
        std::optional<uint8_t> DeviceId{};

        // the text of each value by field id, in the forms a field's default may take, plus a
        // byte list such as "7E 20 00 01 01" for a profile id
        std::map<std::wstring, std::wstring> Values{};
    };

    struct ProfileDefinition
    {
        uint8_t Bank{ 0 };
        uint8_t Number{ 0 };
        std::wstring Title{};
        std::wstring TitleResource{};
        std::wstring Spec{};
        std::vector<ProfileDetailLayout> Details{};

        // what the profile puts in the data of a Profile Specific Data message
        std::vector<FieldDefinition> SpecificData{};

        std::vector<ProfileRequest> Requests{};
        bool BuiltIn{ false };

        ProfileDetailLayout const* FindDetails(_In_ uint8_t target) const noexcept
        {
            for (auto const& details : Details)
            {
                if (details.Target == target)
                {
                    return &details;
                }
            }

            return nullptr;
        }
    };

    enum class CatalogProblemKind : uint8_t
    {
        NotJson,
        WrongFormatVersion,
        UnknownKey,
        MissingKey,
        BadValue,
        UnknownType,
        UnknownValueSet,
        UnknownFieldReference,
        DuplicateOfBuiltIn,
        ReadFailed,
    };

    // Problems are reported as data so the app can put them in words its own resources hold.
    struct CatalogProblem
    {
        CatalogProblemKind Kind{ CatalogProblemKind::BadValue };
        std::wstring Source{};

        // where in the file: a key path such as messages[3].fields[2].type
        std::wstring Path{};

        // the line the key is first seen on, or 0 when it can't be found
        uint32_t Line{ 0 };

        // the offending key or value
        std::wstring Detail{};
    };

    class MidiCapabilityInquiryCatalog
    {
    public:
        // Reads one catalog file. The built-in catalog is read first and supplies the header every
        // message shares; an extra file adds to it and never replaces a built-in entry. Problems
        // are kept rather than stopping the load: what could be read is added. False only when
        // nothing could be read at all.
        bool Load(
            _In_ std::wstring_view jsonText,
            _In_ std::wstring_view sourceName,
            _In_ bool builtIn) noexcept;

        MessageDefinition const* FindMessage(_In_ uint8_t subId2) const noexcept;
        MessageDefinition const* FindMessage(_In_ std::wstring_view id) const noexcept;
        ValueSet const* FindValueSet(_In_ std::wstring_view id) const noexcept;
        ResourceDefinition const* FindResource(_In_ std::wstring_view resource) const noexcept;
        ProfileDefinition const* FindProfile(_In_ uint8_t bank, _In_ uint8_t number) const noexcept;

        // The fields every MIDI-CI message starts with, from the built-in catalog.
        std::vector<FieldDefinition> const& Header() const noexcept { return m_header; }

        std::vector<MessageDefinition> const& Messages() const noexcept { return m_messages; }
        std::vector<ResourceDefinition> const& Resources() const noexcept { return m_resources; }
        std::vector<ProfileDefinition> const& Profiles() const noexcept { return m_profiles; }
        std::vector<CatalogProblem> const& Problems() const noexcept { return m_problems; }

        std::wstring const& BuiltInVersion() const noexcept { return m_builtInVersion; }
        std::wstring const& Describes() const noexcept { return m_describes; }

        // The value set a field uses, named or its own. Null when it has none.
        ValueSet const* ValuesFor(_In_ FieldDefinition const& field) const noexcept;

        // The text for a title: the app's own resource when it has one, so the built-in catalog
        // is translated with the app, else the catalog's own words.
        using ResourceLookup = std::function<std::wstring(std::wstring_view key)>;
        void SetResourceLookup(_In_ ResourceLookup lookup) noexcept { m_lookup = std::move(lookup); }
        std::wstring Title(_In_ std::wstring_view title, _In_ std::wstring_view titleResource) const noexcept;

        // Messages that answer this one, for the list of what to expect back.
        std::vector<MessageDefinition const*> RepliesTo(_In_ MessageDefinition const& request) const noexcept;

    private:
        std::vector<FieldDefinition> m_header{};
        std::vector<MessageDefinition> m_messages{};
        std::map<std::wstring, ValueSet, std::less<>> m_valueSets{};
        std::vector<ResourceDefinition> m_resources{};
        std::vector<ProfileDefinition> m_profiles{};
        std::vector<CatalogProblem> m_problems{};
        std::wstring m_builtInVersion{};
        std::wstring m_describes{};
        ResourceLookup m_lookup{};
    };

    // Reads "0x7E", "126" or a JSON number into a value. False for anything else.
    bool ParseCatalogNumber(_In_ std::wstring_view text, _Out_ uint32_t& value) noexcept;

    // The catalog name of a building block, and the reverse. Unknown names give false.
    bool FieldTypeFromName(_In_ std::wstring_view name, _Out_ FieldType& type) noexcept;
    std::wstring_view FieldTypeName(_In_ FieldType type) noexcept;
}
