// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <format>
#include <regex>
#include <set>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

#include "MidiSysExIdList.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp
{
    namespace
    {
        constexpr size_t MinimumRows{ 100 };

        std::wstring StripTags(std::wstring_view text)
        {
            std::wstring output{};
            bool inTag{ false };

            for (auto const c : text)
            {
                if (c == L'<') inTag = true;
                else if (c == L'>') inTag = false;
                else if (!inTag) output.push_back(c);
            }

            return output;
        }

        std::wstring DecodeEntities(std::wstring const& text)
        {
            std::wstring output{};
            output.reserve(text.size());

            for (size_t i = 0; i < text.size(); i++)
            {
                if (text[i] != L'&')
                {
                    output.push_back(text[i]);
                    continue;
                }

                auto const end = text.find(L';', i);

                if (end == std::wstring::npos || end - i > 10)
                {
                    output.push_back(text[i]);
                    continue;
                }

                auto const entity = text.substr(i + 1, end - i - 1);
                wchar_t decoded{ 0 };

                if (entity == L"amp") decoded = L'&';
                else if (entity == L"lt") decoded = L'<';
                else if (entity == L"gt") decoded = L'>';
                else if (entity == L"quot") decoded = L'"';
                else if (entity == L"apos" || entity == L"#39") decoded = L'\'';
                else if (entity == L"nbsp") decoded = L' ';
                else if (entity.size() > 1 && entity[0] == L'#')
                {
                    try
                    {
                        auto const value = (entity[1] == L'x' || entity[1] == L'X') ? std::stoul(entity.substr(2), nullptr, 16) : std::stoul(entity.substr(1));
                        decoded = value <= 0xFFFF ? static_cast<wchar_t>(value) : L'?';
                    }
                    catch (...)
                    {
                    }
                }

                if (decoded == 0)
                {
                    output.push_back(text[i]);
                    continue;
                }

                output.push_back(decoded);
                i = end;
            }

            return output;
        }

        std::wstring Trim(std::wstring text)
        {
            std::wstring output{};
            bool space{ false };

            for (auto const c : text)
            {
                if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n')
                {
                    space = !output.empty();
                    continue;
                }

                if (space)
                {
                    output.push_back(L' ');
                    space = false;
                }

                output.push_back(c);
            }

            return output;
        }
    }

    _Use_decl_annotations_
    bool ParseSysExIdTable(std::wstring_view html, std::vector<SysExIdEntry>& entries) noexcept
    {
        entries.clear();

        try
        {
            std::wregex const row{ LR"(<tr[^>]*>\s*<td[^>]*>([\s\S]*?)</td>\s*<td[^>]*>([\s\S]*?)</td>\s*</tr>)" };
            std::wregex const id{ LR"(^([0-9A-Fa-f]{2})H(\s+([0-9A-Fa-f]{2})H\s+([0-9A-Fa-f]{2})H)?$)" };

            std::set<std::wstring> seen{};
            std::wstring const text{ html };

            for (auto match = std::wsregex_iterator(text.begin(), text.end(), row); match != std::wsregex_iterator(); ++match)
            {
                auto const idText = Trim(StripTags((*match)[1].str()));
                auto const name = Trim(DecodeEntities(StripTags((*match)[2].str())));

                std::wsmatch parts{};

                if (!std::regex_match(idText, parts, id))
                {
                    continue;
                }

                std::wstring key = parts[2].matched
                    ? parts[1].str() + L" " + parts[3].str() + L" " + parts[4].str()
                    : parts[1].str();

                for (auto& c : key)
                {
                    c = static_cast<wchar_t>(::towupper(c));
                }

                if (name.empty() || name.front() == L'[' || name == L"Reserved" || key == L"00" || !seen.insert(key).second)
                {
                    continue;
                }

                entries.push_back(SysExIdEntry{ std::move(key), name });
            }

            if (entries.size() >= MinimumRows)
            {
                return true;
            }
        }
        catch (...)
        {
        }

        entries.clear();
        return false;
    }

    _Use_decl_annotations_
    std::wstring SysExIdListToJson(std::vector<SysExIdEntry> const& entries, std::wstring_view source, std::wstring_view retrieved)
    {
        json::JsonArray list{};

        for (auto const& entry : entries)
        {
            json::JsonObject item{};
            item.Insert(L"id", json::JsonValue::CreateStringValue(entry.Id));
            item.Insert(L"name", json::JsonValue::CreateStringValue(entry.Name));
            list.Append(item);
        }

        json::JsonObject root{};
        root.Insert(L"listFormat", json::JsonValue::CreateNumberValue(1));
        root.Insert(L"source", json::JsonValue::CreateStringValue(source));
        root.Insert(L"retrieved", json::JsonValue::CreateStringValue(retrieved));
        root.Insert(L"manufacturers", list);

        return std::wstring{ root.Stringify() };
    }

    _Use_decl_annotations_
    bool MidiSysExIdList::Load(std::wstring_view text) noexcept
    {
        try
        {
            json::JsonObject root{ nullptr };

            if (!json::JsonObject::TryParse(winrt::hstring{ text }, root) || root.GetNamedNumber(L"listFormat", 0) != 1)
            {
                return false;
            }

            std::map<std::wstring, std::wstring, std::less<>> names{};

            for (auto const& item : root.GetNamedArray(L"manufacturers", json::JsonArray{}))
            {
                if (item.ValueType() != json::JsonValueType::Object)
                {
                    continue;
                }

                auto const entry = item.GetObject();
                std::wstring const id{ entry.GetNamedString(L"id", L"") };
                std::wstring const name{ entry.GetNamedString(L"name", L"") };

                if (!id.empty() && !name.empty())
                {
                    names[id] = name;
                }
            }

            if (names.empty())
            {
                return false;
            }

            m_names = std::move(names);
            m_retrieved = root.GetNamedString(L"retrieved", L"");
            return true;
        }
        catch (...)
        {
        }

        return false;
    }

    _Use_decl_annotations_
    std::wstring MidiSysExIdList::NameFor(std::span<uint8_t const> manufacturer) const noexcept
    {
        try
        {
            if (manufacturer.empty())
            {
                return {};
            }

            auto const key = manufacturer[0] != 0 || manufacturer.size() < 3
                ? std::format(L"{:02X}", manufacturer[0])
                : std::format(L"{:02X} {:02X} {:02X}", manufacturer[0], manufacturer[1], manufacturer[2]);

            auto const found = m_names.find(key);
            return found == m_names.end() ? std::wstring{} : found->second;
        }
        catch (...)
        {
        }

        return {};
    }
}
