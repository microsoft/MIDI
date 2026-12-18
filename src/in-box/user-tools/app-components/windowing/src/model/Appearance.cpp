// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Appearance settings: defaults, the density table, clamping, resolving Default, and the JSON file.
// See Appearance.h.

#include "pch.h"
#include "Appearance.h"
#include "LayoutStore.h"

#include <cmath>
#include <cwchar>

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

namespace docking
{
    namespace
    {
        constexpr std::array<FontPlace, FontPlaceCount> AllPlaces{
            FontPlace::Environment, FontPlace::TitleBars, FontPlace::Tabs, FontPlace::Menus, FontPlace::Toolbars, FontPlace::PaneText,
            FontPlace::StatusBar, FontPlace::Tooltips, FontPlace::Counters, FontPlace::CommandLine, FontPlace::Code, FontPlace::NodeEditor,
        };

        constexpr wchar_t DefaultFamily[] = L"Segoe UI Variable Text";
        constexpr double DefaultSize = 14;

        double ClampFontSize(_In_ double size, _In_ FontPlace place)
        {
            if (!(size > 0) || !std::isfinite(size))
            {
                return 0;
            }

            return std::clamp(size, MinFontSize, place == FontPlace::Counters ? MaxCounterFontSize : MaxFontSize);
        }

        double ClampValue(_In_ double value, _In_ double low, _In_ double high, _In_ double fallback)
        {
            return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
        }

        // ---- reading, tolerant of wrong types: a value of the wrong kind is ignored

        std::optional<double> Number(_In_ JsonObject const& o, _In_ wchar_t const* name)
        {
            if (o.HasKey(name))
            {
                auto v = o.GetNamedValue(name);

                if (v.ValueType() == JsonValueType::Number)
                {
                    return v.GetNumber();
                }
            }

            return std::nullopt;
        }

        std::optional<std::wstring> String(_In_ JsonObject const& o, _In_ wchar_t const* name)
        {
            if (o.HasKey(name))
            {
                auto v = o.GetNamedValue(name);

                if (v.ValueType() == JsonValueType::String)
                {
                    return std::wstring(v.GetString());
                }
            }

            return std::nullopt;
        }

        JsonObject Object(_In_ JsonObject const& o, _In_ wchar_t const* name)
        {
            if (o && o.HasKey(name))
            {
                auto v = o.GetNamedValue(name);

                if (v.ValueType() == JsonValueType::Object)
                {
                    return v.GetObject();
                }
            }

            return nullptr;
        }

        std::optional<uint32_t> ColorFrom(_In_ std::wstring const& text)
        {
            // #AARRGGBB or #RRGGBB
            if ((text.size() != 7 && text.size() != 9) || text[0] != L'#')
            {
                return std::nullopt;
            }

            wchar_t* end = nullptr;
            unsigned long value = std::wcstoul(text.c_str() + 1, &end, 16);

            if (!end || *end != 0)
            {
                return std::nullopt;
            }

            return text.size() == 7 ? (0xFF000000u | static_cast<uint32_t>(value)) : static_cast<uint32_t>(value);
        }

        std::wstring ColorText(_In_ uint32_t argb)
        {
            wchar_t buffer[16]{};
            swprintf_s(buffer, L"#%08X", argb);
            return buffer;
        }

        wchar_t const* BackdropKey(_In_ BackdropKind kind)
        {
            switch (kind)
            {
            case BackdropKind::Color: return L"color";
            case BackdropKind::Picture: return L"picture";
            case BackdropKind::Mica: return L"mica";
            case BackdropKind::Acrylic: return L"acrylic";
            default: return L"theme";
            }
        }

        wchar_t const* FitKey(_In_ PictureFit fit)
        {
            switch (fit)
            {
            case PictureFit::Fit: return L"fit";
            case PictureFit::Tile: return L"tile";
            case PictureFit::Center: return L"center";
            default: return L"fill";
            }
        }

        // ---- writing: start from what the file had, so unknown fields survive

        JsonObject ChildOrNew(_In_ JsonObject const& parent, _In_ wchar_t const* name)
        {
            auto child = Object(parent, name);
            return child ? child : JsonObject();
        }

