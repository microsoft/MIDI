// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Appearance: fonts per place, one corner radius, the gap between docked panes and what shows
// through it, density, and per-pane overrides. Plain C++: load, save, clamp, and resolve "Default"
// to real values. Every size is in effective pixels (epx), the size at 100% display scaling.
//
// appearance.json, one per app:
//
// {
//   "version": 1,
//   "fonts": { "environment": { "family": "Segoe UI Variable Text", "size": 14 }, "tabs": { "size": 10 } },
//   "cornerRadius": 6,
//   "paneSpacing": 4,
//   "backdrop": { "kind": "picture", "color": "#FF2A2440", "picture": "C:\\Pictures\\Lights.png",
//                 "fit": "fill", "blur": 24, "dimming": 0.4 },
//   "density": "compact",
//   "panes": { "app:explorer": { "fontFamily": "Bahnschrift", "textSize": 12, "tabTitleSize": 9,
//                                "tabTitleColor": "#FFFFC000", "density": "max" },
//              "settings:*": { "tabTitleSize": 9 } }
// }
//
// A missing place, family, or size means Default. Unknown fields are kept and written back, out of
// range values are clamped, and no font is smaller than 8 epx.

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace docking
{
    constexpr int AppearanceVersion = 1;
    constexpr double MinFontSize = 8;
    constexpr double MaxFontSize = 32;
    constexpr double MaxCounterFontSize = 48;
    constexpr double MaxCornerRadius = 8;
    constexpr double MaxPaneSpacing = 16;
    constexpr double MaxBackdropBlur = 64;
    constexpr double MaxBackdropDimming = 0.8;

    enum class FontPlace
    {
        Environment, TitleBars, Tabs, Menus, Toolbars, PaneText, StatusBar, Tooltips, Counters, CommandLine, Code, NodeEditor,
    };

    constexpr size_t FontPlaceCount = 12;

    // Max is about half of Compact's padding with every hit target still 16 epx or more; Standard is
    // WinUI's own sizes (the look before this setting); Touch makes targets 40 epx.
    enum class Density { Max, Compact, Standard, Touch };

    // Mica and Acrylic are the system materials. A kind this version doesn't know reads as Theme.
    // The docking view offers Acrylic in its menus and commands only when the app asks
    // (DockOptions::offerAcrylic), but always shows it when the appearance names it.
    enum class BackdropKind { Theme, Color, Picture, Mica, Acrylic };
    enum class PictureFit { Fill, Fit, Tile, Center };

    struct FontChoice
    {
        std::wstring family;   // empty = Default
        double size = 0;       // 0 = Default

        bool operator==(FontChoice const&) const = default;
    };

    struct Backdrop
    {
        BackdropKind kind = BackdropKind::Theme;
        uint32_t color = 0xFF202020;  // ARGB, for Color
        std::wstring picture;          // path, for Picture
        PictureFit fit = PictureFit::Fill;
        double blur = 24;              // epx, 0 to 64
        double dimming = 0.4;          // 0 to 0.8, toward the theme background

        bool operator==(Backdrop const&) const = default;
    };

    // One pane's own look. Blank fields follow the app. Outside windows never get one.
    struct PaneLook
    {
        std::wstring fontFamily;                 // empty = Pane text's family
        double textSize = 0;                     // 0 = Pane text's size
        double tabTitleSize = 0;                 // 0 = Tabs' size
        std::optional<uint32_t> tabTitleColor;   // ARGB
        std::optional<Density> density;          // the pane's content only; its tab row keeps the window's

        bool IsEmpty() const { return fontFamily.empty() && textSize <= 0 && tabTitleSize <= 0 && !tabTitleColor && !density; }
        bool operator==(PaneLook const&) const = default;
    };

    struct Edges
    {
        double left = 0;
        double top = 0;
        double right = 0;
        double bottom = 0;

        bool operator==(Edges const&) const = default;
    };

    // Every size density decides (the table in 02-appearance.md, plus Max).
    struct DensitySizes
    {
        double titleBarHeight;
        double captionButtonWidth;
        double menuBarItemHeight;
        Edges menuBarItemPadding;
        double menuItemHeight;
        Edges menuItemPadding;       // menus opened with a mouse
        Edges menuItemPaddingTouch;  // menus opened by touch
        double tabHeight;
        Edges tabPadding;
        double headerButtonWidth;
        double headerButtonHeight;
        double toolbarHeight;
        double toolbarButtonSize;
        double paneContentPadding;
        double rowHeight;
        double listItemMinHeight;
        Edges treeItemPadding;
        double controlMinHeight;
        Edges buttonPadding;
        Edges textBoxPadding;
        Edges comboBoxPadding;
        Edges comboBoxItemPadding;
        double controlGap;
        double statusBarHeight;
        double iconSize;
        double splitterHitWidth;
        double appBarCompactHeight;
        Edges barPadding;       // a pane's own bars (toolbars, footers, search rows)
        Edges rowPadding;       // rows in lists and palettes we draw ourselves
        double smallButtonHeight;  // option buttons and chips inside bars
    };

    DensitySizes SizesFor(_In_ Density density);

    struct ResolvedFont
    {
        std::wstring family;
        double size = 0;

        bool operator==(ResolvedFont const&) const = default;
    };

    // A pane's effective look: its text font, tab title size and color, and density.
    struct ResolvedPane
    {
        ResolvedFont text;
        double tabTitleSize = 0;
        std::optional<uint32_t> tabTitleColor;
        Density density = Density::Compact;
        bool overridden = false;
    };

    struct Appearance
    {
        std::array<FontChoice, FontPlaceCount> fonts;
        double cornerRadius = 6;
        double paneSpacing = 4;
        Backdrop backdrop;
        Density density = Density::Compact;
        // Off by default. When on, Touch is shown while the PC is in tablet posture (ForPosture);
        // `density` stays the user's own and is what's saved.
        bool touchInTabletPosture = false;

        // By pane id (PaneSpec::id), or an id prefix ending in '*' ("settings:*") for a family of panes.
        std::map<std::wstring, PaneLook> panes;

        // The file as read, so fields this version doesn't know are written back unchanged.
        std::wstring preserved;

        FontChoice& Font(_In_ FontPlace place) { return fonts[static_cast<size_t>(place)]; }
        FontChoice const& Font(_In_ FontPlace place) const { return fonts[static_cast<size_t>(place)]; }

        // Default filled in: family from the place's own default or else Environment, size from
        // the place's own default or else Environment.
        ResolvedFont Resolve(_In_ FontPlace place) const;
        ResolvedPane ResolvePane(_In_ std::wstring const& paneId) const;
        DensitySizes Sizes() const { return SizesFor(density); }

        // The density shown: Touch in tablet posture when touchInTabletPosture is on, otherwise the
        // user's own. ForPosture is the whole appearance as shown, with pane densities Touch too;
        // it's computed for the screen and never saved.
        Density EffectiveDensity(_In_ bool tabletPosture) const;
        Appearance ForPosture(_In_ bool tabletPosture) const;

        // A pane's overrides: the exact id first, then the longest matching prefix; null if none.
        PaneLook const* FindPane(_In_ std::wstring_view paneId) const;

        // Brings every value into range (fonts 8 to 32 epx, Counters to 48; radius 0 to 8; gap
        // 0 to 16; blur 0 to 64; dimming 0 to 0.8) and drops empty pane overrides.
        void Clamp();

        // Same settings, ignoring what was preserved from the file.
        bool SameAs(_In_ Appearance const& other) const;
    };

    // The built-in default for a place: empty family or 0 size means "follows Environment".
    FontChoice DefaultFont(_In_ FontPlace place);

    // Replaces the library's built-in default for one place, for this process. An app calls it at
    // start-up, before any window opens, when its panes want a different default than the library
    // gives (MIDI Glass and Patchbay use 13 for pane text, so inputs fit compact controls). What a
    // user picks in Settings still wins, and Reset goes back to this value, not the library's.
    void SetAppFontDefault(_In_ FontPlace place, _In_ FontChoice const& choice);

    // Puts every place back to the library's built-in default. For tests.
    void ResetAppFontDefaults();

    wchar_t const* FontPlaceKey(_In_ FontPlace place);    // "tabs", as in the file; empty for a place that isn't one
    wchar_t const* FontPlaceLabel(_In_ FontPlace place);  // "Tabs", as the Settings page shows it; empty for a place that isn't one
    wchar_t const* DensityKey(_In_ Density density);      // "compact"
    std::optional<Density> DensityFromKey(_In_ std::wstring_view key);

    std::wstring AppearanceToJson(_In_ Appearance const& appearance);

    // Keys in `panes` that match no registered pane: an id that isn't registered, or a "prefix*"
    // that matches none. They're kept (a later version may have that pane) but worth reporting.
    std::vector<std::wstring> UnmatchedPaneKeys(_In_ Appearance const& appearance, _In_ std::vector<std::wstring> const& registered);

    // The smallest a docked group may be across its split: its tab row at the window's density
    // plus a toolbar's height at its content's density, and never under 60 epx.
    double GroupMinHeight(_In_ DensitySizes const& window, _In_ DensitySizes const& content);

    // The sizes of a split's children along the split: shares of `available` by weight, each at
    // least its minimum. When the minimums together are more than there is room for, they shrink in
    // proportion, so the split always fits exactly and nothing is laid out past the window's edge.
    // (WinUI's Grid gives a star row its minimum without taking it from the others, so a short
    // window used to push the last group off the bottom.)
    std::vector<double> ResolveSplit(_In_ std::vector<double> const& weights, _In_ std::vector<double> const& minimums, _In_ double available);

    // One line of title bar text: the window's title and the menu bar's items (File, View, ...),
    // both in the Window title bars font. Given the title bar's inner height (inside its 1 epx
    // border) and the font size, both texts get this line height (block line stacking) and this
    // top offset, so their baselines land on the same row of pixels whatever their boxes are.
    struct TitleTextLine
    {
        double lineHeight = 0;
        double top = 0;
    };

    // `scale` is the window's rasterization scale (1.25 at 125%): the line height and top are
    // snapped to whole device pixels, so layout rounding can't move one text and not the other.
    TitleTextLine TitleBarTextLine(_In_ double innerHeight, _In_ double fontSize, _In_ double scale = 1.0);

    // Where the menu bar's items sit: their height and top in the title bar, and the top padding
    // that puts their text at the title's top. Each is a whole number of device pixels, and
    // itemTop + textPadding is exactly line.top, so both texts land on the same pixel row.
    struct MenuBarPlacement
    {
        TitleTextLine line;
        double itemHeight = 0;
        double itemTop = 0;
        double textPadding = 0;
    };

    MenuBarPlacement PlaceMenuBar(_In_ double innerHeight, _In_ double fontSize, _In_ double menuItemHeight, _In_ double scale = 1.0);

    // A length in epx moved to the nearest whole device pixel.
    double SnapToPixels(_In_ double epx, _In_ double scale);

    // How a group's tab row fits its width. The group's buttons go first (collapse, then close; the
    // menu always stays), then titles shrink to a minimum; past that only the tabs that fit show,
    // the selected one among them, and the menu lists every tab (overflow). In the narrowest
    // groups a tab drops its icon before its title, and the selected tab's close button always
    // stays whole. No tab is ever cut off.
    struct TabStripLayout
    {
        size_t buttons = 1;       // the group's buttons that stay, the menu among them
        size_t visibleTabs = 0;
        double titleWidth = 0;    // each title's maximum width
        bool showIcons = true;
        bool overflow = false;    // some tabs are only in the menu
    };

    constexpr double MinTabTitleWidth = 24;
    constexpr double MaxTabTitleWidth = 180;

    // Everything in a tab but its title: padding, icon (unless dropped), the spaces between, the
    // close button, its border, and a little slack for rounding.
    double TabChromeWidth(_In_ DensitySizes const& sizes, _In_ bool withIcon = true);

    // The group's buttons beside the tabs, with their margins and spacing.
    double TabStripButtonsWidth(_In_ DensitySizes const& sizes, _In_ size_t buttons);

    TabStripLayout FitTabStrip(_In_ double width, _In_ size_t tabCount, _In_ size_t buttons, _In_ DensitySizes const& sizes);
    std::optional<Appearance> AppearanceFromJson(_In_ std::wstring_view json, _Out_opt_ std::wstring* error = nullptr);

    // nullopt only when the file can't be read or isn't a JSON object.
    std::optional<Appearance> LoadAppearance(_In_ std::filesystem::path const& file, _Out_opt_ std::wstring* error = nullptr);
    bool SaveAppearance(_In_ std::filesystem::path const& file, _In_ Appearance const& appearance);
}
