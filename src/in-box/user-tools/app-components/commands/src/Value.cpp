// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "Value.h"

namespace commandkit
{
    namespace
    {
        std::wstring const emptyText;
        Ref const emptyRef;
        List const emptyList;
        Record const emptyRecord;
        Value const nothing;
    }

    _Use_decl_annotations_
    bool SameName(std::wstring_view a, std::wstring_view b)
    {
        return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
    }

    _Use_decl_annotations_
    Value const* FindField(Record const& record, std::wstring_view name)
    {
        for (auto const& [key, value] : record)
        {
            if (SameName(key, name))
            {
                return &value;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    void SetField(Record& record, std::wstring_view name, Value value)
    {
        for (auto& [key, existing] : record)
        {
            if (SameName(key, name))
            {
                existing = std::move(value);
                return;
            }
        }

        record.emplace_back(std::wstring(name), std::move(value));
    }

    _Use_decl_annotations_
    bool RemoveField(Record& record, std::wstring_view name)
    {
        auto found = std::find_if(record.begin(), record.end(), [&](auto const& field) { return SameName(field.first, name); });

        if (found == record.end())
        {
            return false;
        }

        record.erase(found);
        return true;
    }

    bool Value::AsBool() const
    {
        auto v = std::get_if<bool>(&m_v);
        return v && *v;
    }

    int64_t Value::AsInt() const
    {
        auto v = std::get_if<int64_t>(&m_v);
        return v ? *v : 0;
    }

    double Value::AsNumber() const
    {
        if (auto v = std::get_if<double>(&m_v))
        {
            return *v;
        }

        return static_cast<double>(AsInt());
    }

    std::wstring const& Value::AsText() const
    {
        auto v = std::get_if<std::wstring>(&m_v);
        return v ? *v : emptyText;
    }

    Ref const& Value::AsRef() const
    {
        auto v = std::get_if<Ref>(&m_v);
        return v ? *v : emptyRef;
    }

    List const& Value::AsList() const
    {
        auto v = std::get_if<std::shared_ptr<List>>(&m_v);
        return v && *v ? **v : emptyList;
    }

    Record const& Value::AsRecord() const
    {
        auto v = std::get_if<std::shared_ptr<Record>>(&m_v);
        return v && *v ? **v : emptyRecord;
    }

    _Use_decl_annotations_
    Value const& Value::Field(std::wstring_view name) const
    {
        auto found = FindField(AsRecord(), name);
        return found ? *found : nothing;
    }

    std::wstring Value::Describe() const
    {
        switch (GetKind())
        {
        case Kind::Nothing:
            return L"nothing";
        case Kind::Bool:
            return AsBool() ? L"Yes" : L"No";
        case Kind::Int:
            return std::to_wstring(AsInt());
        case Kind::Number:
        {
            // Shortest text that reads back as the same number.
            wchar_t buffer[64]{};
            auto result = std::to_chars(reinterpret_cast<char*>(buffer), reinterpret_cast<char*>(buffer) + 32, AsNumber());
            std::string narrow(reinterpret_cast<char*>(buffer), result.ptr);

            // to_chars writes only ASCII (digits, sign, '.', 'e', "inf", "nan"), so each byte widens exactly.
            return std::wstring(narrow.begin(), narrow.end());
        }
        case Kind::Text:
            return L"\"" + AsText() + L"\"";
        case Kind::Ref:
            return AsRef().kind + L":" + AsRef().id;
        case Kind::List:
        {
            std::wstring out = L"(";

            for (size_t i = 0; i < AsList().size(); i++)
            {
                out += (i ? L", " : L"") + AsList()[i].Describe();
            }

            return out + L")";
        }
        case Kind::Record:
        {
            std::wstring out = L"{";

            for (size_t i = 0; i < AsRecord().size(); i++)
            {
                out += (i ? L", " : L"") + AsRecord()[i].first + L"=" + AsRecord()[i].second.Describe();
            }

            return out + L"}";
        }
        }

        return {};
    }

    _Use_decl_annotations_
    bool Value::operator==(Value const& other) const
    {
        if (GetKind() != other.GetKind())
        {
            return false;
        }

        switch (GetKind())
        {
        case Kind::List:
            return AsList() == other.AsList();
        case Kind::Record:
        {
            auto const& a = AsRecord();
            auto const& b = other.AsRecord();

            if (a.size() != b.size())
            {
                return false;
            }

            for (size_t i = 0; i < a.size(); i++)
            {
                if (!SameName(a[i].first, b[i].first) || !(a[i].second == b[i].second))
                {
                    return false;
                }
            }

            return true;
        }
        default:
            return m_v == other.m_v;
        }
    }
}
