// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <format>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Json.h>

#include "MidiCiFieldCodec.h"
#include "MidiAppJson.h"

namespace midiapp::ci
{
    namespace
    {
        // the most bytes a message is decoded to; MIDI-CI chunks are far smaller than this
        constexpr size_t MaximumPayloadBytes{ 1024 * 1024 };

        uint32_t FixedSize(FieldType type) noexcept
        {
            switch (type)
            {
            case FieldType::UInt7:
            case FieldType::Flags7:
            case FieldType::MessageRef:
                return 1;
            case FieldType::UInt14:
                return 2;
            case FieldType::UInt21:
                return 3;
            case FieldType::UInt28:
            case FieldType::Muid:
                return 4;
            case FieldType::ManufacturerId:
                return 3;
            case FieldType::ProfileId:
                return 5;
            default:
                return 0;
            }
        }

        bool IsNumber(FieldType type) noexcept
        {
            switch (type)
            {
            case FieldType::UInt7:
            case FieldType::UInt14:
            case FieldType::UInt21:
            case FieldType::UInt28:
            case FieldType::Muid:
            case FieldType::Flags7:
            case FieldType::MessageRef:
                return true;
            default:
                return false;
            }
        }

        uint64_t MaximumFor(FieldType type) noexcept
        {
            switch (type)
            {
            case FieldType::UInt14:
                return 0x3FFF;
            case FieldType::UInt21:
                return 0x1FFFFF;
            case FieldType::UInt28:
            case FieldType::Muid:
                return 0x0FFFFFFF;
            default:
                return 0x7F;
            }
        }

        std::wstring AsciiText(std::span<uint8_t const> bytes)
        {
            std::wstring text{};
            text.reserve(bytes.size());

            for (auto const b : bytes)
            {
                text.push_back(b < 0x80 ? static_cast<wchar_t>(b) : L'\uFFFD');
            }

            return text;
        }

        using NumberMap = std::map<std::wstring, uint64_t, std::less<>>;

        void Problem(DecodedMessage& message, DecodeProblemKind kind, std::wstring const& fieldId, uint32_t offset, uint32_t expected = 0, uint32_t actual = 0)
        {
            DecodeProblem problem{};
            problem.Kind = kind;
            problem.FieldId = fieldId;
            problem.Offset = offset;
            problem.Expected = expected;
            problem.Actual = actual;
            message.Problems.push_back(std::move(problem));
        }

