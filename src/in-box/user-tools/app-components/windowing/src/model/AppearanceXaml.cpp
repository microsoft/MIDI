// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The appearance dictionary as XAML text. See AppearanceXaml.h.

#include "pch.h"
#include "AppearanceXaml.h"
#include "AppearanceKeys.h"

#include <format>

namespace docking
{
    namespace
    {
        // In FontPlace order.
        constexpr std::pair<wchar_t const*, wchar_t const*> FontKeys[FontPlaceCount] = {
            { keys::AppFontFamily, keys::AppFontSize },
            { keys::TitleBarFontFamily, keys::TitleBarFontSize },
            { keys::TabFontFamily, keys::TabFontSize },
            { keys::MenuFontFamily, keys::MenuFontSize },
            { keys::ToolbarFontFamily, keys::ToolbarFontSize },
            { keys::PaneTextFontFamily, keys::PaneTextFontSize },
            { keys::StatusBarFontFamily, keys::StatusBarFontSize },
            { keys::TooltipFontFamily, keys::TooltipFontSize },
            { keys::CounterFontFamily, keys::CounterFontSize },
            { keys::CommandLineFontFamily, keys::CommandLineFontSize },
            { keys::CodeFontFamily, keys::CodeFontSize },
            { keys::NodeEditorFontFamily, keys::NodeEditorFontSize },
        };

        // std::format never uses the locale for numbers, so 1.5 is never written "1,5".
        std::wstring Number(_In_ double value)
        {
            return std::format(L"{}", value);
        }

        std::wstring Edges4(_In_ Edges const& e)
        {
            return std::format(L"{},{},{},{}", e.left, e.top, e.right, e.bottom);
        }

        // A field's label never gets smaller than this, however small the pane text is.
        constexpr double MinimumFieldHeaderSize{ 9 };