        void SetOrRemove(_In_ JsonObject const& o, _In_ wchar_t const* name, _In_ bool set, _In_ IJsonValue const& value)
        {
            if (set)
            {
                o.SetNamedValue(name, value);
            }
            else if (o.HasKey(name))
            {
                o.Remove(name);
            }
        }

        void PutChild(_In_ JsonObject const& parent, _In_ wchar_t const* name, _In_ JsonObject const& child)
        {
            SetOrRemove(parent, name, child.Size() > 0, child);
        }
    }

    _Use_decl_annotations_
    DensitySizes SizesFor(Density density)
    {
        switch (density)
        {
        case Density::Max:
            return DensitySizes{
                24, 46, 20, { 4, 0, 4, 0 }, 20, { 4, 1, 4, 2 }, { 4, 1, 4, 2 },
                18, { 4, 0, 2, 0 }, 16, 16, 22, 18, 2, 20, 20, { 0, 0, 0, 1 },
                20, { 4, 1, 4, 2 }, { 4, 1, 4, 2 }, { 4, 1, 0, 2 }, { 4, 1, 4, 2 },
                2, 18, 12, 8, 22, { 4, 2, 4, 2 }, { 4, 1, 4, 1 }, 18,
            };
        case Density::Standard:
            return DensitySizes{
                32, 46, 28, { 8, 0, 8, 0 }, 30, { 11, 4, 11, 7 }, { 11, 9, 11, 10 },
                30, { 10, 0, 6, 0 }, 26, 22, 34, 28, 8, 28, 40, { 0, 3, 0, 5 },
                32, { 11, 5, 11, 6 }, { 10, 5, 6, 6 }, { 12, 5, 0, 7 }, { 11, 5, 11, 7 },
                8, 26, 14, 8, 40, { 8, 6, 8, 6 }, { 8, 3, 8, 3 }, 22,
            };
        case Density::Touch:
            return DensitySizes{
                48, 46, 40, { 14, 0, 14, 0 }, 40, { 16, 10, 16, 11 }, { 16, 10, 16, 11 },
                40, { 14, 0, 8, 0 }, 36, 32, 48, 40, 12, 40, 40, { 0, 8, 0, 9 },
                40, { 16, 9, 16, 10 }, { 12, 9, 8, 10 }, { 14, 9, 0, 10 }, { 16, 10, 16, 11 },
                12, 36, 16, 16, 48, { 12, 9, 12, 9 }, { 12, 9, 12, 9 }, 32,
            };
        default:
            return DensitySizes{
                28, 46, 24, { 8, 0, 8, 0 }, 24, { 8, 2, 8, 3 }, { 8, 2, 8, 3 },
                22, { 8, 0, 4, 0 }, 20, 18, 28, 22, 4, 22, 22, { 0, 1, 0, 2 },
                24, { 8, 2, 8, 3 }, { 8, 2, 6, 3 }, { 8, 2, 0, 3 }, { 8, 2, 8, 3 },
                4, 22, 12, 8, 28, { 6, 4, 6, 4 }, { 6, 2, 6, 2 }, 20,
            };
        }
    }

    namespace
    {
        // Set once at start-up, before any window opens, so it's read without a lock.
        std::array<std::optional<FontChoice>, FontPlaceCount>& AppFontDefaults()
        {
            static std::array<std::optional<FontChoice>, FontPlaceCount> defaults{};
            return defaults;
        }
    }

    _Use_decl_annotations_
    void SetAppFontDefault(FontPlace place, FontChoice const& choice)
    {
        auto const index = static_cast<size_t>(place);

        if (index < FontPlaceCount)
        {
            AppFontDefaults()[index] = choice;
        }
    }

    void ResetAppFontDefaults()
    {
        AppFontDefaults().fill(std::nullopt);
    }

