// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <set>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

#include "MidiCiCatalog.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp::ci
{
    namespace
    {
        struct TypeName
        {
            FieldType Type;
            std::wstring_view Name;
        };

        constexpr TypeName TypeNames[] =
        {
            { FieldType::UInt7, L"uint7" },
            { FieldType::UInt14, L"uint14" },
            { FieldType::UInt28, L"uint28" },
            { FieldType::Muid, L"muid" },
            { FieldType::ManufacturerId, L"manufacturerId" },
            { FieldType::ProfileId, L"profileId" },
            { FieldType::Bytes, L"bytes" },
            { FieldType::Text, L"text" },
            { FieldType::Json, L"json" },
            { FieldType::PropertyBody, L"propertyBody" },
            { FieldType::Flags7, L"flags7" },
            { FieldType::MessageRef, L"messageRef" },
            { FieldType::List, L"list" },
            { FieldType::Bitmap, L"bitmap" },
            { FieldType::UInt21, L"uint21" },
        };

        // Keys each kind of object may hold. Anything else is reported, because a misspelled key
        // that is silently ignored is the hardest mistake to find in a file like this.
        std::set<std::wstring_view> const RootKeys{ L"$comment", L"$schema", L"catalogFormat", L"id", L"version", L"title", L"description", L"describes", L"header", L"valueSets", L"messages", L"resources", L"profiles" };
        std::set<std::wstring_view> const ValueSetKeys{ L"$comment", L"flags", L"rangeFormat", L"mapList" };
        std::set<std::wstring_view> const MapEntryKeys{ L"$comment", L"value", L"from", L"to", L"title", L"titleResource", L"description", L"descriptionResource" };
        std::set<std::wstring_view> const FieldKeys{ L"$comment", L"id", L"title", L"titleResource", L"description", L"descriptionResource", L"type", L"kind", L"display", L"length", L"lengthFrom", L"countFrom", L"lengthOf", L"countOf", L"sinceVersion", L"mapList", L"unit", L"prominent", L"default", L"item", L"first", L"layoutFrom", L"toEnd", L"plot", L"plotMaximum" };
        std::set<std::wstring_view> const MessageKeys{ L"$comment", L"id", L"subId2", L"category", L"title", L"titleResource", L"description", L"descriptionResource", L"deviceIds", L"mayBroadcast", L"request", L"report", L"changesDevice", L"chunked", L"form", L"icon", L"answers", L"matchBy", L"followUps", L"fields" };
        std::set<std::wstring_view> const ResourceKeys{ L"$comment", L"resource", L"title", L"titleResource", L"view", L"sdkType", L"schema", L"properties", L"columns", L"checks" };
        std::set<std::wstring_view> const ColumnKeys{ L"$comment", L"path", L"title", L"titleResource", L"bytesFrom", L"default", L"optional" };
        std::set<std::wstring_view> const ProfileKeys{ L"$comment", L"bank", L"number", L"title", L"titleResource", L"spec", L"details", L"specificData", L"requests" };
        std::set<std::wstring_view> const ProfileDetailKeys{ L"$comment", L"target", L"title", L"titleResource", L"fields" };
        std::set<std::wstring_view> const ProfileRequestKeys{ L"$comment", L"id", L"message", L"title", L"titleResource", L"description", L"descriptionResource", L"icon", L"deviceId", L"values" };

        // The building blocks that are always the same number of bytes.
        bool HasFixedSize(FieldType type) noexcept
        {
            switch (type)
            {
            case FieldType::UInt7:
            case FieldType::UInt14:
            case FieldType::UInt21:
            case FieldType::UInt28:
            case FieldType::Muid:
            case FieldType::ManufacturerId:
            case FieldType::ProfileId:
            case FieldType::Flags7:
            case FieldType::MessageRef:
                return true;
            default:
                return false;
            }
        }

        // The numbers a graph can be drawn from.
        bool IsPlainNumber(FieldType type) noexcept
        {
            return type == FieldType::UInt7 || type == FieldType::UInt14 || type == FieldType::UInt21 || type == FieldType::UInt28;
        }

        class Reader
        {
        public:
            Reader(std::wstring_view text, std::wstring_view source, std::vector<CatalogProblem>& problems) :
                m_text(text), m_source(source), m_problems(problems)
            {
            }

            void Problem(CatalogProblemKind kind, std::wstring const& path, std::wstring_view detail)
            {
                CatalogProblem problem{};
                problem.Kind = kind;
                problem.Source = std::wstring{ m_source };
                problem.Path = path;
                problem.Detail = std::wstring{ detail };
                problem.Line = LineOf(detail);
                m_problems.push_back(std::move(problem));
            }

            void CheckKeys(json::JsonObject const& object, std::set<std::wstring_view> const& allowed, std::wstring const& path)
            {
                for (auto const& pair : object)
                {
                    auto const key = pair.Key();

                    if (allowed.find(std::wstring_view{ key }) == allowed.end())
                    {
                        Problem(CatalogProblemKind::UnknownKey, path, key);
                    }
                }
            }

            std::wstring String(json::JsonObject const& object, std::wstring_view key)
            {
                auto const value = object.TryLookup(key);

                if (value == nullptr || value.ValueType() == json::JsonValueType::Null)
                {
                    return {};
                }

                if (value.ValueType() != json::JsonValueType::String)
                {
                    return {};
                }

                return std::wstring{ value.GetString() };
            }

            bool Bool(json::JsonObject const& object, std::wstring_view key, bool fallback, std::wstring const& path)
            {
                auto const value = object.TryLookup(key);

                if (value == nullptr)
                {
                    return fallback;
                }

                if (value.ValueType() != json::JsonValueType::Boolean)
                {
                    Problem(CatalogProblemKind::BadValue, path + L"." + std::wstring{ key }, key);
                    return fallback;
                }

                return value.GetBoolean();
            }

            // A number written as a JSON number, or as text like "0x7E".
            std::optional<uint32_t> Number(json::JsonObject const& object, std::wstring_view key, std::wstring const& path)
            {
                auto const value = object.TryLookup(key);

                if (value == nullptr)
                {
                    return std::nullopt;
                }

                uint32_t result{ 0 };

                if (value.ValueType() == json::JsonValueType::Number)
                {
                    auto const number = value.GetNumber();

                    if (number >= 0 && number <= 0xFFFFFFFF && number == static_cast<double>(static_cast<uint32_t>(number)))
                    {
                        return static_cast<uint32_t>(number);
                    }
                }
                else if (value.ValueType() == json::JsonValueType::String && ParseCatalogNumber(value.GetString(), result))
                {
                    return result;
                }

                Problem(CatalogProblemKind::BadValue, path + L"." + std::wstring{ key }, key);
                return std::nullopt;
            }

            std::vector<std::wstring> Strings(json::JsonObject const& object, std::wstring_view key, std::wstring const& path)
            {
                std::vector<std::wstring> result{};
                auto const value = object.TryLookup(key);

                if (value == nullptr)
                {
                    return result;
                }

                if (value.ValueType() != json::JsonValueType::Array)
                {
                    Problem(CatalogProblemKind::BadValue, path + L"." + std::wstring{ key }, key);
                    return result;
                }

                for (auto const& item : value.GetArray())
                {
                    if (item.ValueType() == json::JsonValueType::String)
                    {
                        result.emplace_back(item.GetString());
                    }
                    else
                    {
                        Problem(CatalogProblemKind::BadValue, path + L"." + std::wstring{ key }, key);
                    }
                }

                return result;
            }

            // The JSON text of a value, for defaults, which may be numbers, text or names.
            std::wstring Raw(json::JsonObject const& object, std::wstring_view key)
            {
                auto const value = object.TryLookup(key);

                if (value == nullptr)
                {
                    return {};
                }

                if (value.ValueType() == json::JsonValueType::String)
                {
                    return std::wstring{ value.GetString() };
                }

                return std::wstring{ value.Stringify() };
            }

        private:
            // The first line the quoted key appears on. Close enough to find a typo by.
            uint32_t LineOf(std::wstring_view detail) const
            {
                if (detail.empty())
                {
                    return 0;
                }

                std::wstring needle{ L"\"" };
                needle.append(detail);
                needle.push_back(L'"');

                auto const at = m_text.find(needle);

                if (at == std::wstring_view::npos)
                {
                    return 0;
                }

                return static_cast<uint32_t>(std::count(m_text.begin(), m_text.begin() + at, L'\n') + 1);
            }

            std::wstring_view m_text;
            std::wstring_view m_source;
            std::vector<CatalogProblem>& m_problems;
        };

        std::shared_ptr<ValueSet> ReadValueSet(Reader& reader, json::JsonObject const& object, std::wstring const& id, std::wstring const& path);

        std::vector<MapEntry> ReadMapList(Reader& reader, json::JsonArray const& list, std::wstring const& path)
        {
            std::vector<MapEntry> entries{};
            uint32_t index{ 0 };

            for (auto const& item : list)
            {
                auto const entryPath = path + L"[" + std::to_wstring(index++) + L"]";

                if (item.ValueType() != json::JsonValueType::Object)
                {
                    reader.Problem(CatalogProblemKind::BadValue, entryPath, L"");
                    continue;
                }

                auto const object = item.GetObject();
                reader.CheckKeys(object, MapEntryKeys, entryPath);

                MapEntry entry{};
                entry.Title = reader.String(object, L"title");
                entry.TitleResource = reader.String(object, L"titleResource");
                entry.Description = reader.String(object, L"description");
        entry.DescriptionResource = reader.String(object, L"descriptionResource");

                auto const value = reader.Number(object, L"value", entryPath);
                auto const from = reader.Number(object, L"from", entryPath);
                auto const to = reader.Number(object, L"to", entryPath);

                if (value.has_value())
                {
                    entry.From = entry.To = *value;
                }
                else if (from.has_value() && to.has_value() && *from <= *to)
                {
                    entry.From = *from;
                    entry.To = *to;
                    entry.IsRange = true;
                }
                else
                {
                    reader.Problem(CatalogProblemKind::MissingKey, entryPath, L"value");
                    continue;
                }

                if (entry.Title.empty())
                {
                    reader.Problem(CatalogProblemKind::MissingKey, entryPath, L"title");
                    continue;
                }

                entries.push_back(std::move(entry));
            }

            return entries;
        }

        std::shared_ptr<ValueSet> ReadValueSet(Reader& reader, json::JsonObject const& object, std::wstring const& id, std::wstring const& path)
        {
            reader.CheckKeys(object, ValueSetKeys, path);

            auto set = std::make_shared<ValueSet>();
            set->Id = id;
            set->IsFlags = reader.Bool(object, L"flags", false, path);
            set->RangeShowsValue = reader.String(object, L"rangeFormat") == L"value";

            auto const list = object.TryLookup(L"mapList");

            if (list != nullptr && list.ValueType() == json::JsonValueType::Array)
            {
                set->Entries = ReadMapList(reader, list.GetArray(), path + L".mapList");
            }
            else
            {
                reader.Problem(CatalogProblemKind::MissingKey, path, L"mapList");
            }

            return set;
        }

        bool ReadField(Reader& reader, json::JsonObject const& object, std::wstring const& path, bool isItem, FieldDefinition& field)
        {
            reader.CheckKeys(object, FieldKeys, path);

            field.Id = reader.String(object, L"id");
            field.Title = reader.String(object, L"title");
            field.TitleResource = reader.String(object, L"titleResource");
            field.Description = reader.String(object, L"description");
            field.DescriptionResource = reader.String(object, L"descriptionResource");

            if (!isItem && field.Id.empty())
            {
                reader.Problem(CatalogProblemKind::MissingKey, path, L"id");
                return false;
            }

            auto const typeName = reader.String(object, L"type");

            if (!FieldTypeFromName(typeName, field.Type))
            {
                reader.Problem(CatalogProblemKind::UnknownType, path + L".type", typeName.empty() ? std::wstring_view{ L"type" } : std::wstring_view{ typeName });
                return false;
            }

            auto const kind = reader.String(object, L"kind");
            if (kind.empty() || kind == L"value") field.Kind = FieldKind::Value;
            else if (kind == L"frame") field.Kind = FieldKind::Frame;
            else if (kind == L"address") field.Kind = FieldKind::Address;
            else if (kind == L"muid") field.Kind = FieldKind::Muid;
            else if (kind == L"identity") field.Kind = FieldKind::Identity;
            else if (kind == L"json") field.Kind = FieldKind::Json;
            else if (kind == L"body") field.Kind = FieldKind::Body;
            else reader.Problem(CatalogProblemKind::BadValue, path + L".kind", kind);

            auto const display = reader.String(object, L"display");
            if (display.empty() || display == L"decimal") field.Display = FieldDisplay::Decimal;
            else if (display == L"hex") field.Display = FieldDisplay::Hex;
            else if (display == L"oneBased") field.Display = FieldDisplay::OneBased;
            else if (display == L"decimalAndMeaning") field.Display = FieldDisplay::DecimalAndMeaning;
            else reader.Problem(CatalogProblemKind::BadValue, path + L".display", display);

            if (auto const first = reader.Number(object, L"first", path); first.has_value())
            {
                field.First = *first;
            }

            field.LayoutFrom = reader.String(object, L"layoutFrom");

            if (!field.LayoutFrom.empty() && ((field.LayoutFrom != L"profileDetails" && field.LayoutFrom != L"profileSpecificData") || field.Type != FieldType::Bytes))
            {
                reader.Problem(CatalogProblemKind::BadValue, path + L".layoutFrom", field.LayoutFrom);
                field.LayoutFrom.clear();
            }

            field.ToEnd = reader.Bool(object, L"toEnd", false, path);

            if (field.ToEnd && field.Type != FieldType::List)
            {
                reader.Problem(CatalogProblemKind::BadValue, path + L".toEnd", L"toEnd");
                field.ToEnd = false;
            }

            // a graph says where its top is, or the numbers have nothing to be a fraction of
            auto const plotName = reader.String(object, L"plot");
            auto const plotMaximum = reader.Number(object, L"plotMaximum", path);

            if (!plotName.empty())
            {
                if (plotName != L"curve" || field.Type != FieldType::List)
                {
                    reader.Problem(CatalogProblemKind::BadValue, path + L".plot", plotName);
                }
                else if (plotMaximum.has_value() && *plotMaximum != 0)
                {
                    field.Plot = FieldPlot::Curve;
                    field.PlotMaximum = *plotMaximum;
                }
                else if (object.TryLookup(L"plotMaximum") == nullptr)
                {
                    reader.Problem(CatalogProblemKind::MissingKey, path, L"plotMaximum");
                }
                else if (plotMaximum.has_value())
                {
                    reader.Problem(CatalogProblemKind::BadValue, path + L".plotMaximum", L"plotMaximum");
                }
            }
            else if (plotMaximum.has_value())
            {
                reader.Problem(CatalogProblemKind::BadValue, path + L".plotMaximum", L"plotMaximum");
            }

            if (auto const length = reader.Number(object, L"length", path); length.has_value())
            {
                field.Length = *length;
            }

            field.LengthFrom = reader.String(object, L"lengthFrom");
            field.CountFrom = reader.String(object, L"countFrom");
            field.LengthOf = reader.String(object, L"lengthOf");
            field.CountOf = reader.String(object, L"countOf");
            field.Unit = reader.String(object, L"unit");
            field.Prominent = reader.Bool(object, L"prominent", false, path);
            field.Default = reader.Raw(object, L"default");

            if (auto const since = reader.Number(object, L"sinceVersion", path); since.has_value() && *since <= 0x7F)
            {
                field.SinceVersion = static_cast<uint8_t>(*since);
            }

            auto const mapList = object.TryLookup(L"mapList");

            if (mapList != nullptr)
            {
                if (mapList.ValueType() == json::JsonValueType::String)
                {
                    field.ValueSetId = mapList.GetString();
                }
                else if (mapList.ValueType() == json::JsonValueType::Array)
                {
                    auto set = std::make_shared<ValueSet>();
                    set->Id = field.Id;
                    set->IsFlags = field.Type == FieldType::Flags7;
                    set->Entries = ReadMapList(reader, mapList.GetArray(), path + L".mapList");
                    field.InlineValues = std::move(set);
                }
                else
                {
                    reader.Problem(CatalogProblemKind::BadValue, path + L".mapList", L"mapList");
                }
            }

            if (field.Type == FieldType::List || field.Type == FieldType::Bitmap)
            {
                // An item can't be a list or a bitmap itself. Caught here, before reading its item,
                // so a catalog nesting items inside items is never walked any deeper.
                if (isItem)
                {
                    reader.Problem(CatalogProblemKind::BadValue, path + L".type", FieldTypeName(field.Type));
                    return false;
                }

                auto const item = object.TryLookup(L"item");

                if (item == nullptr || item.ValueType() != json::JsonValueType::Object)
                {
                    reader.Problem(CatalogProblemKind::MissingKey, path, L"item");
                    return false;
                }

                auto itemField = std::make_shared<FieldDefinition>();

                if (!ReadField(reader, item.GetObject(), path + L".item", true, *itemField))
                {
                    return false;
                }

                field.Item = std::move(itemField);

                // exactly one of these says how many items there are
                if (field.Type == FieldType::List && field.ToEnd == !field.CountFrom.empty())
                {
                    reader.Problem(field.ToEnd ? CatalogProblemKind::BadValue : CatalogProblemKind::MissingKey, path, field.ToEnd ? L"toEnd" : L"countFrom");
                    return false;
                }

                // a list that runs to the end needs items of one size, to know where each one ends
                if (field.ToEnd && !HasFixedSize(field.Item->Type))
                {
                    reader.Problem(CatalogProblemKind::BadValue, path + L".item", FieldTypeName(field.Item->Type));
                    return false;
                }

                // a graph is drawn from numbers; the list is still read without it
                if (field.Plot != FieldPlot::None && !IsPlainNumber(field.Item->Type))
                {
                    reader.Problem(CatalogProblemKind::BadValue, path + L".plot", FieldTypeName(field.Item->Type));
                    field.Plot = FieldPlot::None;
                    field.PlotMaximum = 0;
                }

                // a bitmap's values are numbers its item names, so its item has to be one
                if (field.Type == FieldType::Bitmap && (field.Length == 0 || (field.Item->Type != FieldType::UInt7 && field.Item->Type != FieldType::UInt14 && field.Item->Type != FieldType::UInt28)))
                {
                    reader.Problem(CatalogProblemKind::BadValue, path, field.Length == 0 ? L"length" : L"item");
                    return false;
                }
            }

            return true;
        }

        std::vector<FieldDefinition> ReadFields(Reader& reader, json::IJsonValue const& value, std::wstring const& path)
        {
            std::vector<FieldDefinition> fields{};

            if (value == nullptr || value.ValueType() != json::JsonValueType::Array)
            {
                reader.Problem(CatalogProblemKind::MissingKey, path, L"fields");
                return fields;
            }

            uint32_t index{ 0 };

            for (auto const& item : value.GetArray())
            {
                auto const fieldPath = path + L"[" + std::to_wstring(index++) + L"]";

                if (item.ValueType() != json::JsonValueType::Object)
                {
                    reader.Problem(CatalogProblemKind::BadValue, fieldPath, L"");
                    continue;
                }

                FieldDefinition field{};

                if (ReadField(reader, item.GetObject(), fieldPath, false, field))
                {
                    fields.push_back(std::move(field));
                }
            }

            // A length or count has to come from a field read earlier in the same message.
            std::set<std::wstring_view> seen{};

            for (size_t i = 0; i < fields.size(); i++)
            {
                for (auto const* reference : { &fields[i].LengthFrom, &fields[i].CountFrom })
                {
                    if (!reference->empty() && seen.find(*reference) == seen.end())
                    {
                        reader.Problem(CatalogProblemKind::UnknownFieldReference, path + L"[" + std::to_wstring(i) + L"]", *reference);
                    }
                }

                seen.insert(fields[i].Id);
            }

            return fields;
        }

        std::vector<ProfileRequest> ReadProfileRequests(Reader& reader, json::IJsonValue const& value, std::wstring const& path)
        {
            std::vector<ProfileRequest> requests{};

            if (value.ValueType() != json::JsonValueType::Array)
            {
                reader.Problem(CatalogProblemKind::BadValue, path, L"requests");
                return requests;
            }

            uint32_t index{ 0 };

            for (auto const& item : value.GetArray())
            {
                auto const requestPath = path + L"[" + std::to_wstring(index++) + L"]";

                if (item.ValueType() != json::JsonValueType::Object)
                {
                    reader.Problem(CatalogProblemKind::BadValue, requestPath, L"");
                    continue;
                }

                auto const object = item.GetObject();
                reader.CheckKeys(object, ProfileRequestKeys, requestPath);

                ProfileRequest request{};
                request.Id = reader.String(object, L"id");
                request.Message = reader.String(object, L"message");
                request.Title = reader.String(object, L"title");
                request.TitleResource = reader.String(object, L"titleResource");
                request.Description = reader.String(object, L"description");
                request.DescriptionResource = reader.String(object, L"descriptionResource");
                request.Icon = reader.String(object, L"icon");

                if (request.Id.empty() || request.Message.empty())
                {
                    reader.Problem(CatalogProblemKind::MissingKey, requestPath, request.Id.empty() ? L"id" : L"message");
                    continue;
                }

                if (std::any_of(requests.begin(), requests.end(), [&](ProfileRequest const& earlier) { return earlier.Id == request.Id; }))
                {
                    reader.Problem(CatalogProblemKind::BadValue, requestPath + L".id", request.Id);
                    continue;
                }

                if (auto const deviceId = reader.Number(object, L"deviceId", requestPath); deviceId.has_value())
                {
                    if (*deviceId <= 0x7F)
                    {
                        request.DeviceId = static_cast<uint8_t>(*deviceId);
                    }
                    else
                    {
                        reader.Problem(CatalogProblemKind::BadValue, requestPath + L".deviceId", L"deviceId");
                    }
                }

                if (auto const values = object.TryLookup(L"values"); values != nullptr)
                {
                    if (values.ValueType() != json::JsonValueType::Object)
                    {
                        reader.Problem(CatalogProblemKind::BadValue, requestPath + L".values", L"values");
                    }
                    else
                    {
                        for (auto const& pair : values.GetObject())
                        {
                            auto const valueType = pair.Value().ValueType();
                            std::wstring const key{ pair.Key() };

                            if (valueType == json::JsonValueType::String)
                            {
                                request.Values[key] = std::wstring{ pair.Value().GetString() };
                            }
                            else if (valueType == json::JsonValueType::Number && pair.Value().GetNumber() >= 0 && pair.Value().GetNumber() <= 0xFFFFFFFF
                                && pair.Value().GetNumber() == static_cast<double>(static_cast<uint32_t>(pair.Value().GetNumber())))
                            {
                                request.Values[key] = std::to_wstring(static_cast<uint32_t>(pair.Value().GetNumber()));
                            }
                            else
                            {
                                reader.Problem(CatalogProblemKind::BadValue, requestPath + L".values." + key, key);
                            }
                        }
                    }
                }

                requests.push_back(std::move(request));
            }

            return requests;
        }
    }

    _Use_decl_annotations_
    bool ParseCatalogNumber(std::wstring_view text, uint32_t& value) noexcept
    {
        value = 0;

        while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
        while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);

        if (text.empty())
        {
            return false;
        }

        uint32_t base{ 10 };

        if (text.size() > 2 && text[0] == L'0' && (text[1] == L'x' || text[1] == L'X'))
        {
            base = 16;
            text.remove_prefix(2);
        }

        uint64_t result{ 0 };

        for (auto const c : text)
        {
            uint32_t digit{ 0 };

            if (c >= L'0' && c <= L'9') digit = c - L'0';
            else if (base == 16 && c >= L'a' && c <= L'f') digit = c - L'a' + 10;
            else if (base == 16 && c >= L'A' && c <= L'F') digit = c - L'A' + 10;
            else return false;

            result = result * base + digit;

            if (result > 0xFFFFFFFF)
            {
                return false;
            }
        }

        value = static_cast<uint32_t>(result);
        return true;
    }

    _Use_decl_annotations_
    bool FieldTypeFromName(std::wstring_view name, FieldType& type) noexcept
    {
        for (auto const& entry : TypeNames)
        {
            if (entry.Name == name)
            {
                type = entry.Type;
                return true;
            }
        }

        type = FieldType::UInt7;
        return false;
    }

    _Use_decl_annotations_
    std::wstring_view FieldTypeName(FieldType type) noexcept
    {
        for (auto const& entry : TypeNames)
        {
            if (entry.Type == type)
            {
                return entry.Name;
            }
        }

        return {};
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryCatalog::Load(std::wstring_view jsonText, std::wstring_view sourceName, bool builtIn) noexcept
    {
        try
        {
            Reader reader{ jsonText, sourceName, m_problems };

            json::JsonObject root{ nullptr };

            if (!json::JsonObject::TryParse(winrt::hstring{ jsonText }, root) || root == nullptr)
            {
                reader.Problem(CatalogProblemKind::NotJson, L"", L"");
                return false;
            }

            reader.CheckKeys(root, RootKeys, L"");

            auto const format = reader.Number(root, L"catalogFormat", L"");

            if (!format.has_value() || *format != 1)
            {
                reader.Problem(CatalogProblemKind::WrongFormatVersion, L"catalogFormat", L"catalogFormat");
                return false;
            }

            if (builtIn)
            {
                m_builtInVersion = reader.String(root, L"version");
                m_describes = reader.String(root, L"describes");
                m_header = ReadFields(reader, root.TryLookup(L"header"), L"header");
            }
            else if (root.HasKey(L"header"))
            {
                // the header is part of the MIDI-CI specification, not something a file may change
                reader.Problem(CatalogProblemKind::DuplicateOfBuiltIn, L"header", L"header");
            }

            if (auto const sets = root.TryLookup(L"valueSets"); sets != nullptr && sets.ValueType() == json::JsonValueType::Object)
            {
                for (auto const& pair : sets.GetObject())
                {
                    std::wstring const id{ pair.Key() };
                    auto const path = L"valueSets." + id;

                    if (pair.Value().ValueType() != json::JsonValueType::Object)
                    {
                        reader.Problem(CatalogProblemKind::BadValue, path, id);
                        continue;
                    }

                    if (m_valueSets.find(id) != m_valueSets.end())
                    {
                        reader.Problem(CatalogProblemKind::DuplicateOfBuiltIn, path, id);
                        continue;
                    }

                    auto const set = ReadValueSet(reader, pair.Value().GetObject(), id, path);
                    m_valueSets.emplace(id, *set);
                }
            }

            if (auto const messages = root.TryLookup(L"messages"); messages != nullptr && messages.ValueType() == json::JsonValueType::Array)
            {
                uint32_t index{ 0 };

                for (auto const& item : messages.GetArray())
                {
                    auto const path = L"messages[" + std::to_wstring(index++) + L"]";

                    if (item.ValueType() != json::JsonValueType::Object)
                    {
                        reader.Problem(CatalogProblemKind::BadValue, path, L"");
                        continue;
                    }

                    auto const object = item.GetObject();
                    reader.CheckKeys(object, MessageKeys, path);

                    MessageDefinition message{};
                    message.BuiltIn = builtIn;
                    message.Id = reader.String(object, L"id");
                    message.Title = reader.String(object, L"title");
                    message.TitleResource = reader.String(object, L"titleResource");
                    message.Description = reader.String(object, L"description");
                    message.DescriptionResource = reader.String(object, L"descriptionResource");

                    auto const subId2 = reader.Number(object, L"subId2", path);

                    if (message.Id.empty() || !subId2.has_value() || *subId2 > 0x7F)
                    {
                        reader.Problem(CatalogProblemKind::MissingKey, path, message.Id.empty() ? L"id" : L"subId2");
                        continue;
                    }

                    message.SubId2 = static_cast<uint8_t>(*subId2);

                    if (FindMessage(message.SubId2) != nullptr || FindMessage(message.Id) != nullptr)
                    {
                        reader.Problem(CatalogProblemKind::DuplicateOfBuiltIn, path, message.Id);
                        continue;
                    }

                    auto const category = reader.String(object, L"category");
                    if (category == L"management") message.Category = MessageCategory::Management;
                    else if (category == L"profiles") message.Category = MessageCategory::Profiles;
                    else if (category == L"propertyExchange") message.Category = MessageCategory::PropertyExchange;
                    else if (category == L"processInquiry") message.Category = MessageCategory::ProcessInquiry;
                    else reader.Problem(CatalogProblemKind::BadValue, path + L".category", category.empty() ? std::wstring{ L"category" } : category);

                    for (auto const& deviceId : reader.Strings(object, L"deviceIds", path))
                    {
                        if (deviceId == L"channel") message.AllowsChannel = true;
                        else if (deviceId == L"group") message.AllowsGroup = true;
                        else if (deviceId == L"functionBlock") message.AllowsFunctionBlock = true;
                        else reader.Problem(CatalogProblemKind::BadValue, path + L".deviceIds", deviceId);
                    }

                    if (!message.AllowsChannel && !message.AllowsGroup && !message.AllowsFunctionBlock)
                    {
                        message.AllowsFunctionBlock = true;
                    }

                    message.MayBroadcast = reader.Bool(object, L"mayBroadcast", false, path);
                    message.IsRequest = reader.Bool(object, L"request", false, path);
                    message.IsReport = reader.Bool(object, L"report", false, path);
                    message.ChangesDevice = reader.Bool(object, L"changesDevice", false, path);
                    message.Chunked = reader.Bool(object, L"chunked", false, path);
                    message.Form = reader.String(object, L"form");
                    message.Icon = reader.String(object, L"icon");
                    message.Answers = reader.Strings(object, L"answers", path);
                    message.FollowUps = reader.Strings(object, L"followUps", path);

                    auto const match = reader.String(object, L"matchBy");
                    if (match.empty()) message.Match = message.Answers.empty() ? MatchBy::None : MatchBy::MuidAndMessage;
                    else if (match == L"muidAndMessage") message.Match = MatchBy::MuidAndMessage;
                    else if (match == L"muidAndRequestId") message.Match = MatchBy::MuidAndRequestId;
                    else if (match == L"muidMessageAndDeviceId") message.Match = MatchBy::MuidMessageAndDeviceId;
                    else if (match == L"muidAndOriginalMessage") message.Match = MatchBy::MuidAndOriginalMessage;
                    else reader.Problem(CatalogProblemKind::BadValue, path + L".matchBy", match);

                    message.Fields = ReadFields(reader, object.TryLookup(L"fields"), path + L".fields");
                    m_messages.push_back(std::move(message));
                }
            }

            if (auto const resources = root.TryLookup(L"resources"); resources != nullptr && resources.ValueType() == json::JsonValueType::Array)
            {
                uint32_t index{ 0 };

                for (auto const& item : resources.GetArray())
                {
                    auto const path = L"resources[" + std::to_wstring(index++) + L"]";

                    if (item.ValueType() != json::JsonValueType::Object)
                    {
                        reader.Problem(CatalogProblemKind::BadValue, path, L"");
                        continue;
                    }

                    auto const object = item.GetObject();
                    reader.CheckKeys(object, ResourceKeys, path);

                    ResourceDefinition resource{};
                    resource.BuiltIn = builtIn;
                    resource.Resource = reader.String(object, L"resource");
                    resource.Title = reader.String(object, L"title");
                    resource.TitleResource = reader.String(object, L"titleResource");
                    resource.SdkType = reader.String(object, L"sdkType");
                    resource.Schema = reader.String(object, L"schema");
                    resource.Checks = reader.Strings(object, L"checks", path);
                    resource.View = reader.String(object, L"view") == L"table" ? ResourceView::Table : ResourceView::Properties;

                    if (resource.Resource.empty())
                    {
                        reader.Problem(CatalogProblemKind::MissingKey, path, L"resource");
                        continue;
                    }

                    if (FindResource(resource.Resource) != nullptr)
                    {
                        reader.Problem(CatalogProblemKind::DuplicateOfBuiltIn, path, resource.Resource);
                        continue;
                    }

                    auto const columns = object.TryLookup(resource.View == ResourceView::Table ? L"columns" : L"properties");

                    if (columns != nullptr && columns.ValueType() == json::JsonValueType::Array)
                    {
                        uint32_t columnIndex{ 0 };

                        for (auto const& columnValue : columns.GetArray())
                        {
                            auto const columnPath = path + L".columns[" + std::to_wstring(columnIndex++) + L"]";

                            if (columnValue.ValueType() != json::JsonValueType::Object)
                            {
                                reader.Problem(CatalogProblemKind::BadValue, columnPath, L"");
                                continue;
                            }

                            auto const columnObject = columnValue.GetObject();
                            reader.CheckKeys(columnObject, ColumnKeys, columnPath);

                            ResourceColumn column{};
                            column.Path = reader.String(columnObject, L"path");
                            column.Title = reader.String(columnObject, L"title");
                            column.TitleResource = reader.String(columnObject, L"titleResource");
                            column.BytesFrom = reader.String(columnObject, L"bytesFrom");
                            column.Default = reader.Raw(columnObject, L"default");
                            column.Optional = reader.Bool(columnObject, L"optional", false, columnPath);

                            if (column.Path.empty())
                            {
                                reader.Problem(CatalogProblemKind::MissingKey, columnPath, L"path");
                                continue;
                            }

                            resource.Columns.push_back(std::move(column));
                        }
                    }

                    m_resources.push_back(std::move(resource));
                }
            }

            if (auto const profiles = root.TryLookup(L"profiles"); profiles != nullptr && profiles.ValueType() == json::JsonValueType::Array)
            {
                uint32_t index{ 0 };

                for (auto const& item : profiles.GetArray())
                {
                    auto const path = L"profiles[" + std::to_wstring(index++) + L"]";

                    if (item.ValueType() != json::JsonValueType::Object)
                    {
                        reader.Problem(CatalogProblemKind::BadValue, path, L"");
                        continue;
                    }

                    auto const object = item.GetObject();
                    reader.CheckKeys(object, ProfileKeys, path);

                    auto const bank = reader.Number(object, L"bank", path);
                    auto const number = reader.Number(object, L"number", path);

                    if (!bank.has_value() || !number.has_value() || *bank > 0x7F || *number > 0x7F)
                    {
                        reader.Problem(CatalogProblemKind::MissingKey, path, L"bank");
                        continue;
                    }

                    ProfileDefinition profile{};
                    profile.BuiltIn = builtIn;
                    profile.Bank = static_cast<uint8_t>(*bank);
                    profile.Number = static_cast<uint8_t>(*number);
                    profile.Title = reader.String(object, L"title");
                    profile.TitleResource = reader.String(object, L"titleResource");
                    profile.Spec = reader.String(object, L"spec");

                    if (auto const details = object.TryLookup(L"details"); details != nullptr)
                    {
                        if (details.ValueType() != json::JsonValueType::Array)
                        {
                            reader.Problem(CatalogProblemKind::BadValue, path + L".details", L"details");
                        }
                        else
                        {
                            uint32_t detailIndex{ 0 };

                            for (auto const& detailItem : details.GetArray())
                            {
                                auto const detailPath = path + L".details[" + std::to_wstring(detailIndex++) + L"]";

                                if (detailItem.ValueType() != json::JsonValueType::Object)
                                {
                                    reader.Problem(CatalogProblemKind::BadValue, detailPath, L"");
                                    continue;
                                }

                                auto const detailObject = detailItem.GetObject();
                                reader.CheckKeys(detailObject, ProfileDetailKeys, detailPath);

                                auto const target = reader.Number(detailObject, L"target", detailPath);

                                if (!target.has_value() || *target > 0x7F)
                                {
                                    reader.Problem(CatalogProblemKind::MissingKey, detailPath, L"target");
                                    continue;
                                }

                                ProfileDetailLayout layout{};
                                layout.Target = static_cast<uint8_t>(*target);
                                layout.Title = reader.String(detailObject, L"title");
                                layout.TitleResource = reader.String(detailObject, L"titleResource");
                                layout.Fields = ReadFields(reader, detailObject.TryLookup(L"fields"), detailPath + L".fields");
                                profile.Details.push_back(std::move(layout));
                            }
                        }
                    }

                    if (auto const specific = object.TryLookup(L"specificData"); specific != nullptr)
                    {
                        profile.SpecificData = ReadFields(reader, specific, path + L".specificData");
                    }

                    if (auto const requests = object.TryLookup(L"requests"); requests != nullptr)
                    {
                        profile.Requests = ReadProfileRequests(reader, requests, path + L".requests");

                        // a request has to name a message this catalog has, and values for fields it has
                        for (auto const& request : profile.Requests)
                        {
                            auto const requestPath = path + L".requests." + request.Id;
                            auto const message = FindMessage(request.Message);

                            if (message == nullptr)
                            {
                                reader.Problem(CatalogProblemKind::BadValue, requestPath + L".message", request.Message);
                                continue;
                            }

                            for (auto const& value : request.Values)
                            {
                                if (std::none_of(message->Fields.begin(), message->Fields.end(), [&](FieldDefinition const& field) { return field.Id == value.first; }))
                                {
                                    reader.Problem(CatalogProblemKind::UnknownFieldReference, requestPath + L".values", value.first);
                                }
                            }
                        }
                    }

                    if (FindProfile(profile.Bank, profile.Number) != nullptr)
                    {
                        reader.Problem(CatalogProblemKind::DuplicateOfBuiltIn, path, profile.Title);
                        continue;
                    }

                    m_profiles.push_back(std::move(profile));
                }
            }

            // value set names are checked once everything is read, so a file may define its sets
            // after the messages that use them
            auto checkSets = [&](std::vector<FieldDefinition> const& fields, std::wstring const& path)
            {
                for (auto const& field : fields)
                {
                    for (FieldDefinition const* checked : std::initializer_list<FieldDefinition const*>{ &field, field.Item.get() })
                    {
                        if (checked != nullptr && !checked->ValueSetId.empty() && FindValueSet(checked->ValueSetId) == nullptr)
                        {
                            reader.Problem(CatalogProblemKind::UnknownValueSet, path, checked->ValueSetId);
                        }
                    }
                }
            };

            checkSets(m_header, L"header");

            for (auto const& message : m_messages)
            {
                checkSets(message.Fields, message.Id);
            }

            for (auto const& profile : m_profiles)
            {
                for (auto const& details : profile.Details)
                {
                    checkSets(details.Fields, profile.Title);
                }

                checkSets(profile.SpecificData, profile.Title);
            }

            return true;
        }
        catch (...)
        {
            CatalogProblem problem{};
            problem.Kind = CatalogProblemKind::ReadFailed;
            problem.Source = std::wstring{ sourceName };
            m_problems.push_back(std::move(problem));
        }

        return false;
    }

    _Use_decl_annotations_
    MessageDefinition const* MidiCapabilityInquiryCatalog::FindMessage(uint8_t subId2) const noexcept
    {
        for (auto const& message : m_messages)
        {
            if (message.SubId2 == subId2)
            {
                return &message;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    MessageDefinition const* MidiCapabilityInquiryCatalog::FindMessage(std::wstring_view id) const noexcept
    {
        for (auto const& message : m_messages)
        {
            if (message.Id == id)
            {
                return &message;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    ValueSet const* MidiCapabilityInquiryCatalog::FindValueSet(std::wstring_view id) const noexcept
    {
        auto const found = m_valueSets.find(id);
        return found == m_valueSets.end() ? nullptr : &found->second;
    }

    _Use_decl_annotations_
    ResourceDefinition const* MidiCapabilityInquiryCatalog::FindResource(std::wstring_view resource) const noexcept
    {
        for (auto const& entry : m_resources)
        {
            if (entry.Resource == resource)
            {
                return &entry;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    ProfileDefinition const* MidiCapabilityInquiryCatalog::FindProfile(uint8_t bank, uint8_t number) const noexcept
    {
        for (auto const& profile : m_profiles)
        {
            if (profile.Bank == bank && profile.Number == number)
            {
                return &profile;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    ValueSet const* MidiCapabilityInquiryCatalog::ValuesFor(FieldDefinition const& field) const noexcept
    {
        if (field.InlineValues)
        {
            return field.InlineValues.get();
        }

        if (!field.ValueSetId.empty())
        {
            return FindValueSet(field.ValueSetId);
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::wstring MidiCapabilityInquiryCatalog::Title(std::wstring_view title, std::wstring_view titleResource) const noexcept
    {
        try
        {
            if (m_lookup && !titleResource.empty())
            {
                auto text = m_lookup(titleResource);

                if (!text.empty())
                {
                    return text;
                }
            }

            return std::wstring{ title };
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    std::vector<MessageDefinition const*> MidiCapabilityInquiryCatalog::RepliesTo(MessageDefinition const& request) const noexcept
    {
        std::vector<MessageDefinition const*> replies{};

        try
        {
            for (auto const& message : m_messages)
            {
                for (auto const& answers : message.Answers)
                {
                    if (answers == request.Id)
                    {
                        replies.push_back(&message);
                        break;
                    }
                }
            }
        }
        catch (...)
        {
        }

        return replies;
    }
}