        // The menu and field styles read only keys this same dictionary defines. A field's label (the
        // Header of a TextBox, PasswordBox, ComboBox, NumberBox, ToggleSwitch or RadioButtons) is one
        // size under the pane text; its color comes from the header brushes DockAppearance points at
        // the secondary text color.
        //
        // A control shows its header area whenever it has a HeaderTemplate, even with no header, and
        // nothing in loose XAML can tell an empty header from one with text. So the template is made
        // only of ContentPresenters showing the header, which are empty and take no room when there's
        // no header (a TextBlock would still be a line tall, and padding or a margin always counts).
        // The gap under the label, which WinUI puts in the header's margin, is a second, invisible copy
        // of the header exactly one line of the gap's height tall, so it's there only with a label.
        // That copy means a header has to be text: an element can't be shown in two places. Every
        // field in these tools has a text header; Slider, which an app can give an element header, isn't
        // styled. RadioButtons always shows its header area, so it keeps WinUI's margin. AutoSuggestBox
        // has no HeaderTemplate, and a setter for a property a type doesn't have stops the whole
        // dictionary loading.
        constexpr wchar_t MenuStyles[] = LR"(
    <DataTemplate x:Key="AppFieldHeaderTemplate">
        <StackPanel>
            <ContentPresenter Content="{Binding}" FontSize="{ThemeResource AppFieldHeaderFontSize}" TextWrapping="Wrap" />
            <ContentPresenter Content="{Binding}" FontSize="6" LineHeight="8" LineStackingStrategy="BlockLineHeight" MaxLines="1"
                Opacity="0" IsHitTestVisible="False" AutomationProperties.AccessibilityView="Raw" />
        </StackPanel>
    </DataTemplate>
    <DataTemplate x:Key="AppToggleHeaderTemplate">
        <StackPanel>
            <ContentPresenter Content="{Binding}" FontSize="{ThemeResource AppFieldHeaderFontSize}" TextWrapping="Wrap" />
            <ContentPresenter Content="{Binding}" FontSize="3" LineHeight="4" LineStackingStrategy="BlockLineHeight" MaxLines="1"
                Opacity="0" IsHitTestVisible="False" AutomationProperties.AccessibilityView="Raw" />
        </StackPanel>
    </DataTemplate>
    <DataTemplate x:Key="AppRadioButtonsHeaderTemplate">
        <StackPanel>
            <ContentPresenter Content="{Binding}" FontSize="{ThemeResource AppFieldHeaderFontSize}" TextWrapping="Wrap" />
        </StackPanel>
    </DataTemplate>
    <Thickness x:Key="TextBoxTopHeaderMargin">0,0,0,0</Thickness>
    <Thickness x:Key="PasswordBoxTopHeaderMargin">0,0,0,0</Thickness>
    <Thickness x:Key="ComboBoxTopHeaderMargin">0,0,0,0</Thickness>
    <Thickness x:Key="ToggleSwitchTopHeaderMargin">0,0,0,0</Thickness>
    <Style TargetType="TextBox">
        <Setter Property="HeaderTemplate" Value="{StaticResource AppFieldHeaderTemplate}" />
    </Style>
    <Style TargetType="PasswordBox">
        <Setter Property="HeaderTemplate" Value="{StaticResource AppFieldHeaderTemplate}" />
    </Style>
    <Style TargetType="ComboBox">
        <Setter Property="HeaderTemplate" Value="{StaticResource AppFieldHeaderTemplate}" />
    </Style>
    <Style TargetType="NumberBox">
        <Setter Property="HeaderTemplate" Value="{StaticResource AppFieldHeaderTemplate}" />
    </Style>
    <Style TargetType="ToggleSwitch">
        <Setter Property="HeaderTemplate" Value="{StaticResource AppToggleHeaderTemplate}" />
    </Style>
    <Style TargetType="RadioButtons">
        <Setter Property="HeaderTemplate" Value="{StaticResource AppRadioButtonsHeaderTemplate}" />
    </Style>
    <Style TargetType="MenuFlyoutItem">
        <Setter Property="FontSize" Value="{ThemeResource AppMenuFontSize}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppMenuFontFamily}" />
    </Style>
    <Style TargetType="ToggleMenuFlyoutItem">
        <Setter Property="FontSize" Value="{ThemeResource AppMenuFontSize}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppMenuFontFamily}" />
    </Style>
    <Style TargetType="RadioMenuFlyoutItem">
        <Setter Property="FontSize" Value="{ThemeResource AppMenuFontSize}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppMenuFontFamily}" />
    </Style>
    <Style TargetType="MenuFlyoutSubItem">
        <Setter Property="FontSize" Value="{ThemeResource AppMenuFontSize}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppMenuFontFamily}" />
    </Style>
    <Style TargetType="MenuBarItem">
        <Setter Property="FontSize" Value="{ThemeResource AppTitleBarFontSize}" />
        <Setter Property="FontFamily" Value="{ThemeResource AppTitleBarFontFamily}" />
        <Setter Property="Padding" Value="{ThemeResource AppMenuBarItemPadding}" />
    </Style>
)";
    }

    _Use_decl_annotations_
    std::wstring XmlEscape(std::wstring_view text)
    {
        std::wstring out;

        for (auto c : text)
        {
            switch (c)
            {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default:
                // Control characters can't appear in XML; a font name never needs them.
                if (c >= 0x20 || c == L'\t')
                {
                    out += c;
                }
                break;
            }
        }

        return out;
    }

    _Use_decl_annotations_
    std::vector<AppearanceEntry> AppearanceEntries(Appearance const& a, std::wstring const* paneId)
    {
        std::vector<AppearanceEntry> out;
        std::optional<ResolvedPane> pane;

        if (paneId)
        {
            pane = a.ResolvePane(*paneId);
        }

        auto num = [&](wchar_t const* key, double value) { out.push_back({ key, L"x:Double", Number(value) }); };
        auto thick = [&](wchar_t const* key, Edges const& e) { out.push_back({ key, L"Thickness", Edges4(e) }); };
        auto font = [&](wchar_t const* key, std::wstring const& family) { out.push_back({ key, L"FontFamily", family.empty() ? std::wstring(L"Segoe UI") : family }); };

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);
            auto resolved = a.Resolve(place);

            if (pane && place == FontPlace::PaneText)
            {
                resolved = pane->text;
            }
            else if (pane && place == FontPlace::Tabs)
            {
                resolved.size = pane->tabTitleSize;
            }

            font(FontKeys[i].first, resolved.family);
            num(FontKeys[i].second, resolved.size);
        }

        if (pane && pane->tabTitleColor)
        {
            out.push_back({ keys::TabForeground, L"SolidColorBrush", std::format(L"#{:08X}", *pane->tabTitleColor) });
        }

        auto s = SizesFor(pane ? pane->density : a.density);
        out.push_back({ keys::PaneCornerRadius, L"CornerRadius", Number(a.cornerRadius) });
        num(keys::PaneCornerRadiusValue, a.cornerRadius);
        num(keys::PaneGap, a.paneSpacing);
        num(keys::SplitterHitWidth, s.splitterHitWidth);

        num(keys::TitleBarHeight, s.titleBarHeight);
        num(keys::MenuBarItemHeight, s.menuBarItemHeight);
        thick(keys::MenuBarItemPadding, s.menuBarItemPadding);
        num(keys::MenuItemHeight, s.menuItemHeight);
        thick(keys::MenuItemPadding, s.menuItemPadding);
        num(keys::TabHeight, s.tabHeight);
        thick(keys::TabPadding, s.tabPadding);
        num(keys::HeaderButtonWidth, s.headerButtonWidth);
        num(keys::HeaderButtonHeight, s.headerButtonHeight);
        num(keys::ToolbarHeight, s.toolbarHeight);
        num(keys::ToolbarButtonSize, s.toolbarButtonSize);
        num(keys::PaneContentPadding, s.paneContentPadding);
        thick(keys::PaneContentThickness, Edges{ s.paneContentPadding, s.paneContentPadding, s.paneContentPadding, s.paneContentPadding });
        thick(keys::BarPadding, s.barPadding);
        thick(keys::RowPadding, s.rowPadding);
        num(keys::SmallButtonHeight, s.smallButtonHeight);
        num(keys::RowHeight, s.rowHeight);
        num(keys::ControlMinHeight, s.controlMinHeight);
        thick(keys::ButtonPadding, s.buttonPadding);
        thick(keys::TextBoxPadding, s.textBoxPadding);
        num(keys::ControlGap, s.controlGap);
        num(keys::StatusBarHeight, s.statusBarHeight);
        num(keys::IconSize, s.iconSize);

        // WinUI's own controls (the Windows App SDK's control styles read these).
        double paneText = pane ? pane->text.size : a.Resolve(FontPlace::PaneText).size;
        num(keys::FieldHeaderFontSize, (std::max)(MinimumFieldHeaderSize, paneText - 1));
        num(L"ControlContentThemeFontSize", paneText);
        num(L"ContentControlFontSize", paneText);
        num(L"ToolTipContentThemeFontSize", a.Resolve(FontPlace::Tooltips).size);
        thick(L"ButtonPadding", s.buttonPadding);
        thick(L"TextControlThemePadding", s.textBoxPadding);
        num(L"TextControlThemeMinHeight", s.controlMinHeight);
        num(L"ComboBoxMinHeight", s.controlMinHeight);
        thick(L"ComboBoxPadding", s.comboBoxPadding);
        thick(L"ComboBoxItemThemePadding", s.comboBoxItemPadding);
        thick(L"MenuFlyoutItemThemePadding", s.menuItemPaddingTouch);
        thick(L"MenuFlyoutItemThemePaddingNarrow", s.menuItemPadding);
        num(L"ListViewItemMinHeight", s.listItemMinHeight);
        num(L"TreeViewItemMinHeight", s.rowHeight);
        thick(L"TreeViewItemPresenterPadding", s.treeItemPadding);
        num(L"MenuBarHeight", s.menuBarItemHeight);
        num(L"AppBarThemeCompactHeight", s.appBarCompactHeight);

        // Only a family someone chose replaces WinUI's own, which picks the right Segoe per Windows version.
        std::wstring chosen = a.Font(FontPlace::Environment).family;

        if (pane && pane->text.family != a.Resolve(FontPlace::PaneText).family)
        {
            chosen = pane->text.family;
        }

        if (!chosen.empty())
        {
            font(L"ContentControlThemeFontFamily", chosen);
        }

        return out;
    }

    _Use_decl_annotations_
    std::wstring AppearanceResourcesXaml(Appearance const& a, std::wstring const* paneId)
    {
        std::wstring entries;

        for (auto const& e : AppearanceEntries(a, paneId))
        {
            if (e.type == L"SolidColorBrush")
            {
                entries += std::format(L"            <SolidColorBrush x:Key=\"{}\" Color=\"{}\" />\n", e.key, XmlEscape(e.value));
            }
            else
            {
                entries += std::format(L"            <{0} x:Key=\"{1}\">{2}</{0}>\n", e.type, e.key, XmlEscape(e.value));
            }
        }

        std::wstring xaml =
            L"<ResourceDictionary\n"
            L"    xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\"\n"
            L"    xmlns:x=\"http://schemas.microsoft.com/winfx/2006/xaml\">\n"
            L"    <ResourceDictionary.ThemeDictionaries>\n";

        for (auto theme : { L"Default", L"Light", L"HighContrast" })
        {
            xaml += std::format(L"        <ResourceDictionary x:Key=\"{}\">\n", theme);
            xaml += entries;
            xaml += L"        </ResourceDictionary>\n";
        }

        xaml += L"    </ResourceDictionary.ThemeDictionaries>\n";

        if (!paneId)
        {
            xaml += MenuStyles;
        }

        xaml += L"</ResourceDictionary>\n";
        return xaml;
    }
}
