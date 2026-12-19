// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>
#undef GetObject

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "MidiAppJson.h"
#include "MidiAppUtf8.h"
#include "MidiCiDocument.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp::ci
{
    namespace
    {
        using Kind = CiFileProblemKind;
        using Section = CiFileSection;
        using Problems = std::vector<CiFileProblem>;

        constexpr wchar_t KeyProfiles[] = L"profiles";
        constexpr wchar_t KeyDeviceInfo[] = L"deviceInfo";
        constexpr wchar_t KeyResources[] = L"resources";
        constexpr wchar_t KeyId[] = L"id";
        constexpr wchar_t KeyName[] = L"name";
        constexpr wchar_t KeyTarget[] = L"target";
        constexpr wchar_t KeyChannel[] = L"channel";
        constexpr wchar_t KeyChannels[] = L"channels";
        constexpr wchar_t KeyEnabled[] = L"enabled";
        constexpr wchar_t KeyDetails[] = L"details";
        constexpr wchar_t KeyData[] = L"data";
        constexpr wchar_t KeyManufacturer[] = L"manufacturer";
        constexpr wchar_t KeyFamily[] = L"family";
        constexpr wchar_t KeyModel[] = L"model";
        constexpr wchar_t KeyVersion[] = L"version";
        constexpr wchar_t KeyResource[] = L"resource";
        constexpr wchar_t KeyResId[] = L"resId";

        constexpr wchar_t TargetChannel[] = L"channel";
        constexpr wchar_t TargetGroup[] = L"group";
        constexpr wchar_t TargetFunctionBlock[] = L"functionBlock";

        void Report(
            _Inout_ Problems& problems,
            _In_ Kind kind,
            _In_ Section section = Section::File,
            _In_ int32_t index = -1,
            _In_ std::wstring_view key = {})
        {
            problems.push_back({ kind, index, std::wstring{ key }, section });
        }

        void ReadFailed(_Out_ Problems& problems) noexcept
        {
            problems.clear();
            try
            {
                Report(problems, Kind::NotJson);
            }
            catch (...)
            {
                // No space even for the problem. The caller still gets a failure.
            }
        }

        // Don't turn an unpaired surrogate into a replacement character when saving edits.
        bool EncodeUtf8(_In_ std::wstring_view text, _Out_ std::string& bytes)
        {
            bytes.clear();
            if (text.empty()) return true;
            if (text.size() > MaximumCiFileBytes) return false;

            auto const length = static_cast<int>(text.size());
            auto const count = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, nullptr, 0, nullptr, nullptr);
            if (count <= 0) return false;

            bytes.resize(static_cast<size_t>(count));
            return ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, bytes.data(), count, nullptr, nullptr) == count;
        }

        // Windows.Data.Json already escapes quotes and controls. A surrogate pair becomes
        // two escapes, so count the actual result, not the number of characters on screen.
        std::string AsciiJson(_In_ std::wstring_view text)
        {
            static constexpr char Digits[] = "0123456789ABCDEF";
            std::string result{};
            result.reserve(text.size());

            for (auto const c : text)
            {
                if (c < 0x80)
                {
                    result += static_cast<char>(c);
                    continue;
                }

                result += "\\u";
                for (int shift = 12; shift >= 0; shift -= 4)
                {
                    result += Digits[(c >> shift) & 0x0F];
                }
            }

            return result;
        }

        bool IsPlainName(_In_ std::wstring_view text) noexcept
        {
            return text.size() <= MaximumCiNameLength &&
                std::all_of(text.begin(), text.end(), [](wchar_t c) { return c >= 0x20 && c <= 0x7E; });
        }

        bool IsWhole(
            _In_opt_ json::IJsonValue const& value,
            _In_ double lowest,
            _In_ double highest,
            _Out_ uint32_t& number)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::Number) return false;

            auto const read = value.GetNumber();
            if (!std::isfinite(read) || read < lowest || read > highest || std::floor(read) != read) return false;

            number = static_cast<uint32_t>(read);
            return true;
        }

        // Five numbers, or the same five as hex, with or without spaces.
        bool ReadProfileId(_In_opt_ json::IJsonValue const& value, _Out_ std::array<uint8_t, 5>& id)
        {
            if (value == nullptr) return false;

            if (value.ValueType() == json::JsonValueType::Array)
            {
                auto const list = value.GetArray();
                if (list.Size() != id.size()) return false;

                for (uint32_t i = 0; i < id.size(); i++)
                {
                    uint32_t number{};
                    if (!IsWhole(list.GetAt(i), 0, 127, number)) return false;
                    id[i] = static_cast<uint8_t>(number);
                }

                return true;
            }

            if (value.ValueType() != json::JsonValueType::String) return false;

            size_t digits{};
            for (auto const c : value.GetString())
            {
                if (c == L' ') continue;
                if (digits == id.size() * 2) return false;

                int digit{};
                if (c >= L'0' && c <= L'9') digit = c - L'0';
                else if (c >= L'a' && c <= L'f') digit = c - L'a' + 10;
                else if (c >= L'A' && c <= L'F') digit = c - L'A' + 10;
                else return false;

                if (digits % 2 == 0)
                {
                    if (digit > 7) return false;
                    id[digits / 2] = static_cast<uint8_t>(digit << 4);
                }
                else
                {
                    id[digits / 2] |= static_cast<uint8_t>(digit);
                }
                digits++;
            }

            return digits == id.size() * 2;
        }

        bool ReadDetails(_In_ json::IJsonValue const& value, _Inout_ CiProfile& profile)
        {
            if (value.ValueType() != json::JsonValueType::Array || value.GetArray().Size() > MaximumCiProfileDetails) return false;

            for (auto const& item : value.GetArray())
            {
                if (item == nullptr || item.ValueType() != json::JsonValueType::Object) return false;

                auto const object = item.GetObject();
                auto const data = object.TryLookup(KeyData);
                uint32_t target{};
                if (object.Size() != 2 || !IsWhole(object.TryLookup(KeyTarget), 0, 127, target) ||
                    data == nullptr || data.ValueType() != json::JsonValueType::Array || data.GetArray().Size() > MaximumCiDetailBytes)
                {
                    return false;
                }

                if (std::any_of(profile.Details.begin(), profile.Details.end(), [target](auto const& d) { return d.Target == target; }))
                {
                    return false;
                }

                CiProfileDetail detail{};
                detail.Target = static_cast<uint8_t>(target);
                for (auto const& byte : data.GetArray())
                {
                    uint32_t number{};
                    if (!IsWhole(byte, 0, 127, number)) return false;
                    detail.Data.push_back(static_cast<uint8_t>(number));
                }

                profile.Details.push_back(std::move(detail));
            }

            return true;
        }

        bool ReadProfile(
            _In_opt_ json::IJsonValue const& item,
            _In_ int32_t index,
            _Out_ CiProfile& profile,
            _Inout_ Problems& problems)
        {
            if (item == nullptr || item.ValueType() != json::JsonValueType::Object) return false;
            auto const object = item.GetObject();

            for (auto const& entry : object)
            {
                auto const key = entry.Key();
                if (key != KeyId && key != KeyName && key != KeyTarget && key != KeyChannel &&
                    key != KeyChannels && key != KeyEnabled && key != KeyDetails)
                {
                    Report(problems, Kind::UnknownKey, Section::Profiles, index, key);
                }
            }

            if (!ReadProfileId(object.TryLookup(KeyId), profile.Id)) return false;

            if (auto const name = object.TryLookup(KeyName))
            {
                if (name.ValueType() != json::JsonValueType::String) return false;
                profile.Name = std::wstring{ name.GetString() };
            }

            auto const channel = object.TryLookup(KeyChannel);
            auto const count = object.TryLookup(KeyChannels);

            if (auto const target = object.TryLookup(KeyTarget))
            {
                if (target.ValueType() != json::JsonValueType::String) return false;
                auto const name = target.GetString();
                if (name == TargetChannel) profile.Target = CiProfileTarget::Channel;
                else if (name == TargetGroup) profile.Target = CiProfileTarget::Group;
                else if (name == TargetFunctionBlock) profile.Target = CiProfileTarget::FunctionBlock;
                else return false;
            }
            else
            {
                profile.Target = channel ? CiProfileTarget::Channel : CiProfileTarget::FunctionBlock;
            }

            if (profile.Target == CiProfileTarget::Channel)
            {
                uint32_t number{};
                if (!IsWhole(channel, 0, 15, number)) return false;
                profile.Channel = static_cast<uint8_t>(number);

                if (count)
                {
                    if (!IsWhole(count, 1, 16, number)) return false;
                    profile.ChannelCount = static_cast<uint16_t>(number);
                }
            }
            else if (channel || count)
            {
                return false;
            }

            if (auto const enabled = object.TryLookup(KeyEnabled))
            {
                if (enabled.ValueType() != json::JsonValueType::Boolean) return false;
                profile.Enabled = enabled.GetBoolean();
            }

            auto const details = object.TryLookup(KeyDetails);
            return !details || ReadDetails(details, profile);
        }

        void ReadProfiles(_In_ json::IJsonValue const& value, _Inout_ CiDocument& document, _Inout_ Problems& problems)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::Array)
            {
                Report(problems, Kind::BadProfile, Section::Profiles);
                return;
            }

            int32_t index{ -1 };
            for (auto const& item : value.GetArray())
            {
                index++;
                if (document.Profiles.size() >= MaximumCiProfiles)
                {
                    Report(problems, Kind::TooMany, Section::Profiles, index, KeyProfiles);
                    break;
                }

                CiProfile profile{};
                if (!ReadProfile(item, index, profile, problems))
                {
                    Report(problems, Kind::BadProfile, Section::Profiles, index);
                    continue;
                }

                auto const duplicate = std::any_of(document.Profiles.begin(), document.Profiles.end(),
                    [&](auto const& other) { return profile.SameIdAndAddress(other); });

                if (duplicate)
                {
                    Report(problems, Kind::DuplicateProfile, Section::Profiles, index);
                    continue;
                }

                document.Profiles.push_back(std::move(profile));
            }
        }

        void ReadDeviceInfo(_In_ json::IJsonValue const& value, _Inout_ CiDocument& document, _Inout_ Problems& problems)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::Object)
            {
                Report(problems, Kind::BadDeviceInfo, Section::DeviceInfo);
                return;
            }

            auto& info = document.DeviceInfo.emplace();
            for (auto const& entry : value.GetObject())
            {
                auto const key = entry.Key();
                std::string* target{};
                if (key == KeyManufacturer) target = &info.Manufacturer;
                else if (key == KeyFamily) target = &info.Family;
                else if (key == KeyModel) target = &info.Model;
                else if (key == KeyVersion) target = &info.Version;
                else
                {
                    Report(problems, Kind::UnknownKey, Section::DeviceInfo, -1, key);
                    continue;
                }

                auto const text = entry.Value();
                if (text == nullptr || text.ValueType() != json::JsonValueType::String ||
                    text.GetString().size() > MaximumCiDeviceInfoLength || !EncodeUtf8(text.GetString(), *target))
                {
                    Report(problems, Kind::BadDeviceInfo, Section::DeviceInfo, -1, key);
                }
            }
        }

        void ReadResources(
            _In_ json::IJsonValue const& value,
            _Inout_ CiDocument& document,
            _Inout_ Problems& problems,
            _Inout_opt_ CiResourceItems* items)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::Array)
            {
                Report(problems, Kind::BadResource, Section::Resources);
                return;
            }

            int32_t index{ -1 };
            for (auto const& item : value.GetArray())
            {
                index++;
                if (document.Resources.size() >= MaximumCiResources)
                {
                    Report(problems, Kind::TooMany, Section::Resources, index, KeyResources);
                    break;
                }

                if (item == nullptr || item.ValueType() != json::JsonValueType::Object)
                {
                    Report(problems, Kind::BadResource, Section::Resources, index);
                    continue;
                }

                auto const object = item.GetObject();
                for (auto const& entry : object)
                {
                    auto const key = entry.Key();
                    if (key != KeyResource && key != KeyResId && key != KeyData)
                    {
                        Report(problems, Kind::UnknownKey, Section::Resources, index, key);
                    }
                }

                auto const name = object.TryLookup(KeyResource);
                auto const resId = object.TryLookup(KeyResId);
                auto const data = object.TryLookup(KeyData);
                if (!name || name.ValueType() != json::JsonValueType::String || name.GetString().empty() ||
                    !IsPlainName(name.GetString()) || name.GetString() == L"ResourceList" || name.GetString() == L"DeviceInfo")
                {
                    Report(problems, Kind::BadResource, Section::Resources, index, KeyResource);
                    continue;
                }

                if (resId && (resId.ValueType() != json::JsonValueType::String || !IsPlainName(resId.GetString())))
                {
                    Report(problems, Kind::BadResource, Section::Resources, index, KeyResId);
                    continue;
                }

                if (!data)
                {
                    Report(problems, Kind::BadResource, Section::Resources, index, KeyData);
                    continue;
                }

                CiResource resource{};
                resource.Name = winrt::to_string(name.GetString());
                if (resId) resource.ResourceId = winrt::to_string(resId.GetString());
                resource.Json = AsciiJson(data.Stringify());
                if (resource.Json.size() > MaximumCiResourceBytes)
                {
                    Report(problems, Kind::TooLarge, Section::Resources, index);
                    continue;
                }

                auto const duplicate = std::any_of(document.Resources.begin(), document.Resources.end(), [&](auto const& other)
                {
                    return other.Name == resource.Name && other.ResourceId == resource.ResourceId;
                });

                if (duplicate)
                {
                    Report(problems, Kind::DuplicateResource, Section::Resources, index);
                    continue;
                }

                if (items != nullptr)
                {
                    auto& list = items->emplace_back();
                    if (data.ValueType() == json::JsonValueType::Array)
                    {
                        auto& values = list.emplace();
                        for (auto const& element : data.GetArray())
                        {
                            values.push_back(element == nullptr ? std::string{ "null" } : AsciiJson(element.Stringify()));
                        }
                    }
                }

                document.Resources.push_back(std::move(resource));
            }
        }

        // Only reject values here that couldn't be represented faithfully or would require
        // building an oversized array. The reader checks the serialized fields and addresses.
        bool PutProfile(_In_ CiProfile const& profile, _In_ json::JsonArray const& profiles)
        {
            wchar_t const* target{};
            switch (profile.Target)
            {
            case CiProfileTarget::Channel:       target = TargetChannel; break;
            case CiProfileTarget::Group:         target = TargetGroup; break;
            case CiProfileTarget::FunctionBlock: target = TargetFunctionBlock; break;
            default: return false;
            }

            auto const& id = profile.Id;
            json::JsonObject item{};
            item.Insert(KeyId, json::JsonValue::CreateStringValue(
                std::format(L"{:02X} {:02X} {:02X} {:02X} {:02X}", id[0], id[1], id[2], id[3], id[4])));
            if (profile.Name) item.Insert(KeyName, json::JsonValue::CreateStringValue(*profile.Name));
            item.Insert(KeyTarget, json::JsonValue::CreateStringValue(target));

            if (profile.Target == CiProfileTarget::Channel)
            {
                item.Insert(KeyChannel, json::JsonValue::CreateNumberValue(profile.Channel));
                item.Insert(KeyChannels, json::JsonValue::CreateNumberValue(profile.ChannelCount));
            }
            else if (profile.Channel != 0 || profile.ChannelCount != 1)
            {
                return false;
            }

            item.Insert(KeyEnabled, json::JsonValue::CreateBooleanValue(profile.Enabled));
            if (!profile.Details.empty())
            {
                if (profile.Details.size() > MaximumCiProfileDetails) return false;
                json::JsonArray details{};
                for (auto const& detail : profile.Details)
                {
                    if (detail.Data.size() > MaximumCiDetailBytes) return false;
                    json::JsonObject entry{};
                    entry.Insert(KeyTarget, json::JsonValue::CreateNumberValue(detail.Target));
                    json::JsonArray data{};
                    for (auto const byte : detail.Data) data.Append(json::JsonValue::CreateNumberValue(byte));
                    entry.Insert(KeyData, data);
                    details.Append(entry);
                }
                item.Insert(KeyDetails, details);
            }

            profiles.Append(item);
            return true;
        }

        bool PutString(
            _In_ json::JsonObject const& object,
            _In_z_ wchar_t const* key,
            _In_ std::string const& value)
        {
            std::wstring text{};
            if (!TryUtf8ToWide(value, text)) return false;
            object.Insert(key, json::JsonValue::CreateStringValue(text));
            return true;
        }

        bool PutDeviceInfo(_In_ CiDeviceInfo const& info, _In_ json::JsonObject const& root, _Inout_ Problems& problems)
        {
            json::JsonObject object{};
            auto const put = [&](wchar_t const* key, std::string const& value)
            {
                if (value.empty() || PutString(object, key, value)) return true;
                Report(problems, Kind::BadDeviceInfo, Section::DeviceInfo, -1, key);
                return false;
            };

            if (!put(KeyManufacturer, info.Manufacturer) || !put(KeyFamily, info.Family) ||
                !put(KeyModel, info.Model) || !put(KeyVersion, info.Version)) return false;

            root.Insert(KeyDeviceInfo, object);
            return true;
        }

        bool PutResource(_In_ CiResource const& resource, _In_ json::JsonArray const& resources)
        {
            json::JsonObject item{};
            if (!PutString(item, KeyResource, resource.Name) ||
                (!resource.ResourceId.empty() && !PutString(item, KeyResId, resource.ResourceId))) return false;

            std::wstring text{};
            json::JsonValue data{ nullptr };
            if (!TryUtf8ToWide(resource.Json, text) || !TryParseJsonValue(text, data)) return false;

            item.Insert(KeyData, data);
            resources.Append(item);
            return true;
        }
    }

    _Use_decl_annotations_
    std::optional<CiDocument> ReadCiDocument(
        std::string_view bytes,
        std::vector<CiFileProblem>& problems,
        CiResourceItems* items) noexcept
    {
        problems.clear();
        if (items != nullptr) items->clear();
        try
        {
            if (bytes.size() > MaximumCiFileBytes)
            {
                Report(problems, Kind::TooLarge);
                return std::nullopt;
            }

            std::wstring text{};
            json::JsonObject root{ nullptr };
            if (!TryUtf8ToWide(WithoutUtf8ByteOrderMark(bytes), text) || !TryParseJsonObject(text, root))
            {
                Report(problems, Kind::NotJson);
                return std::nullopt;
            }

            CiDocument document{};
            for (auto const& entry : root)
            {
                auto const key = entry.Key();
                if (key == KeyProfiles) ReadProfiles(entry.Value(), document, problems);
                else if (key == KeyDeviceInfo) ReadDeviceInfo(entry.Value(), document, problems);
                else if (key == KeyResources) ReadResources(entry.Value(), document, problems, items);
                else Report(problems, Kind::UnknownKey, Section::File, -1, key);
            }

            return document;
        }
        catch (...)
        {
            if (items != nullptr) items->clear();
            ReadFailed(problems);
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    bool ValidateCiDocument(std::wstring_view text, std::string& bytes, std::vector<CiFileProblem>& problems) noexcept
    {
        bytes.clear();
        problems.clear();
        try
        {
            if (text.size() > MaximumCiFileBytes)
            {
                Report(problems, Kind::TooLarge);
                return false;
            }

            std::string encoded{};
            if (!EncodeUtf8(text, encoded))
            {
                Report(problems, Kind::NotJson);
                return false;
            }

            auto const document = ReadCiDocument(encoded, problems);
            if (!document || !problems.empty()) return false;

            if (!document->HasProfiles() && !document->HasProperties())
            {
                Report(problems, Kind::Empty);
                return false;
            }

            bytes = std::move(encoded);
            return true;
        }
        catch (...)
        {
            ReadFailed(problems);
            return false;
        }
    }

    _Use_decl_annotations_
    bool WriteCiDocument(CiDocument const& document, std::string& bytes, std::vector<CiFileProblem>& problems) noexcept
    {
        bytes.clear();
        problems.clear();
        try
        {
            if (document.Profiles.size() > MaximumCiProfiles)
            {
                Report(problems, Kind::TooMany, Section::Profiles, static_cast<int32_t>(MaximumCiProfiles), KeyProfiles);
                return false;
            }

            if (document.Resources.size() > MaximumCiResources)
            {
                Report(problems, Kind::TooMany, Section::Resources, static_cast<int32_t>(MaximumCiResources), KeyResources);
                return false;
            }

            json::JsonObject root{};
            if (!document.Profiles.empty())
            {
                json::JsonArray profiles{};
                for (auto const& profile : document.Profiles)
                {
                    if (!PutProfile(profile, profiles))
                    {
                        Report(problems, Kind::BadProfile, Section::Profiles, static_cast<int32_t>(profiles.Size()));
                        return false;
                    }
                }
                root.Insert(KeyProfiles, profiles);
            }

            if (document.DeviceInfo && !PutDeviceInfo(*document.DeviceInfo, root, problems)) return false;

            if (!document.Resources.empty())
            {
                json::JsonArray resources{};
                for (auto const& resource : document.Resources)
                {
                    if (!PutResource(resource, resources))
                    {
                        Report(problems, Kind::BadResource, Section::Resources, static_cast<int32_t>(resources.Size()));
                        return false;
                    }
                }
                root.Insert(KeyResources, resources);
            }

            return ValidateCiDocument(root.Stringify(), bytes, problems);
        }
        catch (...)
        {
            ReadFailed(problems);
            return false;
        }
    }
}