        // Reads one field at offset, reading nothing at or past end. Returns the field; offset moves
        // past what it read.
        DecodedField DecodeOne(
            DecodedMessage& message,
            FieldDefinition const& definition,
            uint32_t& offset,
            uint8_t version,
            NumberMap const& numbers,
            bool versionKnown,
            uint32_t end)
        {
            DecodedField field{};
            field.Definition = &definition;
            field.Offset = offset;

            if (versionKnown && definition.SinceVersion > version)
            {
                field.Present = false;
                return field;
            }

            auto const size = std::min(end, static_cast<uint32_t>(message.Payload.size()));
            auto const available = offset <= size ? size - offset : 0;

            uint64_t wanted{ FixedSize(definition.Type) };
            bool lengthFromField{ false };

            if (definition.Type == FieldType::List)
            {
                if (!definition.Item)
                {
                    return field;
                }

                auto const itemSize = FixedSize(definition.Item->Type);
                uint64_t count{ 0 };

                if (definition.ToEnd)
                {
                    // whole items only; what is left after the last one stays undescribed
                    count = itemSize == 0 ? 0 : available / itemSize;
                }
                else if (auto const found = numbers.find(definition.CountFrom); found != numbers.end())
                {
                    count = found->second;
                }

                for (uint64_t i = 0; i < count; i++)
                {
                    if (itemSize == 0 || offset + itemSize > size)
                    {
                        field.Truncated = true;
                        Problem(message, DecodeProblemKind::LengthPastEnd, definition.Id, offset,
                            static_cast<uint32_t>(std::min<uint64_t>(count * itemSize, 0xFFFFFFFF)), available);
                        break;
                    }

                    field.Items.push_back(DecodeOne(message, *definition.Item, offset, version, numbers, versionKnown, end));
                }

                field.Length = offset - field.Offset;
                field.HasNumber = true;
                field.Number = field.Items.size();
                return field;
            }

            if (wanted == 0)
            {
                if (definition.Length > 0)
                {
                    wanted = definition.Length;
                }
                else if (!definition.LengthFrom.empty())
                {
                    lengthFromField = true;

                    if (auto const found = numbers.find(definition.LengthFrom); found != numbers.end())
                    {
                        wanted = found->second;
                    }
                }
                else
                {
                    wanted = available;
                }
            }

            auto length = static_cast<uint32_t>(std::min<uint64_t>(wanted, available));

            if (wanted > available)
            {
                field.Truncated = true;
                Problem(message, lengthFromField ? DecodeProblemKind::LengthPastEnd : DecodeProblemKind::FieldPastEnd,
                    definition.Id, offset, static_cast<uint32_t>(std::min<uint64_t>(wanted, 0xFFFFFFFF)), available);
            }

            field.Length = length;
            offset += length;

            auto const bytes = std::span<uint8_t const>{ message.Payload }.subspan(field.Offset, length);

            if (std::any_of(bytes.begin(), bytes.end(), [](uint8_t b) { return b >= 0x80; }))
            {
                Problem(message, DecodeProblemKind::NotSevenBit, definition.Id, field.Offset);
            }

            if (IsNumber(definition.Type) && !field.Truncated)
            {
                field.HasNumber = true;
                field.Number = ReadSevenBitValue(bytes);
            }

            if (definition.Type == FieldType::Text || definition.Type == FieldType::Json || definition.Type == FieldType::PropertyBody)
            {
                field.Text = AsciiText(bytes);
            }

            if (definition.Type == FieldType::Json && !field.Truncated && length > 0)
            {
                ::winrt::Windows::Data::Json::JsonValue parsed{ nullptr };

                if (!midiapp::TryParseJsonValue(field.Text, parsed))
                {
                    Problem(message, DecodeProblemKind::NotJson, definition.Id, field.Offset);
                }
            }

            // one item for each bit that is set, lowest first, so each value can be named
            if (definition.Type == FieldType::Bitmap && definition.Item)
            {
                for (uint32_t i = 0; i < length; i++)
                {
                    for (uint32_t bit = 0; bit < 7; bit++)
                    {
                        if ((bytes[i] & (1u << bit)) == 0)
                        {
                            continue;
                        }

                        DecodedField item{};
                        item.Definition = definition.Item.get();
                        item.Offset = field.Offset + i;
                        item.Length = 1;
                        item.HasNumber = true;
                        item.Number = static_cast<uint64_t>(definition.First) + i * 7 + bit;
                        field.Items.push_back(std::move(item));
                    }
                }

                field.HasNumber = true;
                field.Number = field.Items.size();
            }

            return field;
        }

        void DecodeList(
            DecodedMessage& message,
            std::vector<FieldDefinition> const& definitions,
            std::vector<DecodedField>& fields,
            uint32_t& offset,
            uint8_t version,
            bool versionKnown,
            uint32_t end)
        {
            NumberMap numbers{};

            for (auto const& definition : definitions)
            {
                auto field = DecodeOne(message, definition, offset, version, numbers, versionKnown, end);

                if (field.HasNumber)
                {
                    numbers[definition.Id] = field.Number;
                }

                fields.push_back(std::move(field));
            }
        }

        std::wstring EntryTitle(MidiCapabilityInquiryCatalog const& catalog, ValueSet const& set, MapEntry const& entry, uint64_t value)
        {
            auto title = catalog.Title(entry.Title, entry.TitleResource);

            if (entry.IsRange)
            {
                auto const shown = set.RangeShowsValue ? value : value - entry.From + 1;
                auto const at = title.find(L"{0}");

                if (at != std::wstring::npos)
                {
                    title.replace(at, 3, std::to_wstring(shown));
                }
            }

            return title;
        }

        std::wstring NumberText(FieldDefinition const& definition, uint64_t value)
        {
            switch (definition.Display)
            {
            case FieldDisplay::Hex:
                return definition.Type == FieldType::UInt14 || definition.Type == FieldType::UInt21 ? std::format(L"0x{:04X}", value) : std::format(L"0x{:02X}", value);
            case FieldDisplay::OneBased:
                return std::to_wstring(value + 1);
            default:
                return std::to_wstring(value);
            }
        }

