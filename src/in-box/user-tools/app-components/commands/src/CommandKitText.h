// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// CommandKit's own text, from CommandKit.resw. Only CommandKit's source files include this.

#pragma once

#include "Strings.h"

namespace commandkit::text
{
    inline std::wstring Get(_In_ std::wstring_view key) noexcept
    {
        return strings::Get(strings::Map, key);
    }

    inline std::wstring Format(_In_ std::wstring_view key, _In_ std::initializer_list<std::wstring_view> args) noexcept
    {
        return strings::Format(strings::Map, key, args);
    }
}
