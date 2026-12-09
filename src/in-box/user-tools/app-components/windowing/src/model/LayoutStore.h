// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Layout files on disk: stock layouts that ship with the app (read-only), the user's own
// layouts (one JSON file each, so they can be copied or shared), and the arrangement the app
// had when it last closed.

#pragma once

#include "DockLayout.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace docking
{
    struct LayoutEntry
    {
        std::wstring name;
        std::filesystem::path path;
        bool stock = false;
        int order = 0;
    };

    class LayoutStore
    {
    public:
        LayoutStore(_In_ std::filesystem::path stockFolder, _In_ std::filesystem::path userFolder);

        // Stock layouts first (by their "order", then name), then the user's (by name).
        std::vector<LayoutEntry> List() const;
        std::optional<LayoutEntry> FindByName(_In_ std::wstring const& name) const;

        std::optional<Layout> Load(_In_ LayoutEntry const& entry, _Out_opt_ std::wstring* error = nullptr) const;

        // Saves to the user's folder. A user layout with the same name is replaced; a stock
        // layout's name can't be used.
        std::optional<LayoutEntry> Save(_In_ std::wstring const& name, _In_ Layout const& layout, _Out_opt_ std::wstring* error = nullptr);
        bool Delete(_In_ LayoutEntry const& entry);
        std::optional<LayoutEntry> Rename(_In_ LayoutEntry const& entry, _In_ std::wstring const& newName, _Out_opt_ std::wstring* error = nullptr);

        std::optional<Layout> LoadLast() const;
        bool SaveLast(_In_ Layout const& layout);

        std::filesystem::path const& StockFolder() const { return m_stock; }
        std::filesystem::path const& UserFolder() const { return m_user; }

        // A file name for a layout name: characters Windows doesn't allow become "-".
        static std::wstring FileNameFor(_In_ std::wstring const& name);

    private:
        std::filesystem::path m_stock;
        std::filesystem::path m_user;
    };

    std::optional<std::wstring> ReadUtf8File(_In_ std::filesystem::path const& path);
    // Each write owns an exclusively created adjacent temporary file. Write/flush/replace failures
    // are logged and leave the destination unchanged; cleanup never deletes another writer's file.
    bool WriteUtf8File(_In_ std::filesystem::path const& path, _In_ std::wstring const& text);
}
