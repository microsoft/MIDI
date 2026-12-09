// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The overrides file: the user's shortcut changes as JSON, and reading and writing it as UTF-8.
// See CommandRegistry.h for the format.

#include "pch.h"
#include "CommandRegistry.h"
#include "CommandKitText.h"

#include <fstream>
#include <iterator>

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

namespace fs = std::filesystem;

namespace commandkit
{
    namespace
    {
        constexpr double Format = 1;

        std::wstring Quote(_In_ std::wstring const& text)
        {
            return std::wstring(JsonValue::CreateStringValue(text).Stringify());
        }

        void SetError(_Out_opt_ std::wstring* error, _In_ std::wstring text)
        {
            if (error)
            {
                *error = std::move(text);
            }
        }
    }

    std::wstring CommandRegistry::OverridesToJson() const
    {
        // Written by hand so the ids come out sorted, one per line, which is easy to read and
        // compare.
        std::map<std::wstring, std::vector<std::wstring>> all = m_unreadable;

        for (auto const& [id, shortcuts] : m_overrides)
        {
            auto& texts = all[id];

            for (auto const& shortcut : shortcuts)
            {
                texts.push_back(ToText(shortcut));
            }
        }

        std::wstring json = L"{\n  \"format\": 1,\n  \"overrides\": {";
        bool firstId = true;

        for (auto const& [id, texts] : all)
        {
            json += firstId ? L"\n    " : L",\n    ";
            json += Quote(id) + L": [";
            firstId = false;

            for (size_t i = 0; i < texts.size(); i++)
            {
                json += (i > 0 ? L", " : L"") + Quote(texts[i]);
            }

            json += L"]";
        }

        json += all.empty() ? L"}\n}\n" : L"\n  }\n}\n";
        return json;
    }

    _Use_decl_annotations_
    bool CommandRegistry::LoadOverrides(std::wstring_view json, std::wstring* error)
    {
        JsonObject root{ nullptr };

        if (!JsonObject::TryParse(winrt::hstring(json), root))
        {
            SetError(error, text::Get(L"FileNotJson"));
            return false;
        }

        auto format = root.GetNamedNumber(L"format", 0);

        if (format != Format)
        {
            SetError(error, text::Get(format > Format ? L"FileTooNew" : L"FileNoFormat"));
            return false;
        }

        if (!root.HasKey(L"overrides") || root.GetNamedValue(L"overrides").ValueType() != JsonValueType::Object)
        {
            SetError(error, text::Get(L"FileNoOverrides"));
            return false;
        }

        std::map<std::wstring, std::vector<Shortcut>> overrides;
        std::map<std::wstring, std::vector<std::wstring>> unreadable;

        for (auto const& pair : root.GetNamedObject(L"overrides"))
        {
            std::wstring id = pair.Key().c_str();

            if (pair.Value().ValueType() != JsonValueType::Array)
            {
                SetError(error, text::Format(L"FileShortcutsNotList", { id }));
                return false;
            }

            std::vector<Shortcut> shortcuts;
            std::vector<std::wstring> texts;
            bool readable = true;

            for (auto const& value : pair.Value().GetArray())
            {
                if (value.ValueType() != JsonValueType::String)
                {
                    SetError(error, text::Format(L"FileShortcutNotText", { id }));
                    return false;
                }

                texts.emplace_back(value.GetString().c_str());
                auto shortcut = ParseShortcut(texts.back());
                readable = readable && shortcut.has_value();

                if (shortcut)
                {
                    shortcuts.push_back(std::move(*shortcut));
                }
            }

            // Keys this version doesn't know (from a newer one, say) are kept as text and left
            // alone, so saving doesn't lose them. The command uses its defaults meanwhile.
            if (readable)
            {
                overrides[id] = std::move(shortcuts);
            }
            else
            {
                unreadable[id] = std::move(texts);
            }
        }

        m_overrides = std::move(overrides);
        m_unreadable = std::move(unreadable);
        NotifyOverrides();
        return true;
    }

    _Use_decl_annotations_
    bool CommandRegistry::SaveOverridesFile(fs::path const& path, std::wstring* error) const
    {
        auto text = OverridesToJson();
        int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string bytes(static_cast<size_t>(std::max(length, 0)), '\0');

        if (length > 0)
        {
            WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), length, nullptr, nullptr);
        }

        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);

        // Write next to the file, then swap it in, so a crash never leaves half a file.
        fs::path temp = path;
        temp += L".tmp";

        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));

            if (!file)
            {
                SetError(error, text::Get(L"FileCouldntWrite"));
                return false;
            }
        }

        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            SetError(error, text::Get(L"FileCouldntReplace"));
            return false;
        }

        return true;
    }

    _Use_decl_annotations_
    bool CommandRegistry::LoadOverridesFile(fs::path const& path, std::wstring* error)
    {
        std::error_code ec;
        auto const found = fs::exists(path, ec);

        // Only a file that's really not there means nobody has changed a shortcut yet. When the
        // check itself fails, there may be changes there, so nothing is cleared.
        if (ec)
        {
            SetError(error, text::Get(L"FileCouldntOpen"));
            return false;
        }

        if (!found)
        {
            return true;
        }

        std::ifstream file(path, std::ios::binary);

        if (!file)
        {
            SetError(error, text::Get(L"FileCouldntOpen"));
            return false;
        }

        std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
        {
            bytes.erase(0, 3);
        }

        std::wstring text;

        if (!bytes.empty())
        {
            int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);

            if (length <= 0)
            {
                SetError(error, text::Get(L"FileNotUtf8"));
                return false;
            }

            text.resize(static_cast<size_t>(length));
            MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), length);
        }

        return LoadOverrides(text, error);
    }
}
