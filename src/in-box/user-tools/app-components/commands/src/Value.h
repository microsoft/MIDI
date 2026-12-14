// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A value that a command takes or gives back: an answer to a prompt, an argument from a command
// line or a script, or a command's result. Plain C++, so commands, a command line, and scripts
// can all pass the same thing.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace commandkit
{
    class Value;

    // Something in the app, by reference: a track, a clip, a pane, a set of notes. kind is a short
    // word like "track" or "pane"; id is the app's own id for it, as text.
    struct Ref
    {
        std::wstring kind;
        std::wstring id;

        bool operator==(Ref const&) const = default;
    };

    using List = std::vector<Value>;

    // Named values in the order they were added. Names are compared without regard to case.
    using Record = std::vector<std::pair<std::wstring, Value>>;

    class Value
    {
    public:
        enum class Kind
        {
            Nothing,
            Bool,
            Int,
            Number,
            Text,
            Ref,
            List,
            Record,
        };

        Value() = default;
        Value(_In_ bool v) : m_v(v) {}
        Value(_In_ int v) : m_v(static_cast<int64_t>(v)) {}
        Value(_In_ int64_t v) : m_v(v) {}
        Value(_In_ double v) : m_v(v) {}
        Value(_In_ wchar_t const* v) : m_v(std::wstring(v)) {}
        Value(_In_ std::wstring v) : m_v(std::move(v)) {}
        Value(_In_ std::wstring_view v) : m_v(std::wstring(v)) {}
        Value(_In_ Ref v) : m_v(std::move(v)) {}
        Value(_In_ List v) : m_v(std::make_shared<List>(std::move(v))) {}
        Value(_In_ Record v) : m_v(std::make_shared<Record>(std::move(v))) {}

        Kind GetKind() const { return static_cast<Kind>(m_v.index()); }
        bool IsNothing() const { return GetKind() == Kind::Nothing; }

        // These give the value if it's that kind, and otherwise a plain empty value (false, 0,
        // empty text, an empty list). AsNumber also reads an Int.
        bool AsBool() const;
        int64_t AsInt() const;
        double AsNumber() const;
        std::wstring const& AsText() const;
        Ref const& AsRef() const;
        List const& AsList() const;
        Record const& AsRecord() const;

        // A record's field, or Nothing.
        Value const& Field(_In_ std::wstring_view name) const;

        // For messages and tests, like "12", "Yes", "\"Piano\"", "track:7", "(1, 2)". The
        // command line has its own printer that quotes text when the line needs it.
        std::wstring Describe() const;

        bool operator==(_In_ Value const& other) const;

    private:
        std::variant<std::monostate, bool, int64_t, double, std::wstring, Ref, std::shared_ptr<List>, std::shared_ptr<Record>> m_v;
    };

    // A record's field by name without regard to case, or null.
    Value const* FindField(_In_ Record const& record, _In_ std::wstring_view name);
    void SetField(_Inout_ Record& record, _In_ std::wstring_view name, _In_ Value value);
    bool RemoveField(_Inout_ Record& record, _In_ std::wstring_view name);

    bool SameName(_In_ std::wstring_view a, _In_ std::wstring_view b);
}