    _Use_decl_annotations_
    FontChoice DefaultFont(FontPlace place)
    {
        if (auto const index = static_cast<size_t>(place); index < FontPlaceCount && AppFontDefaults()[index])
        {
            return *AppFontDefaults()[index];
        }

        // Tab titles 10, title bars 11, menus 12; the rest follow the app.
        // Status bar and tooltips keep Windows' 12, code is monospaced, counters use Bahnschrift, and
        // the node editor stays 13 so existing graphs don't change size.
        switch (place)
        {
        case FontPlace::Environment: return { DefaultFamily, DefaultSize };
        case FontPlace::TitleBars: return { L"", 11 };
        case FontPlace::Tabs: return { L"", 10 };
        case FontPlace::Menus: return { L"", 12 };
        case FontPlace::StatusBar: return { L"", 12 };
        case FontPlace::Tooltips: return { L"", 12 };
        case FontPlace::Counters: return { L"Bahnschrift", 20 };
        case FontPlace::Code: return { L"Cascadia Mono", 13 };
        case FontPlace::NodeEditor: return { L"", 13 };
        default: return {};
        }
    }

    _Use_decl_annotations_
    wchar_t const* FontPlaceKey(FontPlace place)
    {
        static constexpr wchar_t const* names[FontPlaceCount] = {
            L"environment", L"titleBars", L"tabs", L"menus", L"toolbars", L"paneText",
            L"statusBar", L"tooltips", L"counters", L"commandLine", L"code", L"nodeEditor",
        };
        auto index = static_cast<size_t>(place);
        return index < FontPlaceCount ? names[index] : L"";
    }

    _Use_decl_annotations_
    wchar_t const* FontPlaceLabel(FontPlace place)
    {
        static constexpr wchar_t const* names[FontPlaceCount] = {
            L"Environment", L"Window title bars", L"Tabs", L"Menus", L"Toolbars", L"Pane text",
            L"Status bar", L"Tooltips", L"Counters", L"Command line", L"Code", L"Node editor",
        };
        auto index = static_cast<size_t>(place);
        return index < FontPlaceCount ? names[index] : L"";
    }

    _Use_decl_annotations_
    wchar_t const* DensityKey(Density density)
    {
        switch (density)
        {
        case Density::Max: return L"max";
        case Density::Standard: return L"standard";
        case Density::Touch: return L"touch";
        default: return L"compact";
        }
    }

