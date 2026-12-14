// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Small pieces the Settings window is built from: its built-in styles, theme brushes, icons, the
// Changed pill, icon buttons, and Windows' file and folder dialogs. Internal to the library.

#pragma once

#include <sal.h>

#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "SettingsView.h"

namespace settingskit::ui::parts
{
    // The built-in style for a part, loaded once into the app's resources. Every color is a theme
    // resource, so light, dark, and high contrast follow Windows with no code; sizes and fonts read
    // the docking library's appearance keys.
    winrt::Microsoft::UI::Xaml::Style BuiltInStyle(_In_ StylePart part);

    // A brush from the app's theme resources ("TextFillColorSecondaryBrush").
    winrt::Microsoft::UI::Xaml::Media::Brush ThemeBrush(_In_z_ wchar_t const* key);

    winrt::Microsoft::UI::Xaml::Media::Brush Clear();

    // The accent color at a quarter strength, for a marked row.
    winrt::Microsoft::UI::Xaml::Media::Brush AccentSoft();
    winrt::Windows::UI::Color Accent();

    winrt::Microsoft::UI::Xaml::Controls::FontIcon Icon(_In_z_ wchar_t const* glyph, _In_ double size = 14);

    // AutomationIds (see "AutomationIds" in the README). A part's id is its Pascal-case name, and a
    // control that runs one of the host's commands is "<command>@<pane>". Repeated controls add
    // their item's id, never its label or position, after a colon: "settings.set@settings:grid:grid.size".
    std::wstring AutomationId(_In_ std::wstring_view head, _In_ std::initializer_list<std::wstring_view> items = {});
    std::wstring CommandAutomationId(_In_ std::wstring_view command, _In_ std::wstring_view pane, _In_ std::initializer_list<std::wstring_view> items = {});
    void SetAutomationId(_In_ winrt::Microsoft::UI::Xaml::DependencyObject const& element, _In_ std::wstring const& id);

    // A button with an icon and a tooltip, named for screen readers.
    winrt::Microsoft::UI::Xaml::Controls::Button IconButton(_In_z_ wchar_t const* glyph, _In_ std::wstring const& name, _In_ winrt::Microsoft::UI::Xaml::Style const& style, _In_ std::function<void()> click = {});

    // A small outlined label ("Changed") in the accent color, 20 epx tall with its text centered;
    // drawn with a Rectangle so its round ends stay smooth at 125% and 150%.
    winrt::Microsoft::UI::Xaml::Controls::Grid Pill(_In_ std::wstring const& text);

    // Text with one part bold and underlined, so a match isn't shown by color alone.
    void SetMarked(_In_ winrt::Microsoft::UI::Xaml::Controls::TextBlock const& block, _In_ std::wstring const& value, _In_ size_t start, _In_ size_t length);

    void Place(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& element, _In_ int row, _In_ int column, _In_ int columnSpan = 1);

    // A file or folder picked with Windows' own dialog. Empty when canceled.
    std::wstring Browse(_In_opt_ HWND owner, _In_ bool folder);

    // Numbers in a short range, and choices marked to show as stops, are sliders.
    bool UsesSlider(_In_ Setting const& setting) noexcept;

    // Segoe Fluent Icons glyphs used here.
    namespace glyph
    {
        inline constexpr wchar_t Settings[] = L"\uE713";
        inline constexpr wchar_t Reset[] = L"\uE72C";
        inline constexpr wchar_t More[] = L"\uE712";
        inline constexpr wchar_t Search[] = L"\uE721";
        inline constexpr wchar_t Undo[] = L"\uE7A7";
        inline constexpr wchar_t Redo[] = L"\uE7A6";
    }
}
