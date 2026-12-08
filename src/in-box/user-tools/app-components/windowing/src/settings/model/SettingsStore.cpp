// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "SettingsStore.h"
#include "SettingsText.h"

using commandkit::Value;
namespace json = winrt::Windows::Data::Json;

namespace settingskit
{
    namespace
    {
        json::IJsonValue ToJsonValue(_In_ Value const& value)
        {
            switch (value.GetKind())
            {
            case Value::Kind::Bool:
                return json::JsonValue::CreateBooleanValue(value.AsBool());
            case Value::Kind::Int:
            case Value::Kind::Number:
                return json::JsonValue::CreateNumberValue(value.AsNumber());
            default:
                return json::JsonValue::CreateStringValue(value.GetKind() == Value::Kind::Text ? value.AsText() : value.Describe());
            }
        }

        Value FromJsonValue(_In_ json::IJsonValue const& value, _In_opt_ Setting const* setting)
        {
            switch (value.ValueType())
            {
            case json::JsonValueType::Boolean:
                return Value(value.GetBoolean());
            case json::JsonValueType::Number:
            {
                double number = value.GetNumber();
                bool whole = std::abs(number - std::round(number)) < 1e-9;

                if (setting && setting->kind == Kind::Number && setting->step < 1)
                {
                    return Value(number);
                }

                return whole ? Value(static_cast<int64_t>(std::llround(number))) : Value(number);
            }
            case json::JsonValueType::String:
                return Value(std::wstring(value.GetString()));
            default:
                return {};
            }
        }

        std::optional<std::wstring> ReadUtf8(_In_ std::filesystem::path const& path)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

            if (file == INVALID_HANDLE_VALUE)
            {
                return std::nullopt;
            }

            std::string bytes;
            LARGE_INTEGER size{};

            if (GetFileSizeEx(file, &size) && size.QuadPart < 16 * 1024 * 1024)
            {
                bytes.resize(static_cast<size_t>(size.QuadPart));
                DWORD read = 0;

                if (!bytes.empty() && !ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr))
                {
                    bytes.clear();
                }

                bytes.resize(read);
            }

            CloseHandle(file);

            if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
            {
                bytes.erase(0, 3);
            }

