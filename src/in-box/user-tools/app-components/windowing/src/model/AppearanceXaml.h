// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The appearance dictionary as XAML text. Plain C++, so the text can be checked by unit tests
// without WinUI: every key the styles reference is defined in the same text, numbers never depend on
// the locale, and font names are escaped. The view loads it with XamlReader.

#pragma once

#include "Appearance.h"

#include <string>
#include <string_view>
#include <vector>

namespace docking
{
    // One resource: its key, its XAML element ("x:Double", "Thickness", "CornerRadius", "FontFamily",
    // "SolidColorBrush"), and its value as XAML writes it.
    struct AppearanceEntry
    {
        std::wstring key;
        std::wstring type;
        std::wstring value;
    };

    // Every resolved value: our keys (AppearanceKeys.h) and WinUI's own. With a pane id, that pane's
    // text, tab title, and density take the place of the app's.
    std::vector<AppearanceEntry> AppearanceEntries(_In_ Appearance const& appearance, _In_opt_ std::wstring const* paneId = nullptr);

    // A ResourceDictionary with every entry in each of its three theme dictionaries (Default, Light,
    // HighContrast), so a theme change finds the same values. The app's dictionary (no pane id) also
    // holds implicit menu styles: dropdown items at the Menus font, menu bar items at the Window title
    // bars font (they sit beside the title). The view sets their BasedOn to WinUI's styles.
    std::wstring AppearanceResourcesXaml(_In_ Appearance const& appearance, _In_opt_ std::wstring const* paneId = nullptr);

    std::wstring XmlEscape(_In_ std::wstring_view text);
}
