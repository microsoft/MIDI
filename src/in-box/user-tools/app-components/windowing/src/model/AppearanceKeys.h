// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Resource keys for the appearance dictionary that DockManager::SetAppearance merges into the app's
// resources. Any library can read them by name with a fallback, so it needs this header only, never
// a link to the docking library. Fonts are FontFamily and Double; sizes are Double; paddings are
// Thickness; radii are CornerRadius. Each is always set to a real value: Default is resolved before
// the dictionary is written.
//
// A pane with its own appearance gets the same keys in its content root's resources, so lookups
// that start from an element inside the pane see the pane's values.

#pragma once

namespace docking::keys
{
    // Fonts, by place: <Place>FontFamily and <Place>FontSize.
    inline constexpr wchar_t AppFontFamily[] = L"AppFontFamily";
    inline constexpr wchar_t AppFontSize[] = L"AppFontSize";
    inline constexpr wchar_t TitleBarFontFamily[] = L"AppTitleBarFontFamily";
    inline constexpr wchar_t TitleBarFontSize[] = L"AppTitleBarFontSize";
    inline constexpr wchar_t TabFontFamily[] = L"AppTabFontFamily";
    inline constexpr wchar_t TabFontSize[] = L"AppTabFontSize";
    inline constexpr wchar_t MenuFontFamily[] = L"AppMenuFontFamily";
    inline constexpr wchar_t MenuFontSize[] = L"AppMenuFontSize";
    inline constexpr wchar_t ToolbarFontFamily[] = L"AppToolbarFontFamily";
    inline constexpr wchar_t ToolbarFontSize[] = L"AppToolbarFontSize";
    inline constexpr wchar_t PaneTextFontFamily[] = L"AppPaneTextFontFamily";
    inline constexpr wchar_t PaneTextFontSize[] = L"AppPaneTextFontSize";
    inline constexpr wchar_t FieldHeaderFontSize[] = L"AppFieldHeaderFontSize";   // the label over a box: one size under pane text
    inline constexpr wchar_t StatusBarFontFamily[] = L"AppStatusBarFontFamily";
    inline constexpr wchar_t StatusBarFontSize[] = L"AppStatusBarFontSize";
    inline constexpr wchar_t TooltipFontFamily[] = L"AppTooltipFontFamily";
    inline constexpr wchar_t TooltipFontSize[] = L"AppTooltipFontSize";
    inline constexpr wchar_t CounterFontFamily[] = L"AppCounterFontFamily";
    inline constexpr wchar_t CounterFontSize[] = L"AppCounterFontSize";
    inline constexpr wchar_t CommandLineFontFamily[] = L"AppCommandLineFontFamily";
    inline constexpr wchar_t CommandLineFontSize[] = L"AppCommandLineFontSize";
    inline constexpr wchar_t CodeFontFamily[] = L"AppCodeFontFamily";
    inline constexpr wchar_t CodeFontSize[] = L"AppCodeFontSize";
    inline constexpr wchar_t NodeEditorFontFamily[] = L"AppNodeEditorFontFamily";
    inline constexpr wchar_t NodeEditorFontSize[] = L"AppNodeEditorFontSize";

    // A pane's tab title color, when the pane has one (a Brush; absent means the theme's).
    inline constexpr wchar_t TabForeground[] = L"AppTabForeground";

    // Corners and spacing.
    inline constexpr wchar_t PaneCornerRadius[] = L"AppPaneCornerRadius";      // CornerRadius
    inline constexpr wchar_t PaneCornerRadiusValue[] = L"AppPaneCornerRadiusValue";  // Double
    inline constexpr wchar_t PaneGap[] = L"AppPaneGap";
    inline constexpr wchar_t SplitterHitWidth[] = L"AppSplitterHitWidth";

    // Density.
    inline constexpr wchar_t TitleBarHeight[] = L"AppTitleBarHeight";
    inline constexpr wchar_t MenuBarItemHeight[] = L"AppMenuBarItemHeight";
    inline constexpr wchar_t MenuBarItemPadding[] = L"AppMenuBarItemPadding";
    inline constexpr wchar_t MenuItemHeight[] = L"AppMenuItemHeight";
    inline constexpr wchar_t MenuItemPadding[] = L"AppMenuItemPadding";
    inline constexpr wchar_t TabHeight[] = L"AppTabHeight";
    inline constexpr wchar_t TabPadding[] = L"AppTabPadding";
    inline constexpr wchar_t HeaderButtonWidth[] = L"AppHeaderButtonWidth";
    inline constexpr wchar_t HeaderButtonHeight[] = L"AppHeaderButtonHeight";
    inline constexpr wchar_t ToolbarHeight[] = L"AppToolbarHeight";
    inline constexpr wchar_t ToolbarButtonSize[] = L"AppToolbarButtonSize";
    inline constexpr wchar_t PaneContentPadding[] = L"AppPaneContentPadding";  // Double
    inline constexpr wchar_t PaneContentThickness[] = L"AppPaneContentThickness";  // Thickness, the same on every side
    inline constexpr wchar_t BarPadding[] = L"AppBarPadding";          // Thickness: a pane's own toolbars and footers
    inline constexpr wchar_t RowPadding[] = L"AppRowPadding";          // Thickness: rows in lists we draw ourselves
    inline constexpr wchar_t SmallButtonHeight[] = L"AppSmallButtonHeight";  // option buttons and chips in bars
    inline constexpr wchar_t RowHeight[] = L"AppRowHeight";
    inline constexpr wchar_t ControlMinHeight[] = L"AppControlMinHeight";
    inline constexpr wchar_t ButtonPadding[] = L"AppButtonPadding";
    inline constexpr wchar_t TextBoxPadding[] = L"AppTextBoxPadding";
    inline constexpr wchar_t ControlGap[] = L"AppControlGap";
    inline constexpr wchar_t StatusBarHeight[] = L"AppStatusBarHeight";
    inline constexpr wchar_t IconSize[] = L"AppIconSize";
}
