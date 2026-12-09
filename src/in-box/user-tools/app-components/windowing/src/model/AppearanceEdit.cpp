// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The appearance.* commands' arguments as changes to an Appearance. See AppearanceEdit.h.

#include "pch.h"
#include "AppearanceEdit.h"

#include <cwchar>
#include <cwctype>

namespace docking
{
    namespace
    {
        // Lower case with spaces, hyphens, and underscores taken out.
        std::wstring Squash(_In_ std::wstring_view text)
        {
            std::wstring out;

            for (wchar_t c : text)
            {
                if (c != L' ' && c != L'-' && c != L'_')
                {
                    out.push_back(static_cast<wchar_t>(std::towlower(c)));
                }
            }

            return out;
        }

        template <typename T, size_t N>
        std::optional<T> FromWord(_In_ std::wstring_view word, _In_ std::pair<wchar_t const*, T> const (&words)[N])
        {
            auto want = Squash(word);

            for (auto const& [w, value] : words)
            {
                if (Squash(w) == want)
                {
                    return value;
                }
            }

            return std::nullopt;
        }

        constexpr std::pair<wchar_t const*, Density> DensityWords[] = {
            { L"Max", Density::Max }, { L"Compact", Density::Compact }, { L"Standard", Density::Standard }, { L"Touch", Density::Touch },
        };

        constexpr std::pair<wchar_t const*, BackdropKind> BackdropWords[] = {
            { L"Theme", BackdropKind::Theme }, { L"Color", BackdropKind::Color }, { L"Picture", BackdropKind::Picture }, { L"Mica", BackdropKind::Mica },
                        { L"Acrylic", BackdropKind::Acrylic },
        };

        constexpr std::pair<wchar_t const*, PictureFit> FitWords[] = {
            { L"Fill", PictureFit::Fill }, { L"Fit", PictureFit::Fit }, { L"Tile", PictureFit::Tile }, { L"Center", PictureFit::Center },
        };

        constexpr std::pair<wchar_t const*, AppearanceArea> AreaWords[] = {
            { L"All", AppearanceArea::All }, { L"Fonts", AppearanceArea::Fonts }, { L"Corners", AppearanceArea::Corners },
            { L"PaneSpacing", AppearanceArea::PaneSpacing }, { L"Backdrop", AppearanceArea::Backdrop },
            { L"Density", AppearanceArea::Density }, { L"Panes", AppearanceArea::Panes },
        };

        constexpr wchar_t const* PlaceWords[FontPlaceCount] = {
            L"Environment", L"TitleBars", L"Tabs", L"Menus", L"Toolbars", L"PaneText",
            L"StatusBar", L"Tooltips", L"Counters", L"CommandLine", L"Code", L"NodeEditor",
        };

        template <typename T, size_t N>
        std::wstring WordOf(_In_ T value, _In_ std::pair<wchar_t const*, T> const (&words)[N])
        {
            for (auto const& [w, v] : words)
            {
                if (v == value)
                {
                    return w;
                }
            }

            return {};
        }

        bool IsDefaultWord(_In_ std::wstring_view text)
        {
            return text.empty() || Squash(text) == L"default";
        }
    }

    _Use_decl_annotations_
    std::optional<Density> DensityFromWord(std::wstring_view word) { return FromWord(word, DensityWords); }
    _Use_decl_annotations_
    std::optional<BackdropKind> BackdropKindFromWord(std::wstring_view word) { return FromWord(word, BackdropWords); }
    _Use_decl_annotations_
    std::optional<PictureFit> PictureFitFromWord(std::wstring_view word) { return FromWord(word, FitWords); }
    _Use_decl_annotations_
    std::optional<AppearanceArea> AppearanceAreaFromWord(std::wstring_view word) { return FromWord(word, AreaWords); }

    _Use_decl_annotations_
    std::wstring DensityWord(Density density) { return WordOf(density, DensityWords); }
    _Use_decl_annotations_
    std::wstring BackdropKindWord(BackdropKind kind) { return WordOf(kind, BackdropWords); }
    _Use_decl_annotations_
    std::wstring PictureFitWord(PictureFit fit) { return WordOf(fit, FitWords); }
    _Use_decl_annotations_
    std::wstring AppearanceAreaWord(AppearanceArea area) { return WordOf(area, AreaWords); }

    _Use_decl_annotations_
    std::wstring AppearanceAreaLabel(AppearanceArea area)
    {
        return area == AppearanceArea::PaneSpacing ? L"Pane spacing" : AppearanceAreaWord(area);
    }

    _Use_decl_annotations_
    std::optional<FontPlace> FontPlaceFromWord(std::wstring_view word)
    {
        auto want = Squash(word);

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);