    _Use_decl_annotations_
    std::optional<Density> DensityFromKey(std::wstring_view key)
    {
        for (auto d : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            if (key == DensityKey(d))
            {
                return d;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    ResolvedFont Appearance::Resolve(FontPlace place) const
    {
        auto const& env = Font(FontPlace::Environment);
        auto const environmentDefault = DefaultFont(FontPlace::Environment);
        ResolvedFont environment{
            !env.family.empty() ? env.family : (!environmentDefault.family.empty() ? environmentDefault.family : std::wstring(DefaultFamily)),
            env.size > 0 ? env.size : (environmentDefault.size > 0 ? environmentDefault.size : DefaultSize) };

        if (place == FontPlace::Environment)
        {
            return environment;
        }

        auto const& chosen = Font(place);
        auto builtIn = DefaultFont(place);
        ResolvedFont result;
        result.family = !chosen.family.empty() ? chosen.family : (!builtIn.family.empty() ? builtIn.family : environment.family);
        result.size = chosen.size > 0 ? chosen.size : (builtIn.size > 0 ? builtIn.size : environment.size);
        return result;
    }

    _Use_decl_annotations_
    PaneLook const* Appearance::FindPane(std::wstring_view paneId) const
    {
        if (auto exact = panes.find(std::wstring(paneId)); exact != panes.end())
        {
            return &exact->second;
        }

        PaneLook const* best = nullptr;
        size_t bestLength = 0;

        for (auto const& [key, look] : panes)
        {
            if (!key.empty() && key.back() == L'*')
            {
                auto prefix = std::wstring_view(key).substr(0, key.size() - 1);

                if (paneId.starts_with(prefix) && (!best || prefix.size() > bestLength))
                {
                    best = &look;
                    bestLength = prefix.size();
                }
            }
        }

        return best;
    }

    _Use_decl_annotations_
    ResolvedPane Appearance::ResolvePane(std::wstring const& paneId) const
    {
        ResolvedPane result;
        result.text = Resolve(FontPlace::PaneText);
        result.tabTitleSize = Resolve(FontPlace::Tabs).size;
        result.density = density;

        if (auto found = FindPane(paneId); found && !found->IsEmpty())
        {
            auto const& p = *found;
            result.overridden = true;

            if (!p.fontFamily.empty())
            {
                result.text.family = p.fontFamily;
            }

            if (p.textSize > 0)
            {
                result.text.size = p.textSize;
            }

            if (p.tabTitleSize > 0)
            {
                result.tabTitleSize = p.tabTitleSize;
            }

            result.tabTitleColor = p.tabTitleColor;

            if (p.density)
            {
                result.density = *p.density;
            }
        }

        return result;
    }

    void Appearance::Clamp()
    {
        for (auto place : AllPlaces)
        {
            Font(place).size = ClampFontSize(Font(place).size, place);
        }

        cornerRadius = ClampValue(cornerRadius, 0, MaxCornerRadius, 6);
        paneSpacing = ClampValue(paneSpacing, 0, MaxPaneSpacing, 4);
        backdrop.blur = ClampValue(backdrop.blur, 0, MaxBackdropBlur, 24);
        backdrop.dimming = ClampValue(backdrop.dimming, 0, MaxBackdropDimming, 0.4);

        for (auto it = panes.begin(); it != panes.end();)
        {
            it->second.textSize = ClampFontSize(it->second.textSize, FontPlace::PaneText);
            it->second.tabTitleSize = ClampFontSize(it->second.tabTitleSize, FontPlace::Tabs);
            it = it->second.IsEmpty() ? panes.erase(it) : std::next(it);
        }
    }

    _Use_decl_annotations_
    bool Appearance::SameAs(Appearance const& other) const
    {
        return fonts == other.fonts && cornerRadius == other.cornerRadius && paneSpacing == other.paneSpacing &&
            backdrop == other.backdrop && density == other.density && touchInTabletPosture == other.touchInTabletPosture && panes == other.panes;
    }

    _Use_decl_annotations_
    std::wstring AppearanceToJson(Appearance const& a)
    {
        JsonObject root{ nullptr };

        if (a.preserved.empty() || !JsonObject::TryParse(a.preserved, root))
        {
            root = JsonObject();
        }

        root.SetNamedValue(L"version", JsonValue::CreateNumberValue(AppearanceVersion));

        auto fonts = ChildOrNew(root, L"fonts");

        for (auto place : AllPlaces)
        {
            auto const& f = a.Font(place);
            auto o = ChildOrNew(fonts, FontPlaceKey(place));
            SetOrRemove(o, L"family", !f.family.empty(), JsonValue::CreateStringValue(f.family));
            SetOrRemove(o, L"size", f.size > 0, JsonValue::CreateNumberValue(f.size));
            PutChild(fonts, FontPlaceKey(place), o);
        }

        PutChild(root, L"fonts", fonts);
        root.SetNamedValue(L"cornerRadius", JsonValue::CreateNumberValue(a.cornerRadius));
        root.SetNamedValue(L"paneSpacing", JsonValue::CreateNumberValue(a.paneSpacing));

        auto backdrop = ChildOrNew(root, L"backdrop");
        backdrop.SetNamedValue(L"kind", JsonValue::CreateStringValue(BackdropKey(a.backdrop.kind)));
        backdrop.SetNamedValue(L"color", JsonValue::CreateStringValue(ColorText(a.backdrop.color)));
        SetOrRemove(backdrop, L"picture", !a.backdrop.picture.empty(), JsonValue::CreateStringValue(a.backdrop.picture));
        backdrop.SetNamedValue(L"fit", JsonValue::CreateStringValue(FitKey(a.backdrop.fit)));
        backdrop.SetNamedValue(L"blur", JsonValue::CreateNumberValue(a.backdrop.blur));
        backdrop.SetNamedValue(L"dimming", JsonValue::CreateNumberValue(a.backdrop.dimming));
        root.SetNamedValue(L"backdrop", backdrop);
        root.SetNamedValue(L"density", JsonValue::CreateStringValue(DensityKey(a.density)));
        root.SetNamedValue(L"touchInTabletPosture", JsonValue::CreateBooleanValue(a.touchInTabletPosture));

        // Panes no longer overridden are dropped; a kept pane keeps any fields we don't know.
        auto oldPanes = Object(root, L"panes");
        JsonObject panes;

        for (auto const& [id, p] : a.panes)
        {
            if (p.IsEmpty())
            {
                continue;
            }

            auto o = oldPanes ? ChildOrNew(oldPanes, id.c_str()) : JsonObject();
            SetOrRemove(o, L"fontFamily", !p.fontFamily.empty(), JsonValue::CreateStringValue(p.fontFamily));
            SetOrRemove(o, L"textSize", p.textSize > 0, JsonValue::CreateNumberValue(p.textSize));
            SetOrRemove(o, L"tabTitleSize", p.tabTitleSize > 0, JsonValue::CreateNumberValue(p.tabTitleSize));
            SetOrRemove(o, L"tabTitleColor", p.tabTitleColor.has_value(), JsonValue::CreateStringValue(ColorText(p.tabTitleColor.value_or(0))));
            SetOrRemove(o, L"density", p.density.has_value(), JsonValue::CreateStringValue(DensityKey(p.density.value_or(Density::Compact))));
            panes.SetNamedValue(id, o);
        }

        PutChild(root, L"panes", panes);
        return std::wstring(root.Stringify());
    }

    _Use_decl_annotations_
    std::optional<Appearance> AppearanceFromJson(std::wstring_view json, std::wstring* error)
    {
        JsonObject root{ nullptr };

        if (!JsonObject::TryParse(winrt::hstring(json), root))
        {
            if (error)
            {
                *error = L"The appearance file isn't a JSON object.";
            }

            return std::nullopt;
        }

        Appearance a;
        a.preserved = std::wstring(json);

        if (auto fonts = Object(root, L"fonts"))
        {
            for (auto place : AllPlaces)
            {
                if (auto o = Object(fonts, FontPlaceKey(place)))
                {
                    a.Font(place).family = String(o, L"family").value_or(L"");
                    a.Font(place).size = Number(o, L"size").value_or(0);
                }
            }
        }

        a.cornerRadius = Number(root, L"cornerRadius").value_or(a.cornerRadius);
        a.paneSpacing = Number(root, L"paneSpacing").value_or(a.paneSpacing);

        if (auto b = Object(root, L"backdrop"))
        {
            auto kind = String(b, L"kind").value_or(L"theme");

            for (auto k : { BackdropKind::Theme, BackdropKind::Color, BackdropKind::Picture, BackdropKind::Mica, BackdropKind::Acrylic })
            {
                if (kind == BackdropKey(k))
                {
                    a.backdrop.kind = k;
                }
            }

            if (auto color = ColorFrom(String(b, L"color").value_or(L"")))
            {
                a.backdrop.color = *color;
            }

            a.backdrop.picture = String(b, L"picture").value_or(L"");
            auto fit = String(b, L"fit").value_or(L"fill");

            for (auto f : { PictureFit::Fill, PictureFit::Fit, PictureFit::Tile, PictureFit::Center })
            {
                if (fit == FitKey(f))
                {
                    a.backdrop.fit = f;
                }
            }

            a.backdrop.blur = Number(b, L"blur").value_or(a.backdrop.blur);
            a.backdrop.dimming = Number(b, L"dimming").value_or(a.backdrop.dimming);
        }

        if (auto d = DensityFromKey(String(root, L"density").value_or(L"")))
        {
            a.density = *d;
        }

        if (auto panes = Object(root, L"panes"))
        {
            for (auto const& pair : panes)
            {
                if (pair.Value().ValueType() != JsonValueType::Object)
                {
                    continue;
                }

                auto o = pair.Value().GetObject();
                PaneLook p;
                p.fontFamily = String(o, L"fontFamily").value_or(L"");
                p.textSize = Number(o, L"textSize").value_or(0);
                p.tabTitleSize = Number(o, L"tabTitleSize").value_or(0);
                p.tabTitleColor = ColorFrom(String(o, L"tabTitleColor").value_or(L""));
                p.density = DensityFromKey(String(o, L"density").value_or(L""));
                a.panes.insert_or_assign(std::wstring(pair.Key()), p);
            }
        }

        if (root.HasKey(L"touchInTabletPosture") && root.GetNamedValue(L"touchInTabletPosture").ValueType() == JsonValueType::Boolean)
        {
            a.touchInTabletPosture = root.GetNamedBoolean(L"touchInTabletPosture");
        }

        a.Clamp();
        return a;
    }

    _Use_decl_annotations_
    std::optional<Appearance> LoadAppearance(std::filesystem::path const& file, std::wstring* error)
    {
        auto text = ReadUtf8File(file);

        if (!text)
        {
            if (error)
            {
                *error = L"Couldn't read " + file.wstring();
            }

            return std::nullopt;
        }

        return AppearanceFromJson(*text, error);
    }

    _Use_decl_annotations_
    bool SaveAppearance(std::filesystem::path const& file, Appearance const& appearance)
    {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        return WriteUtf8File(file, AppearanceToJson(appearance));
    }

    _Use_decl_annotations_
    std::vector<std::wstring> UnmatchedPaneKeys(Appearance const& appearance, std::vector<std::wstring> const& registered)
    {
        std::vector<std::wstring> out;

        for (auto const& [key, look] : appearance.panes)
        {
            bool prefix = !key.empty() && key.back() == L'*';
            auto stem = std::wstring_view(key).substr(0, prefix ? key.size() - 1 : key.size());
            bool matched = std::any_of(registered.begin(), registered.end(), [&](std::wstring const& id)
                {
                    return prefix ? std::wstring_view(id).starts_with(stem) : id == key;
                });

            if (!matched)
            {
                out.push_back(key);
            }
        }

        return out;
    }

    _Use_decl_annotations_
    double TabChromeWidth(DensitySizes const& sizes, bool withIcon)
    {
        // DockTab: padding, an icon up to 16 epx, 6 epx between its three columns (kept even when
        // the icon is dropped), the close button, a 1 epx border, and 2 epx of slack.
        double close = std::min(18.0, sizes.tabHeight - 2);
        return sizes.tabPadding.left + sizes.tabPadding.right + (withIcon ? 16.0 : 0.0) + 12 + close + 1 + 2;
    }

    _Use_decl_annotations_
    double TabStripButtonsWidth(DensitySizes const& sizes, size_t buttons)
    {
        // The buttons' panel: 4 epx margins each side and 2 epx between buttons.
        return buttons == 0 ? 0 : 8 + buttons * sizes.headerButtonWidth + (buttons - 1) * 2.0;
    }

    _Use_decl_annotations_
    TabStripLayout FitTabStrip(double width, size_t tabCount, size_t buttons, DensitySizes const& sizes)
    {
        TabStripLayout out;
        out.buttons = std::max<size_t>(1, buttons);
        out.visibleTabs = tabCount;
        out.titleWidth = MaxTabTitleWidth;

        if (tabCount == 0 || !(width > 0))
        {
            return out;
        }

        double chrome = TabChromeWidth(sizes);
        double minTab = chrome + MinTabTitleWidth;

        for (size_t keep = out.buttons; keep >= 1; keep--)
        {
            double room = width - TabStripButtonsWidth(sizes, keep);

            if (room >= tabCount * minTab)
            {
                out.buttons = keep;
                out.titleWidth = std::min(MaxTabTitleWidth, room / static_cast<double>(tabCount) - chrome);
                return out;
            }
        }

        // Only the menu stays, and it lists every tab.
        out.buttons = 1;
        double room = width - TabStripButtonsWidth(sizes, 1);
        out.visibleTabs = std::clamp<size_t>(static_cast<size_t>(std::max(0.0, room / minTab)), 1, tabCount);
        out.overflow = out.visibleTabs < tabCount;
        out.titleWidth = room / static_cast<double>(out.visibleTabs) - chrome;

        if (out.titleWidth < 0)
        {
            // Not even an icon and a close button fit: the icon goes, the close button stays.
            out.showIcons = false;
            out.titleWidth = room - TabChromeWidth(sizes, false);
        }

        out.titleWidth = std::max(0.0, std::min(MaxTabTitleWidth, out.titleWidth));
        return out;
    }
    _Use_decl_annotations_
    double GroupMinHeight(DensitySizes const& window, DensitySizes const& content)
    {
        return std::max(60.0, window.tabHeight + content.toolbarHeight);
    }

    _Use_decl_annotations_
    double SnapToPixels(double epx, double scale)
    {
        return scale > 0 ? std::round(epx * scale) / scale : epx;
    }

    // Heights round down to whole device pixels, so a box never grows past the room it was given.
    static double SnapDown(_In_ double epx, _In_ double scale)
    {
        return scale > 0 ? std::floor(epx * scale + 1e-9) / scale : epx;
    }

    _Use_decl_annotations_
    TitleTextLine TitleBarTextLine(double innerHeight, double fontSize, double scale)
    {
        // Segoe UI's line spacing is about 1.33 em; the line box and its top in whole device pixels.
        TitleTextLine line;
        line.lineHeight = SnapDown(std::min(std::ceil(fontSize * 1.33), std::max(1.0, std::floor(innerHeight))), scale);
        line.top = SnapToPixels(std::max(0.0, std::floor((innerHeight - line.lineHeight) / 2)), scale);
        return line;
    }

    _Use_decl_annotations_
    MenuBarPlacement PlaceMenuBar(double innerHeight, double fontSize, double menuItemHeight, double scale)
    {
        MenuBarPlacement place;
        place.line = TitleBarTextLine(innerHeight, fontSize, scale);
        place.itemHeight = SnapDown(std::min(innerHeight, std::max(menuItemHeight, place.line.lineHeight)), scale);
        place.itemTop = std::min(place.line.top, SnapToPixels(std::max(0.0, std::floor((innerHeight - place.itemHeight) / 2)), scale));

        // Both are whole device pixels, so their difference is too, and the sum is exactly line.top.
        place.textPadding = place.line.top - place.itemTop;
        return place;
    }

    _Use_decl_annotations_
    std::vector<double> ResolveSplit(std::vector<double> const& weights, std::vector<double> const& minimums, double available)
    {
        size_t n = weights.size();
        std::vector<double> sizes(n, 0.0);

        if (n == 0 || !(available > 0))
        {
            return sizes;
        }

        auto minOf = [&](size_t i) { return i < minimums.size() ? std::max(0.0, minimums[i]) : 0.0; };
        auto weightOf = [&](size_t i) { return weights[i] > 0 ? weights[i] : 1e-6; };
        double totalMin = 0;

        for (size_t i = 0; i < n; i++)
        {
            totalMin += minOf(i);
        }

        // Not even the minimums fit: they shrink together.
        if (totalMin >= available)
        {
            for (size_t i = 0; i < n; i++)
            {
                sizes[i] = totalMin > 0 ? minOf(i) * available / totalMin : available / static_cast<double>(n);
            }

            return sizes;
        }

        // Children whose share is under their minimum get the minimum; the rest share what's left.
        std::vector<bool> pinned(n, false);

        for (bool changed = true; changed;)
        {
            changed = false;
            double room = available;
            double weightSum = 0;

            for (size_t i = 0; i < n; i++)
            {
                if (pinned[i])
                {
                    room -= minOf(i);
                }
                else
                {
                    weightSum += weightOf(i);
                }
            }

            for (size_t i = 0; i < n; i++)
            {
                if (!pinned[i])
                {
                    sizes[i] = room * weightOf(i) / weightSum;

                    if (sizes[i] < minOf(i))
                    {
                        pinned[i] = true;
                        changed = true;
                    }
                }
                else
                {
                    sizes[i] = minOf(i);
                }
            }
        }

        return sizes;
    }
}