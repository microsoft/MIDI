// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Small pieces the shortcuts view is built from: its styles, icons, text, key caps, buttons,
// chips, a row of controls that wraps, screen reader notices, and the app's appearance settings.
// Internal to the library.

#pragma once

#include <sal.h>

#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace commandkit::ui::parts
{
    // ShortcutsResources.cpp: the library's styles, loaded once into the app's resources. Every
    // color is a theme resource, so light, dark, and high contrast follow Windows with no code.
    void InstallResources();
    winrt::Microsoft::UI::Xaml::Style PartStyle(_In_z_ wchar_t const* key);

    // The app's appearance keys (AppearanceKeys.h in the docking library) read with a fallback,
    // and today's values installed under everything else so the styles always find them.
    void InstallAppearanceFallbacks();

    // A key read from an element up through its parents' resources first, so a pane with its own
    // look (density, text size) gets its own values. Only an element in the live tree has
    // parents; before that these give the app's values.
    double LookNumber(_In_ winrt::Microsoft::UI::Xaml::DependencyObject const& from, _In_z_ wchar_t const* key, _In_ double fallback);
    winrt::Microsoft::UI::Xaml::Media::FontFamily LookFamily(_In_ winrt::Microsoft::UI::Xaml::DependencyObject const& from, _In_z_ wchar_t const* key, _In_z_ wchar_t const* fallback);

    // Sizes set in code that follow the pane: apply runs now, when the element is loaded into a
    // pane, and when the app re-resolves theme resources after an appearance change.
    void FollowLook(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& element, _In_ std::function<void(winrt::Microsoft::UI::Xaml::FrameworkElement const&)> apply);

    // Key caps: the code font, `smaller` effective pixels under its size (never under 8).
    void FollowCodeFont(_In_ winrt::Microsoft::UI::Xaml::Controls::TextBlock const& block, _In_ double smaller = 2);

    // Controls in a row that wraps onto more rows when the pane is too narrow. WinUI has no
    // wrapping panel, so the controls are moved between plain Grids when the width changes.
    class WrapRow
    {
    public:
        explicit WrapRow(_In_ double columnSpacing = 6, _In_ double rowSpacing = 6);

        winrt::Microsoft::UI::Xaml::Controls::StackPanel Root() const { return m_root; }

        // stretch: the control takes the rest of its row, at least minWidth wide. end: the control
        // sits at the right end of its row.
        void Add(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& element, _In_ double minWidth = 0, _In_ bool stretch = false, _In_ bool end = false);

        // Call when the width the row has changes, or a control's width does (force).
        void Arrange(_In_ double width, _In_ bool force = false);

        // Call when a control's width may have changed: the same width, measured again.
        void Rearrange() { Arrange(m_width); }

    private:
        struct Item
        {
            winrt::Microsoft::UI::Xaml::FrameworkElement element{ nullptr };
            double minWidth = 0;
            bool stretch = false;
            bool end = false;
        };

        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_root{ nullptr };
        std::vector<Item> m_items;
        std::vector<size_t> m_rowOf;
        double m_spacing = 6;
        double m_width = 0;
    };

    // Segoe Fluent Icons glyphs used here.
    namespace glyph
    {
        inline constexpr wchar_t Keyboard[] = L"\uE765";
        inline constexpr wchar_t Run[] = L"\uE768";
        inline constexpr wchar_t Warning[] = L"\uE7BA";
        inline constexpr wchar_t Add[] = L"\uE710";
        inline constexpr wchar_t Close[] = L"\uE711";
    }

    winrt::Microsoft::UI::Xaml::Controls::FontIcon Icon(_In_z_ wchar_t const* glyph, _In_ double size = 14);
    winrt::Microsoft::UI::Xaml::Controls::TextBlock Text(_In_ std::wstring const& value, _In_z_ wchar_t const* style = L"ShortcutsPlainText");

    // A paragraph: Text that wraps instead of trimming.
    winrt::Microsoft::UI::Xaml::Controls::TextBlock Paragraph(_In_ std::wstring const& value, _In_z_ wchar_t const* style = L"ShortcutsPlainText");
    winrt::Microsoft::UI::Xaml::FrameworkElement Keycap(_In_ std::wstring const& key);

    // "Ctrl+K, Ctrl+M" as two caps.
    winrt::Microsoft::UI::Xaml::FrameworkElement Keycaps(_In_ std::wstring const& shortcutText);
    winrt::Microsoft::UI::Xaml::Controls::Button IconButton(_In_ std::wstring const& label, _In_opt_z_ wchar_t const* glyph);
    winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton Chip(_In_ std::wstring const& label, _In_opt_z_ wchar_t const* glyph = nullptr);

    // AutomationIds (see "AutomationIds" in the README): a part's Pascal-case name, then its item's
    // id, never its label or position, after a colon: "ShortcutsCommandTreeItem:edit.copy".
    std::wstring AutomationId(_In_ std::wstring_view head, _In_ std::initializer_list<std::wstring_view> items = {});
    void SetAutomationId(_In_ winrt::Microsoft::UI::Xaml::DependencyObject const& element, _In_ std::wstring const& id);

    // Says something to screen readers, from the element.
    void Announce(_In_ winrt::Microsoft::UI::Xaml::UIElement const& element, _In_ std::wstring const& message);

    // Runs work on the UI thread once what it's doing now is done.
    void RunLater(_In_ std::function<void()> work);

    // The same, but skipped if the owner is gone by then (it holds the shared_ptr; work queued by
    // an event during shutdown would otherwise run on a deleted object).
    void RunLater(_In_ std::weak_ptr<void> alive, _In_ std::function<void()> work);

    std::wstring Lower(_In_ std::wstring value);
    bool ContainsText(_In_ std::wstring const& haystack, _In_ std::wstring const& lowerNeedle);

    // Text safe inside a XAML attribute.
    std::wstring XmlEscaped(_In_ std::wstring_view value);
}
