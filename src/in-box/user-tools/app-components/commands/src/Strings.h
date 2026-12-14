// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Text that people read, looked up by key so it can be translated. Each library keeps its strings
// in its own .resw file (Strings\en-US\<Library>.resw), and the file name is the map name.
//
// The host app decides where the text comes from. A WinUI app merges the .resw files into its
// resource index (PRI) and calls UseAppResources (AppResources.h) to read it. Tests and apps without
// a PRI get the .resw files copied next to the binary, and the default lookup reads them from there.
//
// Nothing here throws. A string that can't be found comes back as its key, so a missing string
// shows up on screen instead of hiding.

#pragma once

#include <sal.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

namespace commandkit::strings
{
    // The map name for CommandKit's own strings.
    inline constexpr std::wstring_view Map = L"CommandKit";

    // Finds the text for a key in a map. Returns nothing when there isn't any.
    using Lookup = std::function<std::optional<std::wstring>(std::wstring_view map, std::wstring_view key)>;

    // Replaces the lookup for the whole process. Pass an empty function to go back to the default,
    // which reads .resw files from Strings\<language> next to the binary.
    void SetLookup(_In_ Lookup lookup) noexcept;

    // A lookup that reads .resw files from a folder, one map per file: <folder>\<map>.resw. Files
    // are read the first time a key from them is needed.
    Lookup ReswFolderLookup(_In_ std::filesystem::path folder);

    // The folder the default lookup reads: Strings\<language> next to the module that holds this
    // code, for the first of the user's languages that has one, then en-US. Empty if none exists.
    std::filesystem::path DefaultReswFolder() noexcept;

    // The text for a key, or the key itself if it can't be found.
    std::wstring Get(_In_ std::wstring_view map, _In_ std::wstring_view key) noexcept;

    // Fills {0} to {9} in a string with args. {{ and }} stand for { and }.
    std::wstring Fill(_In_ std::wstring_view text, _In_ std::initializer_list<std::wstring_view> args) noexcept;

    // Get, then Fill.
    std::wstring Format(_In_ std::wstring_view map, _In_ std::wstring_view key, _In_ std::initializer_list<std::wstring_view> args) noexcept;

    // oneKey when count is 1, otherwise manyKey with the count in {0}.
    std::wstring FormatCount(_In_ std::wstring_view map, _In_ std::wstring_view oneKey, _In_ std::wstring_view manyKey, _In_ uint64_t count) noexcept;
}
