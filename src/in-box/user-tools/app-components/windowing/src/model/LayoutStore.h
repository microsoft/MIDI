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

    // What ReadLast found in the last-arrangement file.
    enum class LastLayoutStatus
    {
        // The file system reported that the file or its folder doesn't exist.
        Missing,
        // The file holds a layout this version reads. LastLayout::layout has it.
        Loaded,
        // The file exists but couldn't be opened or read: access denied, a sharing violation, a
        // folder with the file's name, an I/O error, a file too large to read, or any open failure
        // other than not found.
        Unreadable,
        // The file was read but isn't a layout: it's empty, isn't UTF-8 or JSON, its "format" is
        // missing or less than 1, or the layout inside it is rejected.
        Invalid,
        // The file's "format" number is newer than LayoutFormat.
        Unsupported,
    };

    struct LastLayout
    {
        LastLayoutStatus status = LastLayoutStatus::Missing;
        // Set only when status is Loaded.
        std::optional<Layout> layout;
        // Why the file wasn't used, for logs. Empty for Missing and Loaded.
        std::wstring error;
    };

    class LayoutStore
    {
    public:
        LayoutStore(_In_ std::filesystem::path stockFolder, _In_ std::filesystem::path userFolder);

        // Stock layouts first (by their "order", then name), then the user's (by name). Files
        // that can't be read or aren't layouts, including ones with a value of the wrong JSON
        // type, are left out.
        std::vector<LayoutEntry> List() const;
        std::optional<LayoutEntry> FindByName(_In_ std::wstring const& name) const;

        // Nothing, with the reason in error, when the file can't be read or isn't a layout.
        std::optional<Layout> Load(_In_ LayoutEntry const& entry, _Out_opt_ std::wstring* error = nullptr) const;

        // Saves to the user's folder. A user layout with the same name is replaced; a stock
        // layout's name can't be used. It doesn't keep where closed panes were or where panes last
        // floated: those belong to the arrangement in use (SaveLast), not to a named layout.
        std::optional<LayoutEntry> Save(_In_ std::wstring const& name, _In_ Layout const& layout, _Out_opt_ std::wstring* error = nullptr);
        bool Delete(_In_ LayoutEntry const& entry);
        std::optional<LayoutEntry> Rename(_In_ LayoutEntry const& entry, _In_ std::wstring const& newName, _Out_opt_ std::wstring* error = nullptr);

        // The arrangement the app had when it last closed, or nothing when the file is missing or
        // can't be used for any reason. ReadLast tells those reasons apart.
        std::optional<Layout> LoadLast() const;

        // Reads the last-arrangement file and says what it found. The result is a snapshot from
        // the time of the call; the file isn't watched afterward. ReadLast never changes or
        // deletes the file.
        //
        // Turn on automatic SaveLast calls only after Missing or Loaded. After Unreadable,
        // Invalid or Unsupported, start from the default layout and don't call SaveLast for the
        // rest of that run, so a file the app can't read, or one a newer version wrote, is left
        // as it is.
        LastLayout ReadLast() const;

        // Replaces the last-arrangement file.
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
