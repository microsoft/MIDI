// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The names the appearance.* commands show for their choices, in the app's language: in prompts, in
// choice lists, and in what a command says it did. Command lines, scripts, and saved text keep the
// English words (DensityWord and the others in AppearanceEdit.h), and those are what the parsers
// read; a name typed on the command line is turned back into its English word before a command sees
// it (commandkit::MatchChoice). The names the commands showed before they were translated ("Window
// title bars", "Pane spacing") are still taken in every language. Plain C++ with no WinUI, so tests
// can check it.

#pragma once

#include "AppearanceEdit.h"
#include "DockText.h"
#include "Params.h"

#include <array>
#include <format>
#include <string>
#include <vector>

namespace docking::ui
{
    // A choice parameter's English words, the same choices in the app's language in the same order,
    // and, where they aren't the words, the names the English app shows for them (ParamInfo's
    // choices, choiceNames, and choiceEnglishNames).
    struct ChoiceWords
    {
        std::vector<std::wstring> words;
        std::vector<std::wstring> names;
        std::vector<std::wstring> englishNames;
    };

    // Gives a choice parameter its words and names.
    inline void SetChoices(_Inout_ commandkit::ParamInfo& param, _In_ ChoiceWords choices)
    {
        param.choices = std::move(choices.words);
        param.choiceNames = std::move(choices.names);
        param.choiceEnglishNames = std::move(choices.englishNames);
    }

    inline std::wstring DensityName(_In_ Density density)
    {
        switch (density)
        {
        case Density::Max: return text::Get(L"DensityMax");
        case Density::Standard: return text::Get(L"DensityStandard");
        case Density::Touch: return text::Get(L"DensityTouch");
        default: return text::Get(L"DensityCompact");
        }
    }

    inline std::wstring BackdropKindName(_In_ BackdropKind kind)
    {
        switch (kind)
        {
        case BackdropKind::Color: return text::Get(L"BackdropColor");
        case BackdropKind::Picture: return text::Get(L"BackdropPicture");
        case BackdropKind::Mica: return text::Get(L"BackdropMica");
        case BackdropKind::Acrylic: return text::Get(L"BackdropAcrylic");
        default: return text::Get(L"BackdropTheme");
        }
    }

    inline std::wstring PictureFitName(_In_ PictureFit fit)
    {
        switch (fit)
        {
        case PictureFit::Fit: return text::Get(L"PictureFitFit");
        case PictureFit::Tile: return text::Get(L"PictureFitTile");
        case PictureFit::Center: return text::Get(L"PictureFitCenter");
        default: return text::Get(L"PictureFitFill");
        }
    }

    // Empty for a place that isn't one.
    inline std::wstring FontPlaceName(_In_ FontPlace place)
    {
        static constexpr std::array<wchar_t const*, FontPlaceCount> keys = {
            L"FontPlaceEnvironment", L"FontPlaceTitleBars", L"FontPlaceTabs", L"FontPlaceMenus", L"FontPlaceToolbars", L"FontPlacePaneText",
            L"FontPlaceStatusBar", L"FontPlaceTooltips", L"FontPlaceCounters", L"FontPlaceCommandLine", L"FontPlaceCode", L"FontPlaceNodeEditor",
        };

        auto index = static_cast<size_t>(place);
        return index < keys.size() ? text::Get(keys[index]) : std::wstring{};
    }

    inline std::wstring AppearanceAreaName(_In_ AppearanceArea area)
    {
        switch (area)
        {
        case AppearanceArea::Fonts: return text::Get(L"AppearanceAreaFonts");
        case AppearanceArea::Corners: return text::Get(L"AppearanceAreaCorners");
        case AppearanceArea::PaneSpacing: return text::Get(L"AppearanceAreaPaneSpacing");
        case AppearanceArea::Backdrop: return text::Get(L"AppearanceAreaBackdrop");
        case AppearanceArea::Density: return text::Get(L"AppearanceAreaDensity");
        case AppearanceArea::Panes: return text::Get(L"AppearanceAreaPanes");
        default: return text::Get(L"AppearanceAreaAll");
        }
    }

    // Max, Compact, Standard, Touch; and App, for a pane that follows the app's density.
    inline ChoiceWords DensityChoices(_In_ bool withApp)
    {
        ChoiceWords out;

        for (auto density : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            out.words.push_back(DensityWord(density));
            out.names.push_back(DensityName(density));
        }

        if (withApp)
        {
            out.words.emplace_back(L"App");
            out.names.push_back(text::Get(L"DensityFollowsApp"));
        }

        return out;
    }

    // Acrylic only when the app offers it.
    inline ChoiceWords BackdropChoices(_In_ bool withAcrylic)
    {
        ChoiceWords out;

        for (auto kind : { BackdropKind::Theme, BackdropKind::Color, BackdropKind::Picture, BackdropKind::Mica, BackdropKind::Acrylic })
        {
            if (kind != BackdropKind::Acrylic || withAcrylic)
            {
                out.words.push_back(BackdropKindWord(kind));
                out.names.push_back(BackdropKindName(kind));
            }
        }

        return out;
    }

    inline ChoiceWords PictureFitChoices()
    {
        ChoiceWords out;

        for (auto fit : { PictureFit::Fill, PictureFit::Fit, PictureFit::Tile, PictureFit::Center })
        {
            out.words.push_back(PictureFitWord(fit));
            out.names.push_back(PictureFitName(fit));
        }

        return out;
    }

    // Each also goes by its label, "Window title bars", as it did before the names were translated.
    inline ChoiceWords FontPlaceChoices()
    {
        ChoiceWords out;

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);
            out.words.push_back(FontPlaceWord(place));
            out.names.push_back(FontPlaceName(place));
            out.englishNames.emplace_back(FontPlaceLabel(place));
        }

        return out;
    }

    // Each also goes by its label, "Pane spacing", as it did before the names were translated.
    inline ChoiceWords AppearanceAreaChoices(_In_ bool includeBackdrop = true)
    {
        ChoiceWords out;

        for (auto area : { AppearanceArea::All, AppearanceArea::Fonts, AppearanceArea::Corners, AppearanceArea::PaneSpacing, AppearanceArea::Backdrop, AppearanceArea::Density, AppearanceArea::Panes })
        {
            if (!includeBackdrop && area == AppearanceArea::Backdrop) continue;
            out.words.push_back(AppearanceAreaWord(area));
            out.names.push_back(AppearanceAreaName(area));
            out.englishNames.push_back(AppearanceAreaLabel(area));
        }

        return out;
    }

    // What the commands say they did, and their undo steps' names.

    inline std::wstring DensityIsNowText(_In_ Density density)
    {
        return text::Format(L"DensityIsNow", { DensityName(density) });
    }

    inline std::wstring BackdropIsNowText(_In_ BackdropKind kind)
    {
        return text::Format(L"BackdropIsNow", { BackdropKindName(kind) });
    }

    inline std::wstring FontLabelText(_In_ FontPlace place)
    {
        return text::Format(L"FontLabel", { FontPlaceName(place) });
    }

    inline std::wstring FontIsNowText(_In_ FontPlace place, _In_ ResolvedFont const& font)
    {
        return text::Format(L"FontIsNow", { FontPlaceName(place), font.family, std::format(L"{:g}", font.size) });
    }

    // The whole appearance is "Appearance"; a part goes by its name.
    inline std::wstring UseDefaultsLabel(_In_ AppearanceArea area)
    {
        return area == AppearanceArea::All ? text::Get(L"AppearanceLabel") : AppearanceAreaName(area);
    }
}
