// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The appearance.* commands' arguments as changes to an Appearance (the commands themselves are in
// the view, DockAppearanceCommands.cpp). Plain C++, so the mapping from words and numbers to settings
// is tested without WinUI.
//
// Words are matched ignoring case and spaces, so "Title bars", "titlebars", and "TitleBars" are the
// same place. A command line writes the English word with no spaces (the ...Word functions).

#pragma once

#include "Appearance.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace docking
{
    std::optional<Density> DensityFromWord(_In_ std::wstring_view word);
    std::optional<FontPlace> FontPlaceFromWord(_In_ std::wstring_view word);  // "TitleBars", the file's key, or the label
    std::optional<BackdropKind> BackdropKindFromWord(_In_ std::wstring_view word);
    std::optional<PictureFit> PictureFitFromWord(_In_ std::wstring_view word);

    std::wstring DensityWord(_In_ Density density);          // "Compact"
    std::wstring FontPlaceWord(_In_ FontPlace place);        // "TitleBars"; empty for a place that isn't one
    std::wstring BackdropKindWord(_In_ BackdropKind kind);   // "Picture"
    std::wstring PictureFitWord(_In_ PictureFit fit);        // "Fill"

    // #RRGGBB or #AARRGGBB (the # may be left out); ARGB.
    std::optional<uint32_t> ColorFromText(_In_ std::wstring_view text);
    std::wstring ColorToText(_In_ uint32_t argb);            // "#FF2A2440"

    // What Use defaults puts back: everything, or one area.
    enum class AppearanceArea { All, Fonts, Corners, PaneSpacing, Backdrop, Density, Panes };

    std::optional<AppearanceArea> AppearanceAreaFromWord(_In_ std::wstring_view word);
    std::wstring AppearanceAreaWord(_In_ AppearanceArea area);     // "PaneSpacing"
    std::wstring AppearanceAreaLabel(_In_ AppearanceArea area);    // "Pane spacing"

    // Puts an area back to the built-in defaults; what the file had that this version doesn't know
    // stays. All also turns Touch in tablet posture off. keepBackdrop leaves an application-owned
    // backdrop untouched, including when resetting All.
    void UseDefaults(_Inout_ Appearance& appearance, _In_ AppearanceArea area, _In_ bool keepBackdrop = false);

    // appearance.font: a family, a size, or both; useDefault puts the place back to Default first.
    // An empty family, or "Default", means Default; so does a size of 0.
    struct FontEdit
    {
        FontPlace place = FontPlace::Environment;
        std::optional<std::wstring> family;
        std::optional<double> size;
        bool useDefault = false;

        bool IsEmpty() const { return !family && !size && !useDefault; }
    };

    // appearance.backdrop: only what's given changes. A color or picture given without a kind also
    // switches to that kind, so "set the backdrop to this picture" shows it. Dimming is 0 to 0.8.
    struct BackdropEdit
    {
        std::optional<BackdropKind> kind;
        std::optional<uint32_t> color;
        std::optional<std::wstring> picture;
        std::optional<PictureFit> fit;
        std::optional<double> blur;
        std::optional<double> dimming;

        bool IsEmpty() const { return !kind && !color && !picture && !fit && !blur && !dimming; }
    };

    // appearance.pane: one pane's look (by id, or an id prefix ending in '*'). Only what's given
    // changes; reset empties the look first. A field set to nullopt inside a given optional (a
    // color or density of "Default") goes back to following the app. An empty look is removed.
    struct PaneEdit
    {
        std::wstring key;
        std::optional<std::wstring> fontFamily;          // empty or "Default": follows the app
        std::optional<double> textSize;                  // 0: follows the app
        std::optional<double> tabTitleSize;              // 0: follows the app
        std::optional<std::optional<uint32_t>> tabTitleColor;
        std::optional<std::optional<Density>> density;
        bool reset = false;

        bool IsEmpty() const { return !fontFamily && !textSize && !tabTitleSize && !tabTitleColor && !density && !reset; }
    };

    // Each applies the edit and clamps, so the result is what SetAppearance would keep.
    void ApplyFontEdit(_Inout_ Appearance& appearance, _In_ FontEdit const& edit);
    void ApplyBackdropEdit(_Inout_ Appearance& appearance, _In_ BackdropEdit const& edit);
    void ApplyPaneEdit(_Inout_ Appearance& appearance, _In_ PaneEdit const& edit);
}
