// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Settings values: what each setting is now, kept per PC in the app's settings file, or held by
// another part of the app through a binding (a setting whose value lives in some other file).
// Plain C++.
//
// Set applies a value with no undo. People, macros, and scripts should change settings through
// the app's commands, which put each change on its undo stack.
//
// The settings file:
//   { "format": 1, "values": { "editing.snapToGrid": false, "editing.gridSize": 4 } }
// Values for ids this version doesn't know are kept and written back, so a newer version's survive.

#pragma once

#include <sal.h>

#include "SettingsCatalog.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace settingskit
{
    // Another part of the app keeps this setting: get reads it, set applies it there.
    struct Binding
    {
        std::function<commandkit::Value()> get;
        std::function<void(commandkit::Value const&)> set;
    };

    class Store
    {
    public:
        explicit Store(_In_ Catalog const& catalog) noexcept : m_catalog(catalog) {}

        Catalog const& GetCatalog() const noexcept { return m_catalog; }

        // The value now: the binding's, the kept one, or the default.
        commandkit::Value Get(_In_ std::wstring const& id) const;
        bool IsDefault(_In_ std::wstring const& id) const;

        // Applies a value that Coerce already checked. Calls the listeners when it changed.
        void Set(_In_ std::wstring const& id, _In_ commandkit::Value const& value);
        void Reset(_In_ std::wstring const& id);

        void Bind(_In_ std::wstring const& id, _In_ Binding binding);

        // Something changed a bound setting behind the store's back (its file edited by hand):
        // tells the listeners so the Settings window shows it.
        void NotifyChanged(_In_ std::wstring const& id);

        // Called with the id after each change. The number removes the listener.
        int AddListener(_In_ std::function<void(std::wstring const& id)> listener);
        void RemoveListener(_In_ int token);

        void SetFile(_In_ std::filesystem::path file) noexcept { m_file = std::move(file); }
        std::filesystem::path const& File() const noexcept { return m_file; }

        // A missing file is all defaults. False when the file is there but can't be read.
        bool Load(_Inout_opt_ std::wstring* error = nullptr);
        bool Save() const;

        std::wstring ToJson() const;
        bool FromJson(_In_ std::wstring_view json, _Inout_opt_ std::wstring* error = nullptr);

    private:
        void Changed(_In_ std::wstring const& id);

        Catalog const& m_catalog;
        std::map<std::wstring, commandkit::Value> m_values; // by id as the catalog has it
        std::map<std::wstring, std::wstring> m_unknown;     // ids nobody knows, as JSON text
        std::map<std::wstring, Binding> m_bindings;
        std::vector<std::pair<int, std::function<void(std::wstring const&)>>> m_listeners;
        int m_next = 1;
        std::filesystem::path m_file;
    };
}