            if (want == Squash(PlaceWords[i]) || want == Squash(FontPlaceKey(place)) || want == Squash(FontPlaceLabel(place)))
            {
                return place;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring FontPlaceWord(FontPlace place)
    {
        auto index = static_cast<size_t>(place);
        return index < FontPlaceCount ? PlaceWords[index] : std::wstring{};
    }

    _Use_decl_annotations_
    std::optional<uint32_t> ColorFromText(std::wstring_view text)
    {
        if (!text.empty() && text.front() == L'#')
        {
            text.remove_prefix(1);
        }

        if (text.size() != 6 && text.size() != 8)
        {
            return std::nullopt;
        }

        uint32_t value = 0;

        for (wchar_t c : text)
        {
            uint32_t digit = 0;

            if (c >= L'0' && c <= L'9')
            {
                digit = static_cast<uint32_t>(c - L'0');
            }
            else if (c >= L'a' && c <= L'f')
            {
                digit = static_cast<uint32_t>(c - L'a' + 10);
            }
            else if (c >= L'A' && c <= L'F')
            {
                digit = static_cast<uint32_t>(c - L'A' + 10);
            }
            else
            {
                return std::nullopt;
            }

            value = value * 16 + digit;
        }

        return text.size() == 6 ? (0xFF000000u | value) : value;
    }

    _Use_decl_annotations_
    std::wstring ColorToText(uint32_t argb)
    {
        wchar_t buffer[16]{};
        swprintf_s(buffer, L"#%08X", argb);
        return buffer;
    }

    _Use_decl_annotations_
    void UseDefaults(Appearance& appearance, AppearanceArea area, bool keepBackdrop)
    {
        Appearance defaults{};
        if (keepBackdrop)
        {
            defaults.backdrop = appearance.backdrop;
        }

        switch (area)
        {
        case AppearanceArea::All:
        {
            auto preserved = std::move(appearance.preserved);
            appearance = defaults;
            appearance.preserved = std::move(preserved);
            break;
        }
        case AppearanceArea::Fonts:
            appearance.fonts = defaults.fonts;
            break;
        case AppearanceArea::Corners:
            appearance.cornerRadius = defaults.cornerRadius;
            break;
        case AppearanceArea::PaneSpacing:
            appearance.paneSpacing = defaults.paneSpacing;
            break;
        case AppearanceArea::Backdrop:
            appearance.backdrop = defaults.backdrop;
            break;
        case AppearanceArea::Density:
            appearance.density = defaults.density;
            appearance.touchInTabletPosture = defaults.touchInTabletPosture;
            break;
        case AppearanceArea::Panes:
            appearance.panes.clear();
            break;
        }
    }

    _Use_decl_annotations_
    void ApplyFontEdit(Appearance& appearance, FontEdit const& edit)
    {
        auto& font = appearance.Font(edit.place);

        if (edit.useDefault)
        {
            font = {};
        }

        if (edit.family)
        {
            font.family = IsDefaultWord(*edit.family) ? std::wstring() : *edit.family;
        }

        if (edit.size)
        {
            font.size = *edit.size;
        }

        appearance.Clamp();
    }

    _Use_decl_annotations_
    void ApplyBackdropEdit(Appearance& appearance, BackdropEdit const& edit)
    {
        auto& b = appearance.backdrop;

        if (edit.color)
        {
            b.color = *edit.color;
            b.kind = BackdropKind::Color;
        }

        if (edit.picture)
        {
            b.picture = *edit.picture;
            b.kind = BackdropKind::Picture;
        }

        if (edit.kind)
        {
            b.kind = *edit.kind;
        }

        if (edit.fit)
        {
            b.fit = *edit.fit;
        }

        if (edit.blur)
        {
            b.blur = *edit.blur;
        }

        if (edit.dimming)
        {
            b.dimming = *edit.dimming;
        }

        appearance.Clamp();
    }

    _Use_decl_annotations_
    void ApplyPaneEdit(Appearance& appearance, PaneEdit const& edit)
    {
        PaneLook look;

        if (auto found = appearance.panes.find(edit.key); found != appearance.panes.end() && !edit.reset)
        {
            look = found->second;
        }

        if (edit.fontFamily)
        {
            look.fontFamily = IsDefaultWord(*edit.fontFamily) ? std::wstring() : *edit.fontFamily;
        }

        if (edit.textSize)
        {
            look.textSize = *edit.textSize;
        }

        if (edit.tabTitleSize)
        {
            look.tabTitleSize = *edit.tabTitleSize;
        }

        if (edit.tabTitleColor)
        {
            look.tabTitleColor = *edit.tabTitleColor;
        }

        if (edit.density)
        {
            look.density = *edit.density;
        }

        if (look.IsEmpty())
        {
            appearance.panes.erase(edit.key);
        }
        else
        {
            appearance.panes.insert_or_assign(edit.key, look);
        }

        appearance.Clamp();
    }
}