        bool AllSevenBit(std::vector<uint8_t> const& bytes) noexcept
        {
            return std::all_of(bytes.begin(), bytes.end(), [](uint8_t b) { return b < 0x80; });
        }
    }

    std::wstring const& DecodedField::Id() const noexcept
    {
        static std::wstring const empty{};
        return Definition == nullptr ? empty : Definition->Id;
    }

    _Use_decl_annotations_
    uint32_t ReadSevenBitValue(std::span<uint8_t const> bytes) noexcept
    {
        uint32_t value{ 0 };

        for (size_t i = 0; i < bytes.size() && i < 4; i++)
        {
            value |= static_cast<uint32_t>(bytes[i] & 0x7F) << (7 * i);
        }

        return value;
    }

    _Use_decl_annotations_
    void AppendSevenBitValue(std::vector<uint8_t>& bytes, uint64_t value, size_t byteCount)
    {
        for (size_t i = 0; i < byteCount; i++)
        {
            bytes.push_back(static_cast<uint8_t>((value >> (7 * i)) & 0x7F));
        }
    }

    _Use_decl_annotations_
    DecodedField const* DecodedMessage::Find(std::wstring_view id) const noexcept
    {
        for (auto const* list : { &Header, &Fields })
        {
            for (auto const& field : *list)
            {
                if (field.Id() == id)
                {
                    return &field;
                }
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::optional<uint64_t> DecodedMessage::Number(std::wstring_view id) const noexcept
    {
        auto const field = Find(id);

        if (field == nullptr || !field->Present || !field->HasNumber)
        {
            return std::nullopt;
        }

        return field->Number;
    }

    _Use_decl_annotations_
    std::span<uint8_t const> DecodedMessage::BytesOf(DecodedField const& field) const noexcept
    {
        if (field.Offset > Payload.size())
        {
            return {};
        }

        return std::span<uint8_t const>{ Payload }.subspan(field.Offset, std::min<size_t>(field.Length, Payload.size() - field.Offset));
    }

    _Use_decl_annotations_
    DecodedMessage DecodeCapabilityInquiryMessage(MidiCapabilityInquiryCatalog const& catalog, std::span<uint8_t const> payload) noexcept
    {
        DecodedMessage message{};

        try
        {
            if (payload.size() > MaximumPayloadBytes)
            {
                payload = payload.first(MaximumPayloadBytes);
            }

            message.Payload.assign(payload.begin(), payload.end());

            if (payload.size() < 3 || payload[0] != UniversalNonRealTime)
            {
                Problem(message, payload.size() < 3 ? DecodeProblemKind::TooShort : DecodeProblemKind::NotUniversalSysEx, L"", 0);
                return message;
            }

            if (payload[2] != SubId1CapabilityInquiry)
            {
                Problem(message, DecodeProblemKind::NotCapabilityInquiry, L"", 2);
                return message;
            }

            message.IsCapabilityInquiry = true;

            uint32_t offset{ 0 };
            auto const payloadEnd = static_cast<uint32_t>(message.Payload.size());
            DecodeList(message, catalog.Header(), message.Header, offset, 0, false, payloadEnd);

            message.DeviceId = static_cast<uint8_t>(message.Number(L"deviceId").value_or(0));
            message.SubId2 = static_cast<uint8_t>(message.Number(L"subId2").value_or(0));
            message.Version = static_cast<uint8_t>(message.Number(L"version").value_or(0));
            message.SourceMuid = static_cast<uint32_t>(message.Number(L"sourceMuid").value_or(0));
            message.DestinationMuid = static_cast<uint32_t>(message.Number(L"destinationMuid").value_or(0));

            if (payload.size() < CommonHeaderByteCount)
            {
                // the header field that ran out has already said so
                return message;
            }

            message.Definition = catalog.FindMessage(message.SubId2);

            if (message.Definition == nullptr)
            {
                Problem(message, DecodeProblemKind::UnknownMessage, L"", 3);
                message.UndescribedOffset = offset;
                message.UndescribedLength = static_cast<uint32_t>(payload.size()) - offset;
                return message;
            }

            DecodeList(message, message.Definition->Fields, message.Fields, offset, message.Version, true, payloadEnd);

            // Bytes whose layout depends on what else the message says: the reply to a profile
            // details inquiry and profile specific data, which the profile's specification lays out
            for (auto& field : message.Fields)
            {
                if (field.Definition == nullptr || field.Definition->LayoutFrom.empty() || !field.Present || field.Truncated)
                {
                    continue;
                }

                auto const* profileField = message.Find(L"profileId");

                if (profileField == nullptr)
                {
                    continue;
                }

                auto const id = message.BytesOf(*profileField);

                if (id.size() != 5 || id[0] != UniversalNonRealTime)
                {
                    continue;
                }

                auto const* profile = catalog.FindProfile(id[1], id[2]);
                std::vector<FieldDefinition> const* layout{ nullptr };

                if (profile != nullptr && field.Definition->LayoutFrom == L"profileDetails")
                {
                    auto const target = message.Number(L"target");
                    auto const* details = target.has_value() ? profile->FindDetails(static_cast<uint8_t>(*target)) : nullptr;
                    layout = details == nullptr ? nullptr : &details->Fields;
                }
                else if (profile != nullptr && field.Definition->LayoutFrom == L"profileSpecificData" && !profile->SpecificData.empty())
                {
                    layout = &profile->SpecificData;
                }

                if (layout == nullptr)
                {
                    continue;
                }

                auto const innerEnd = field.Offset + field.Length;
                uint32_t inner{ field.Offset };
                DecodeList(message, *layout, field.Items, inner, message.Version, true, innerEnd);

                if (inner < innerEnd)
                {
                    Problem(message, DecodeProblemKind::ExtraBytes, field.Id(), inner, 0, innerEnd - inner);
                }
            }

            uint8_t newest{ 0 };

            for (auto const& field : message.Definition->Fields)
            {
                newest = std::max(newest, field.SinceVersion);
            }

            if (message.Version > std::max<uint8_t>(newest, 2))
            {
                Problem(message, DecodeProblemKind::NewerVersion, L"version", 4);
            }

            if (offset < payload.size())
            {
                message.UndescribedOffset = offset;
                message.UndescribedLength = static_cast<uint32_t>(payload.size()) - offset;
                Problem(message, DecodeProblemKind::ExtraBytes, L"", offset, 0, message.UndescribedLength);
            }
        }
        catch (...)
        {
        }

        return message;
    }

    _Use_decl_annotations_
    std::wstring HexBytes(std::span<uint8_t const> bytes) noexcept
    {
        try
        {
            std::wstring text{};
            text.reserve(bytes.size() * 3);

            for (size_t i = 0; i < bytes.size(); i++)
            {
                if (i > 0)
                {
                    text.push_back(L' ');
                }

                text += std::format(L"{:02X}", bytes[i]);
            }

            return text;
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    std::wstring MuidText(uint32_t muid) noexcept
    {
        try
        {
            return std::format(L"0x{:08X}", muid);
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    std::vector<PlotSample> PlotSamplesOf(DecodedField const& list) noexcept
    {
        std::vector<PlotSample> samples{};

        try
        {
            if (list.Definition == nullptr || list.Definition->Plot != FieldPlot::Curve || list.Definition->PlotMaximum == 0 || !list.Present)
            {
                return samples;
            }

            std::vector<uint64_t> numbers{};
            numbers.reserve(list.Items.size());

            for (auto const& item : list.Items)
            {
                if (item.HasNumber)
                {
                    numbers.push_back(item.Number);
                }
            }

            // one point is a dot, not a line
            if (numbers.size() < 2)
            {
                return samples;
            }

            auto const maximum = static_cast<double>(list.Definition->PlotMaximum);
            samples.reserve(numbers.size());

            for (size_t i = 0; i < numbers.size(); i++)
            {
                samples.push_back(PlotSample{
                    static_cast<double>(i) / static_cast<double>(numbers.size() - 1),
                    (std::min)(static_cast<double>(numbers[i]) / maximum, 1.0) });
            }
        }
        catch (...)
        {
            samples.clear();
        }

        return samples;
    }

    _Use_decl_annotations_
    FieldValueText DescribeFieldValue(MidiCapabilityInquiryCatalog const& catalog, DecodedMessage const& message, DecodedField const& field) noexcept
    {
        FieldValueText text{};

        try
        {
            if (field.Definition == nullptr || !field.Present)
            {
                return text;
            }

            auto const& definition = *field.Definition;
            auto const bytes = message.BytesOf(field);

            switch (definition.Type)
            {
            case FieldType::Muid:
                text.Value = field.HasNumber ? MuidText(static_cast<uint32_t>(field.Number)) : HexBytes(bytes);
                break;

            case FieldType::MessageRef:
                if (field.HasNumber)
                {
                    text.Value = std::format(L"0x{:02X}", field.Number);

                    if (auto const referenced = catalog.FindMessage(static_cast<uint8_t>(field.Number)); referenced != nullptr)
                    {
                        text.Meaning = catalog.Title(referenced->Title, referenced->TitleResource);
                    }
                }
                break;

            case FieldType::ProfileId:
                text.Value = HexBytes(bytes);

                if (bytes.size() == 5 && bytes[0] == UniversalNonRealTime)
                {
                    if (auto const profile = catalog.FindProfile(bytes[1], bytes[2]); profile != nullptr)
                    {
                        text.Meaning = catalog.Title(profile->Title, profile->TitleResource);
                    }
                }
                break;

            case FieldType::ManufacturerId:
            case FieldType::Bytes:
                text.Value = HexBytes(bytes);
                break;

            case FieldType::Text:
            case FieldType::Json:
            case FieldType::PropertyBody:
                text.Value = field.Text;
                break;

            case FieldType::List:
            case FieldType::Bitmap:
                text.Value = std::to_wstring(field.Items.size());
                break;

            default:
                if (!field.HasNumber)
                {
                    text.Value = HexBytes(bytes);
                    break;
                }

                text.Value = NumberText(definition, field.Number);

                if (auto const set = catalog.ValuesFor(definition); set != nullptr)
                {
                    if (set->IsFlags || definition.Type == FieldType::Flags7)
                    {
                        uint64_t named{ 0 };

                        for (auto const& entry : set->Entries)
                        {
                            if (!entry.IsRange && entry.From != 0 && (field.Number & entry.From) == entry.From)
                            {
                                if (!text.Meaning.empty())
                                {
                                    text.Meaning += L", ";
                                }

                                text.Meaning += EntryTitle(catalog, *set, entry, field.Number);
                                named |= entry.From;
                            }
                        }

                        if ((field.Number & ~named) != 0)
                        {
                            if (!text.Meaning.empty())
                            {
                                text.Meaning += L", ";
                            }

                            text.Meaning += std::format(L"0x{:02X}", field.Number & ~named);
                        }

                        if (definition.Display == FieldDisplay::Decimal)
                        {
                            text.Value = std::format(L"0x{:02X}", field.Number);
                        }
                    }
                    else
                    {
                        // an exact value first, then the first range it falls in
                        for (auto const& entry : set->Entries)
                        {
                            if (!entry.IsRange && entry.From == field.Number)
                            {
                                text.Meaning = EntryTitle(catalog, *set, entry, field.Number);
                                break;
                            }
                        }

                        for (auto const& entry : set->Entries)
                        {
                            if (entry.IsRange && field.Number >= entry.From && field.Number <= entry.To)
                            {
                                auto rangeTitle = EntryTitle(catalog, *set, entry, field.Number);

                                if (text.Meaning.empty())
                                {
                                    text.Meaning = std::move(rangeTitle);
                                }
                                else
                                {
                                    text.RangeMeaning = std::move(rangeTitle);
                                }

                                break;
                            }
                        }
                    }
                }
                break;
            }
        }
        catch (...)
        {
        }

        return text;
    }

    _Use_decl_annotations_
    bool EncodeCapabilityInquiryMessage(
        MidiCapabilityInquiryCatalog const& catalog,
        MessageDefinition const& message,
        EncodeHeader const& header,
        FieldValues const& values,
        std::vector<uint8_t>& payload,
        std::vector<EncodeProblem>& problems) noexcept
    {
        payload.clear();
        problems.clear();

        try
        {
            auto problem = [&](EncodeProblemKind kind, std::wstring const& id)
            {
                problems.push_back(EncodeProblem{ kind, id });
            };

            auto const deviceId = header.DeviceId & 0x7F;
            bool const allowed =
                (deviceId <= 0x0F && message.AllowsChannel) ||
                (deviceId == DeviceIdGroup && message.AllowsGroup) ||
                (deviceId == DeviceIdFunctionBlock && message.AllowsFunctionBlock);

            if (!allowed)
            {
                problem(EncodeProblemKind::DeviceIdNotAllowed, L"deviceId");
            }

            payload.push_back(UniversalNonRealTime);
            payload.push_back(static_cast<uint8_t>(deviceId));
            payload.push_back(SubId1CapabilityInquiry);
            payload.push_back(message.SubId2 & 0x7F);
            payload.push_back(header.Version & 0x7F);
            AppendSevenBitValue(payload, header.SourceMuid & 0x0FFFFFFF, 4);
            AppendSevenBitValue(payload, header.DestinationMuid & 0x0FFFFFFF, 4);

            auto findValue = [&](std::wstring const& id) -> FieldValue const*
            {
                auto const found = values.find(id);
                return found == values.end() ? nullptr : &found->second;
            };

            auto writeValue = [&](FieldDefinition const& field, FieldValue const* value)
            {
                if (IsNumber(field.Type))
                {
                    std::optional<uint64_t> number{};

                    if (value != nullptr && value->Number.has_value())
                    {
                        number = value->Number;
                    }
                    else
                    {
                        uint32_t parsed{ 0 };

                        if (ParseCatalogNumber(field.Default, parsed))
                        {
                            number = parsed;
                        }
                    }

                    if (!number.has_value())
                    {
                        problem(EncodeProblemKind::MissingValue, field.Id);
                        number = 0;
                    }

                    if (*number > MaximumFor(field.Type))
                    {
                        problem(EncodeProblemKind::ValueTooLarge, field.Id);
                    }

                    AppendSevenBitValue(payload, *number, FixedSize(field.Type));
                    return;
                }

                std::vector<uint8_t> const empty{};
                auto const& bytes = (value != nullptr && value->Bytes.has_value()) ? *value->Bytes : empty;

                if (value == nullptr || !value->Bytes.has_value())
                {
                    // an empty body or header is a value; a missing fixed-size one is not
                    if (FixedSize(field.Type) > 0 || field.Length > 0)
                    {
                        problem(EncodeProblemKind::MissingValue, field.Id);
                    }
                }

                auto const wanted = FixedSize(field.Type) > 0 ? FixedSize(field.Type) : field.Length;

                if (wanted > 0 && bytes.size() != wanted)
                {
                    if (value != nullptr && value->Bytes.has_value())
                    {
                        problem(EncodeProblemKind::WrongLength, field.Id);
                    }

                    for (size_t i = 0; i < wanted; i++)
                    {
                        payload.push_back(i < bytes.size() ? bytes[i] : static_cast<uint8_t>(0));
                    }
                }
                else
                {
                    payload.insert(payload.end(), bytes.begin(), bytes.end());
                }

                if (!AllSevenBit(bytes))
                {
                    problem(EncodeProblemKind::NotSevenBit, field.Id);
                }
            };

            for (auto const& field : message.Fields)
            {
                if (field.SinceVersion > header.Version)
                {
                    continue;
                }

                // lengths and counts are worked out from the field they describe
                if (!field.LengthOf.empty() || !field.CountOf.empty())
                {
                    FieldValue derived{};
                    auto const target = findValue(field.LengthOf.empty() ? field.CountOf : field.LengthOf);

                    if (!field.LengthOf.empty())
                    {
                        derived.Number = (target != nullptr && target->Bytes.has_value()) ? target->Bytes->size() : 0;
                    }
                    else
                    {
                        derived.Number = target != nullptr ? target->Items.size() : 0;
                    }

                    writeValue(field, &derived);
                    continue;
                }

                auto const value = findValue(field.Id);

                if (field.Type == FieldType::List)
                {
                    if (value != nullptr && field.Item)
                    {
                        for (auto const& item : value->Items)
                        {
                            writeValue(*field.Item, &item);
                        }
                    }

                    continue;
                }

                writeValue(field, value);
            }

            (void)catalog;
            return problems.empty();
        }
        catch (...)
        {
            problems.push_back(EncodeProblem{ EncodeProblemKind::MissingValue, L"" });
        }

        return false;
    }
}
