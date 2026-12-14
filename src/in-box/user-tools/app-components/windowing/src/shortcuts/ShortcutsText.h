// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The shortcuts view's text, kept in Strings\en-US\ShortcutsView.resw and read through CommandKit's
// strings layer (see CommandKit's Strings.h for where the text comes from at run time).

#pragma once

#include "Strings.h"

namespace commandkit::ui::text
{
    // The resource map name, which is the .resw file's name.
    inline constexpr std::wstring_view Map = L"ShortcutsView";

    // The text for a key, or the key itself if it can't be found.
    inline std::wstring Get(_In_ std::wstring_view key) noexcept
    {
        return commandkit::strings::Get(Map, key);
    }

    // The text for a key with {0} to {9} filled in from args.
    inline std::wstring Format(_In_ std::wstring_view key, _In_ std::initializer_list<std::wstring_view> args) noexcept
    {
        return commandkit::strings::Format(Map, key, args);
    }

    // oneKey when count is 1, otherwise manyKey with the count in {0}.
    inline std::wstring FormatCount(_In_ std::wstring_view oneKey, _In_ std::wstring_view manyKey, _In_ uint64_t count) noexcept
    {
        return commandkit::strings::FormatCount(Map, oneKey, manyKey, count);
    }
}