            std::wstring text(MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0), L'\0');

            if (!text.empty())
            {
                MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), static_cast<int>(text.size()));
            }

            return text;
        }

        bool WriteUtf8(_In_ std::filesystem::path const& path, _In_ std::wstring const& text)
        {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            std::string bytes(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr), '\0');

            if (!bytes.empty())
            {
                WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), static_cast<int>(bytes.size()), nullptr, nullptr);
            }

            // Written beside, then moved over, so a crash mid-write never leaves half a file.
            auto temp = path;
            temp += L".tmp";
            HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

            if (file == INVALID_HANDLE_VALUE)
            {
                return false;
            }

            DWORD written = 0;
            bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
            CloseHandle(file);
            return ok && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }

    _Use_decl_annotations_
    Value Store::Get(std::wstring const& id) const
    {
        auto setting = m_catalog.Find(id);
        auto key = setting ? setting->id : id;

        if (auto bound = m_bindings.find(key); bound != m_bindings.end() && bound->second.get)
        {
            return bound->second.get();
        }

        if (auto kept = m_values.find(key); kept != m_values.end())
        {
            return kept->second;
        }

        return setting ? setting->defaultValue : Value{};
    }

    _Use_decl_annotations_
    bool Store::IsDefault(std::wstring const& id) const
    {
        auto setting = m_catalog.Find(id);
        return !setting || Get(id) == setting->defaultValue;
    }

    _Use_decl_annotations_
    void Store::Set(std::wstring const& id, Value const& value)
    {
        auto setting = m_catalog.Find(id);

        if (!setting)
        {
            return;
        }

        if (Get(setting->id) == value)
        {
            return;
        }

        if (auto bound = m_bindings.find(setting->id); bound != m_bindings.end() && bound->second.set)
        {
            bound->second.set(value);
        }
        else if (value == setting->defaultValue)
        {
            m_values.erase(setting->id);
        }
        else
        {
            m_values[setting->id] = value;
        }

        Changed(setting->id);
    }

    _Use_decl_annotations_
    void Store::Reset(std::wstring const& id)
    {
        if (auto setting = m_catalog.Find(id))
        {
            Set(setting->id, setting->defaultValue);
        }
    }

    _Use_decl_annotations_
    void Store::Bind(std::wstring const& id, Binding binding)
    {
        m_bindings[id] = std::move(binding);
        m_values.erase(id);
    }

    _Use_decl_annotations_
    void Store::NotifyChanged(std::wstring const& id)
    {
        Changed(id);
    }

    _Use_decl_annotations_
    int Store::AddListener(std::function<void(std::wstring const&)> listener)
    {
        int token = m_next++;
        m_listeners.emplace_back(token, std::move(listener));
        return token;
    }

    _Use_decl_annotations_
    void Store::RemoveListener(int token)
    {
        std::erase_if(m_listeners, [token](auto const& item) { return item.first == token; });
    }

    _Use_decl_annotations_
    void Store::Changed(std::wstring const& id)
    {
        // A copy: a listener may add or remove listeners.
        auto listeners = m_listeners;

        for (auto const& [token, listener] : listeners)
        {
            listener(id);
        }
    }

    std::wstring Store::ToJson() const
    {
        json::JsonObject values;

        for (auto const& [id, value] : m_values)
        {
            values.SetNamedValue(id, ToJsonValue(value));
        }

        for (auto const& [id, text] : m_unknown)
        {
            json::JsonValue kept{ nullptr };

            if (json::JsonValue::TryParse(text, kept))
            {
                values.SetNamedValue(id, kept);
            }
        }

        json::JsonObject root;
        root.SetNamedValue(L"format", json::JsonValue::CreateNumberValue(1));
        root.SetNamedValue(L"values", values);
        return std::wstring(root.Stringify());
    }

    _Use_decl_annotations_
    bool Store::FromJson(std::wstring_view source, std::wstring* error)
    {
        json::JsonObject root{ nullptr };

        if (!json::JsonObject::TryParse(source, root))
        {
            if (error)
            {
                *error = text::Get(L"NotJson");
            }

            return false;
        }

        std::map<std::wstring, Value> values;
        std::map<std::wstring, std::wstring> unknown;

        if (auto found = root.TryLookup(L"values"); found && found.ValueType() == json::JsonValueType::Object)
        {
            for (auto const& pair : found.GetObject())
            {
                std::wstring id(pair.Key());
                auto setting = m_catalog.Find(id);

                if (!setting)
                {
                    unknown[id] = std::wstring(pair.Value().Stringify());
                    continue;
                }

                // A kept value the setting no longer takes (a list that changed) falls back to its default.
                std::wstring why;
                auto value = Coerce(*setting, FromJsonValue(pair.Value(), setting), why);

                if (!value.IsNothing() && !m_bindings.contains(setting->id))
                {
                    values[setting->id] = value;
                }
            }
        }

        m_values = std::move(values);
        m_unknown = std::move(unknown);
        return true;
    }

    _Use_decl_annotations_
    bool Store::Load(std::wstring* error)
    {
        if (m_file.empty())
        {
            return true;
        }

        std::error_code ec;

        if (!std::filesystem::exists(m_file, ec))
        {
            return true;
        }

        auto contents = ReadUtf8(m_file);

        if (!contents)
        {
            if (error)
            {
                *error = text::Get(L"CouldntRead");
            }

            return false;
        }

        return FromJson(*contents, error);
    }

    bool Store::Save() const
    {
        return m_file.empty() || WriteUtf8(m_file, ToJson());
    }
}
