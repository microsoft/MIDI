// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The strings code is shared by every tool. See midi-app-shared\MidiAppStrings.h.

#include "MidiAppStrings.h"

namespace glass { struct Theme; }

namespace midiglass
{
    winrt::hstring ThemeDisplayName(_In_ glass::Theme const& theme);
    winrt::hstring BuiltInThemeDisplayName(_In_ std::wstring const& name);

    inline std::wstring LocalizedText(_In_ std::wstring_view key)
    {
        return std::wstring{ ::midiapp::resources::GetString(key) };
    }

    namespace resources = ::midiapp::resources;
}
