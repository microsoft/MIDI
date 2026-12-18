// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for appearance settings: defaults, the file round trip, clamping, resolving Default with
// pane overrides, and fields this version doesn't know.

#include "pch.h"

#include "Appearance.h"
#include "TabletPosture.h"

#include <format>

#include <wil/resource.h>

#include <winrt/Windows.Foundation.Collections.h>
using namespace docking;
using winrt::Windows::Data::Json::JsonObject;

class AppearanceTests : public WEX::TestClass<AppearanceTests>
{
public:
    TEST_CLASS(AppearanceTests);

    TEST_METHOD(DefaultsAreTheApprovedOnes)
    {
        Appearance a;
        VERIFY_ARE_EQUAL(10.0, a.Resolve(FontPlace::Tabs).size);
        VERIFY_ARE_EQUAL(11.0, a.Resolve(FontPlace::TitleBars).size);
        VERIFY_ARE_EQUAL(12.0, a.Resolve(FontPlace::Menus).size);
        VERIFY_ARE_EQUAL(14.0, a.Resolve(FontPlace::PaneText).size);
        VERIFY_ARE_EQUAL(std::wstring(L"Segoe UI Variable Text"), a.Resolve(FontPlace::Tabs).family);
        VERIFY_ARE_EQUAL(std::wstring(L"Cascadia Mono"), a.Resolve(FontPlace::Code).family);
        VERIFY_ARE_EQUAL(6.0, a.cornerRadius);
        VERIFY_ARE_EQUAL(4.0, a.paneSpacing);
        VERIFY_IS_TRUE(a.backdrop.kind == BackdropKind::Theme);
        VERIFY_IS_TRUE(a.density == Density::Compact);
        VERIFY_ARE_EQUAL(28.0, a.Sizes().titleBarHeight);
        VERIFY_ARE_EQUAL(22.0, a.Sizes().tabHeight);
    }

    TEST_METHOD(AppFontDefaultReplacesTheBuiltInOneButNotTheUsersChoice)
    {
        SetAppFontDefault(FontPlace::PaneText, { L"", 13 });
        auto restore = wil::scope_exit([] { ResetAppFontDefaults(); });

        Appearance a;
        VERIFY_ARE_EQUAL(13.0, a.Resolve(FontPlace::PaneText).size);
        VERIFY_ARE_EQUAL(std::wstring(L"Segoe UI Variable Text"), a.Resolve(FontPlace::PaneText).family);
        VERIFY_ARE_EQUAL(14.0, a.Resolve(FontPlace::Toolbars).size);
        VERIFY_ARE_EQUAL(13.0, a.ResolvePane(L"anyPane").text.size);

        a.Font(FontPlace::PaneText).size = 16;
        VERIFY_ARE_EQUAL(16.0, a.Resolve(FontPlace::PaneText).size);

        ResetAppFontDefaults();
        VERIFY_ARE_EQUAL(14.0, Appearance{}.Resolve(FontPlace::PaneText).size);
    }

    TEST_METHOD(DensityLevelsGrowInOrder)
    {
        Density order[] = { Density::Max, Density::Compact, Density::Standard, Density::Touch };

        for (size_t i = 1; i < 4; i++)
        {
            auto smaller = SizesFor(order[i - 1]);
            auto larger = SizesFor(order[i]);
            VERIFY_IS_TRUE(smaller.titleBarHeight < larger.titleBarHeight);
            VERIFY_IS_TRUE(smaller.tabHeight < larger.tabHeight);
            VERIFY_IS_TRUE(smaller.rowHeight < larger.rowHeight);
            VERIFY_IS_TRUE(smaller.controlGap < larger.controlGap);
        }

        // Standard is today's look; Max keeps every hit target at 16 epx or more.
        VERIFY_ARE_EQUAL(32.0, SizesFor(Density::Standard).titleBarHeight);
        VERIFY_ARE_EQUAL(30.0, SizesFor(Density::Standard).tabHeight);
        auto max = SizesFor(Density::Max);
        VERIFY_IS_TRUE(max.headerButtonHeight >= 16 && max.toolbarButtonSize >= 16 && max.rowHeight >= 16 && max.controlMinHeight >= 16);
        VERIFY_ARE_EQUAL(16.0, SizesFor(Density::Touch).splitterHitWidth);
    }

    TEST_METHOD(RoundTripKeepsEverySetting)
    {
        Appearance a;
        a.Font(FontPlace::Environment) = { L"Bahnschrift", 15 };
        a.Font(FontPlace::Tabs).size = 9;
        a.Font(FontPlace::Code).family = L"Consolas";
        a.cornerRadius = 0;
        a.paneSpacing = 12;
        a.backdrop = Backdrop{ BackdropKind::Picture, 0xFF2A2440, L"C:\\Pictures\\Lights.png", PictureFit::Tile, 32, 0.5 };
        a.density = Density::Touch;
        a.panes[L"navigator"] = PaneLook{ L"Consolas", 12, 9, 0xFFFFC000, Density::Max };
        a.panes[L"browser"].tabTitleSize = 13;

        auto back = AppearanceFromJson(AppearanceToJson(a));
        VERIFY_IS_TRUE(back.has_value());
        VERIFY_IS_TRUE(back->SameAs(a));
        VERIFY_IS_TRUE(back->panes.at(L"navigator").tabTitleColor == 0xFFFFC000u);
        VERIFY_IS_TRUE(back->panes.at(L"navigator").density == Density::Max);
    }

    TEST_METHOD(DefaultsStayOutOfTheFile)
    {
        auto json = AppearanceToJson(Appearance{});
        auto o = JsonObject::Parse(json);
        VERIFY_ARE_EQUAL(1.0, o.GetNamedNumber(L"version"));
        VERIFY_IS_FALSE(o.HasKey(L"fonts"));
        VERIFY_IS_FALSE(o.HasKey(L"panes"));
        VERIFY_ARE_EQUAL(std::wstring(L"compact"), std::wstring(o.GetNamedString(L"density")));
    }

    TEST_METHOD(ValuesAreClamped)
    {
        auto a = AppearanceFromJson(LR"({ "fonts": { "tabs": { "size": 3 }, "menus": { "size": 90 }, "counters": { "size": 45 } },
            "cornerRadius": -4, "paneSpacing": 400, "backdrop": { "blur": 500, "dimming": 3 },
            "panes": { "navigator": { "textSize": 2, "tabTitleSize": 99 }, "empty": { } } })");
        VERIFY_IS_TRUE(a.has_value());
        VERIFY_ARE_EQUAL(8.0, a->Font(FontPlace::Tabs).size);
        VERIFY_ARE_EQUAL(32.0, a->Font(FontPlace::Menus).size);
        VERIFY_ARE_EQUAL(45.0, a->Font(FontPlace::Counters).size);
        VERIFY_ARE_EQUAL(0.0, a->cornerRadius);
        VERIFY_ARE_EQUAL(16.0, a->paneSpacing);
        VERIFY_ARE_EQUAL(64.0, a->backdrop.blur);
        VERIFY_ARE_EQUAL(0.8, a->backdrop.dimming);
        VERIFY_ARE_EQUAL(8.0, a->panes.at(L"navigator").textSize);
        VERIFY_ARE_EQUAL(32.0, a->panes.at(L"navigator").tabTitleSize);
        VERIFY_IS_FALSE(a->panes.contains(L"empty"));
    }

    TEST_METHOD(WrongTypesAndUnknownNamesFallBack)
    {
        auto a = AppearanceFromJson(LR"({ "density": "huge", "cornerRadius": "round", "backdrop": { "kind": "glass", "color": "red" },
            "fonts": { "tabs": { "size": "small", "family": 7 } } })");
        VERIFY_IS_TRUE(a.has_value());
        VERIFY_IS_TRUE(a->density == Density::Compact);
        VERIFY_ARE_EQUAL(6.0, a->cornerRadius);
        VERIFY_IS_TRUE(a->backdrop.kind == BackdropKind::Theme);
        VERIFY_ARE_EQUAL(10.0, a->Resolve(FontPlace::Tabs).size);
        VERIFY_IS_FALSE(AppearanceFromJson(L"[1, 2]").has_value());
        VERIFY_IS_FALSE(AppearanceFromJson(L"not json").has_value());
    }

    TEST_METHOD(ResolveFollowsEnvironmentAndPaneOverrides)
    {
        Appearance a;
        a.Font(FontPlace::Environment) = { L"Bahnschrift", 16 };
        VERIFY_ARE_EQUAL(std::wstring(L"Bahnschrift"), a.Resolve(FontPlace::Tabs).family);
        VERIFY_ARE_EQUAL(10.0, a.Resolve(FontPlace::Tabs).size);
        VERIFY_ARE_EQUAL(16.0, a.Resolve(FontPlace::PaneText).size);
        VERIFY_ARE_EQUAL(std::wstring(L"Cascadia Mono"), a.Resolve(FontPlace::Code).family);

        a.Font(FontPlace::PaneText).size = 13;
        a.Font(FontPlace::Tabs).size = 12;
        a.panes[L"navigator"] = PaneLook{ L"Consolas", 0, 9, 0xFF00FF00, Density::Max };

        auto plain = a.ResolvePane(L"tracks");
        VERIFY_IS_FALSE(plain.overridden);
        VERIFY_ARE_EQUAL(13.0, plain.text.size);
        VERIFY_ARE_EQUAL(12.0, plain.tabTitleSize);
        VERIFY_IS_TRUE(plain.density == Density::Compact);
        VERIFY_IS_FALSE(plain.tabTitleColor.has_value());

        auto navigator = a.ResolvePane(L"navigator");
        VERIFY_IS_TRUE(navigator.overridden);
        VERIFY_ARE_EQUAL(std::wstring(L"Consolas"), navigator.text.family);
        VERIFY_ARE_EQUAL(13.0, navigator.text.size);
        VERIFY_ARE_EQUAL(9.0, navigator.tabTitleSize);
        VERIFY_IS_TRUE(navigator.tabTitleColor == 0xFF00FF00u);
        VERIFY_IS_TRUE(navigator.density == Density::Max);
    }

    TEST_METHOD(PaneLookupPrefersExactIdThenLongestPrefix)
    {
        Appearance a;
        a.panes[L"settings:*"].tabTitleSize = 9;
        a.panes[L"settings:keys*"].tabTitleSize = 11;
        a.panes[L"settings:keys"].textSize = 12;

        VERIFY_ARE_EQUAL(9.0, a.ResolvePane(L"settings:fonts").tabTitleSize);
        VERIFY_ARE_EQUAL(11.0, a.ResolvePane(L"settings:keysmore").tabTitleSize);
        VERIFY_ARE_EQUAL(12.0, a.ResolvePane(L"settings:keys").text.size);
        VERIFY_ARE_EQUAL(10.0, a.ResolvePane(L"settings:keys").tabTitleSize);
        VERIFY_IS_NULL(a.FindPane(L"app:navigator"));
    }

    TEST_METHOD(UnmatchedPaneKeysAreFound)
    {
        // An older run wrote "pane:browser"; the lab's pane is "browser".
        Appearance a;
        a.panes[L"pane:browser"].textSize = 11;
        a.panes[L"inspector"].textSize = 12;
        a.panes[L"settings:*"].tabTitleSize = 9;
        a.panes[L"nav*"].tabTitleSize = 9;

        auto unmatched = UnmatchedPaneKeys(a, { L"browser", L"inspector", L"navigator" });
        VERIFY_ARE_EQUAL(size_t{ 2 }, unmatched.size());
        VERIFY_IS_TRUE(std::find(unmatched.begin(), unmatched.end(), L"pane:browser") != unmatched.end());
        VERIFY_IS_TRUE(std::find(unmatched.begin(), unmatched.end(), L"settings:*") != unmatched.end());
        VERIFY_IS_TRUE(UnmatchedPaneKeys(Appearance{}, { L"browser" }).empty());
    }

    // Two panes in a group 120 to 160 epx wide were once cut at Standard and Touch, and the second
    // pane's close button was halved at a 12 epx gap.
    TEST_METHOD(NarrowTabStripsNeverCutATab)
    {
        for (auto density : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            auto s = SizesFor(density);

            for (double gap : { 0.0, 4.0, 12.0 })
            {
                for (double column = 120; column <= 160; column += 5)
                {
                    // A column's group is narrower by half a gap on each side.
                    double width = column - gap;

                    for (size_t tabs : { size_t{ 1 }, size_t{ 2 }, size_t{ 5 } })
                    {
                        auto fit = FitTabStrip(width, tabs, 3, s);
                        double used = TabStripButtonsWidth(s, fit.buttons) + fit.visibleTabs * (TabChromeWidth(s, fit.showIcons) + fit.titleWidth);
                        std::wstring where = std::format(L"{} gap {} column {} tabs {}", DensityKey(density), gap, column, tabs);

                        VERIFY_IS_TRUE(used <= width + 0.001, where.c_str());
                        VERIFY_IS_TRUE(fit.visibleTabs >= 1 && fit.visibleTabs <= tabs, where.c_str());
                        VERIFY_IS_TRUE(fit.titleWidth >= 0, where.c_str());
                        VERIFY_ARE_EQUAL(fit.visibleTabs < tabs, fit.overflow);
                        VERIFY_IS_TRUE(fit.buttons >= 1, where.c_str());

                        // Shrunk titles stay readable, unless only one tab is left to show.
                        if (fit.visibleTabs > 1)
                        {
                            VERIFY_IS_TRUE(fit.titleWidth >= MinTabTitleWidth, where.c_str());
                        }
                    }
                }
            }
        }
    }

    TEST_METHOD(TabStripGivesUpButtonsBeforeTitles)
    {
        auto s = SizesFor(Density::Compact);
        auto wide = FitTabStrip(800, 2, 3, s);
        VERIFY_ARE_EQUAL(size_t{ 3 }, wide.buttons);
        VERIFY_ARE_EQUAL(MaxTabTitleWidth, wide.titleWidth);
        VERIFY_IS_FALSE(wide.overflow);

        // Two tabs at Touch in 150 epx: the buttons go first, then one tab shows and the menu lists both.
        auto touch = FitTabStrip(150, 2, 3, SizesFor(Density::Touch));
        VERIFY_ARE_EQUAL(size_t{ 1 }, touch.buttons);
        VERIFY_ARE_EQUAL(size_t{ 1 }, touch.visibleTabs);
        VERIFY_IS_TRUE(touch.overflow);
        VERIFY_IS_TRUE(touch.showIcons);
    }
    TEST_METHOD(GroupMinimumFollowsContentDensity)
    {
        auto touch = SizesFor(Density::Touch);
        auto compact = SizesFor(Density::Compact);
        VERIFY_ARE_EQUAL(88.0, GroupMinHeight(touch, touch));     // 40 tab row + 48 toolbar
        VERIFY_ARE_EQUAL(60.0, GroupMinHeight(compact, compact)); // 22 + 28 is under the floor
        VERIFY_ARE_EQUAL(70.0, GroupMinHeight(compact, touch));   // a Touch pane in a Compact window
    }

    TEST_METHOD(TitleAndMenuTextShareOneLine)
    {
        for (double bar : { 24.0, 28.0, 32.0, 48.0 })
        {
            double inner = bar - 1;   // inside the title bar's bottom border

            for (double size = 8; size <= 16; size += 1)
            {
                auto line = TitleBarTextLine(inner, size);
                std::wstring where = std::format(L"bar {} size {}", bar, size);
                VERIFY_IS_TRUE(line.lineHeight >= size, where.c_str());
                VERIFY_ARE_EQUAL(std::floor(line.lineHeight), line.lineHeight);
                VERIFY_ARE_EQUAL(std::floor(line.top), line.top);
                VERIFY_IS_TRUE(line.top >= 0 && line.top + line.lineHeight <= inner, where.c_str());

                // Centered to within a pixel, so the text doesn't look high or low in the bar.
                VERIFY_IS_TRUE(std::abs((inner - line.top - line.lineHeight) - line.top) <= 1, where.c_str());
            }
        }

        // At every display scale, the title's top and the menu text's top (the item's top plus its
        // padding) are the same whole device pixel. At 125% a 6 epx offset is 7.5 px, which the
        // two containers once rounded differently (the menu text sat 1 px high).
        for (double scale : { 1.0, 1.25, 1.5, 1.75 })
        {
            for (auto density : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
            {
                auto s = SizesFor(density);
                double inner = s.titleBarHeight - 1;

                for (double size = 8; size <= 16; size += 1)
                {
                    auto place = PlaceMenuBar(inner, size, s.menuBarItemHeight, scale);
                    std::wstring where = std::format(L"scale {} {} size {}", scale, DensityKey(density), size);
                    auto whole = [&](double epx) { return std::abs(epx * scale - std::round(epx * scale)) < 1e-9; };

                    VERIFY_IS_TRUE(whole(place.line.top) && whole(place.line.lineHeight), where.c_str());
                    VERIFY_IS_TRUE(whole(place.itemTop) && whole(place.textPadding) && whole(place.itemHeight), where.c_str());
                    VERIFY_ARE_EQUAL(std::round(place.line.top * scale), std::round(place.itemTop * scale) + std::round(place.textPadding * scale));
                    VERIFY_IS_TRUE(place.textPadding >= 0 && place.itemTop >= 0, where.c_str());
                    VERIFY_IS_TRUE(place.itemTop + place.itemHeight <= inner + 1e-9, where.c_str());
                    VERIFY_IS_TRUE(place.itemHeight + 1e-9 >= place.line.lineHeight, where.c_str());
                }
            }
        }

        // Compact at 125%: 11 epx text in a 28 epx bar lands on device pixel 8 for both.
        auto compact = PlaceMenuBar(27, 11, 24, 1.25);
        VERIFY_ARE_EQUAL(8.0, std::round(compact.line.top * 1.25));
        VERIFY_ARE_EQUAL(8.0, std::round((compact.itemTop + compact.textPadding) * 1.25));
        // The defaults: 11 epx in a 28 epx Compact title bar.
        auto line = TitleBarTextLine(27, 11);
        VERIFY_ARE_EQUAL(15.0, line.lineHeight);
        VERIFY_ARE_EQUAL(6.0, line.top);
    }

    // At Touch in an 800 epx window, WinUI once gave Transport its minimum without taking it from the
    // row below, so the dock tree ran ~20 epx past the bottom and cut off the bottom pane's labels.
    TEST_METHOD(SplitsAlwaysFitTheirSpace)
    {
        for (auto density : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            auto s = SizesFor(density);
            double min = GroupMinHeight(s, s);
            std::vector<double> mins{ min, min, min };
            std::wstring where = DensityKey(density);

            // Three groups whose minimums add up to more than the height: they shrink together.
            double tight = min * 2;
            auto sizes = ResolveSplit({ 1, 2, 1 }, mins, tight);
            VERIFY_ARE_EQUAL(size_t{ 3 }, sizes.size());
            VERIFY_IS_TRUE(std::abs(sizes[0] + sizes[1] + sizes[2] - tight) < 1e-6, where.c_str());

            for (double size : sizes)
            {
                VERIFY_IS_TRUE(size > 0 && size < min, where.c_str());
            }

            // Room for the minimums: each gets at least its own, and together exactly the space.
            double roomy = min * 3 + 50;
            sizes = ResolveSplit({ 0.1, 1, 1 }, mins, roomy);
            VERIFY_IS_TRUE(std::abs(sizes[0] + sizes[1] + sizes[2] - roomy) < 1e-6, where.c_str());

            for (double size : sizes)
            {
                VERIFY_IS_TRUE(size >= min - 1e-9, where.c_str());
            }
        }

        // The Tracking layout at Touch, 800 epx tall: 48 title bar and its border, 4 epx gaps around
        // and between, Transport (min 88, weight 0.1) over the rest (min 180: two groups and a gap).
        double available = 800 - 48 - 1 - 8 - 4;
        auto rows = ResolveSplit({ 0.1, 1 }, { 88, 180 }, available);
        VERIFY_ARE_EQUAL(88.0, rows[0]);
        VERIFY_IS_TRUE(std::abs(rows[0] + rows[1] - available) < 1e-6);

        // Plain weights when no minimum binds.
        rows = ResolveSplit({ 1, 3 }, { 10, 10 }, 400);
        VERIFY_ARE_EQUAL(100.0, rows[0]);
        VERIFY_ARE_EQUAL(300.0, rows[1]);
    }
    TEST_METHOD(UnknownFieldsAreKept)
    {
        auto a = AppearanceFromJson(LR"({ "version": 3, "toolScale": { "tool:com.example.viewer": 1.5 },
            "fonts": { "tabs": { "size": 11, "weight": "bold" }, "future": { "size": 20 } },
            "backdrop": { "kind": "mica", "tint": 0.2 },
            "panes": { "navigator": { "textSize": 12, "icon": "big" } } })");
        VERIFY_IS_TRUE(a.has_value());
        a->Font(FontPlace::Tabs).size = 0;
        a->paneSpacing = 8;

        auto o = JsonObject::Parse(AppearanceToJson(*a));
        VERIFY_ARE_EQUAL(1.5, o.GetNamedObject(L"toolScale").GetNamedNumber(L"tool:com.example.viewer"));
        auto tabs = o.GetNamedObject(L"fonts").GetNamedObject(L"tabs");
        VERIFY_IS_FALSE(tabs.HasKey(L"size"));
        VERIFY_ARE_EQUAL(std::wstring(L"bold"), std::wstring(tabs.GetNamedString(L"weight")));
        VERIFY_ARE_EQUAL(20.0, o.GetNamedObject(L"fonts").GetNamedObject(L"future").GetNamedNumber(L"size"));
        VERIFY_ARE_EQUAL(0.2, o.GetNamedObject(L"backdrop").GetNamedNumber(L"tint"));
        VERIFY_ARE_EQUAL(std::wstring(L"mica"), std::wstring(o.GetNamedObject(L"backdrop").GetNamedString(L"kind")));
        VERIFY_ARE_EQUAL(std::wstring(L"big"), std::wstring(o.GetNamedObject(L"panes").GetNamedObject(L"navigator").GetNamedString(L"icon")));
        VERIFY_ARE_EQUAL(8.0, o.GetNamedNumber(L"paneSpacing"));
        VERIFY_ARE_EQUAL(1.0, o.GetNamedNumber(L"version"));
    }

    TEST_METHOD(AcrylicIsReadAndWrittenWithItsUnknownFields)
    {
        auto a = AppearanceFromJson(LR"({ "backdrop": { "kind": "acrylic", "color": "#FF102030", "tint": 0.3, "tintKind": "thin" } })");
        VERIFY_IS_TRUE(a.has_value());
        VERIFY_IS_TRUE(a->backdrop.kind == BackdropKind::Acrylic);
        VERIFY_IS_TRUE(a->backdrop.color == 0xFF102030u);

        auto o = JsonObject::Parse(AppearanceToJson(*a)).GetNamedObject(L"backdrop");
        VERIFY_ARE_EQUAL(std::wstring(L"acrylic"), std::wstring(o.GetNamedString(L"kind")));
        VERIFY_ARE_EQUAL(0.3, o.GetNamedNumber(L"tint"));
        VERIFY_ARE_EQUAL(std::wstring(L"thin"), std::wstring(o.GetNamedString(L"tintKind")));

        auto back = AppearanceFromJson(AppearanceToJson(*a));
        VERIFY_IS_TRUE(back.has_value());
        VERIFY_IS_TRUE(back->SameAs(*a));
    }

    TEST_METHOD(SaveAndLoadAFile)
    {
        auto folder = std::filesystem::temp_directory_path() / L"windowing-tests" / L"appearance";
        std::error_code ec;
        std::filesystem::remove_all(folder, ec);
        auto file = folder / L"appearance.json";

        VERIFY_IS_FALSE(LoadAppearance(file).has_value());

        Appearance a;
        a.density = Density::Max;
        a.panes[L"browser"].textSize = 12;
        VERIFY_IS_TRUE(SaveAppearance(file, a));
        auto back = LoadAppearance(file);
        VERIFY_IS_TRUE(back.has_value());
        VERIFY_IS_TRUE(back->SameAs(a));
        std::filesystem::remove_all(folder, ec);
    }

    TEST_METHOD(TabletPostureShowsTouchOnlyWhenOn)
    {
        Appearance a;
        a.density = Density::Max;
        a.panes[L"browser"].density = Density::Compact;
        a.panes[L"inspector"].textSize = 11;

        // Off (the default): the posture changes nothing.
        VERIFY_IS_TRUE(a.EffectiveDensity(true) == Density::Max);
        VERIFY_IS_TRUE(a.ForPosture(true).SameAs(a));

        a.touchInTabletPosture = true;
        VERIFY_IS_TRUE(a.EffectiveDensity(false) == Density::Max);
        VERIFY_IS_TRUE(a.ForPosture(false).SameAs(a));
        VERIFY_IS_TRUE(a.EffectiveDensity(true) == Density::Touch);

        auto shown = a.ForPosture(true);
        VERIFY_IS_TRUE(shown.density == Density::Touch);
        VERIFY_ARE_EQUAL(48.0, shown.Sizes().titleBarHeight);
        VERIFY_IS_TRUE(shown.ResolvePane(L"browser").density == Density::Touch);
        VERIFY_IS_TRUE(shown.ResolvePane(L"inspector").density == Density::Touch);
        VERIFY_ARE_EQUAL(11.0, shown.ResolvePane(L"inspector").text.size);
        VERIFY_IS_FALSE(shown.panes[L"inspector"].density.has_value());

        // The user's own density is untouched, and it's what's saved.
        VERIFY_IS_TRUE(a.density == Density::Max);
        VERIFY_IS_TRUE(a.panes[L"browser"].density == Density::Compact);
        auto saved = AppearanceFromJson(AppearanceToJson(a));
        VERIFY_IS_TRUE(saved->density == Density::Max);
        VERIFY_IS_TRUE(saved->touchInTabletPosture);

        // A user already at Touch still gets Touch in every pane.
        a.density = Density::Touch;
        VERIFY_IS_TRUE(a.ForPosture(true).ResolvePane(L"browser").density == Density::Touch);
    }

    TEST_METHOD(TabletPostureNeedsTouchAndAPortablePC)
    {
        PostureSignals folded{ true, false, true, true, false };
        VERIFY_IS_TRUE(InTabletPosture(folded));

        auto laptop = folded;
        laptop.slateMode = false;
        VERIFY_IS_FALSE(InTabletPosture(laptop));

        auto desktop = folded;
        desktop.portable = false;
        VERIFY_IS_FALSE(InTabletPosture(desktop));

        auto noTouch = folded;
        noTouch.touchScreen = false;
        VERIFY_IS_FALSE(InTabletPosture(noTouch));

        auto docked = folded;
        docked.docked = true;
        VERIFY_IS_FALSE(InTabletPosture(docked));

        // Windows 10's tablet mode counts on any PC with a touch screen.
        PostureSignals tabletMode{ true, false, false, false, true };
        VERIFY_IS_TRUE(InTabletPosture(tabletMode));
        tabletMode.touchScreen = false;
        VERIFY_IS_FALSE(InTabletPosture(tabletMode));
    }

    TEST_METHOD(ForcedTabletPostureAndSettingNames)
    {
        VERIFY_IS_TRUE(ForcedTabletPosture(L"1") == std::optional<bool>(true));
        VERIFY_IS_TRUE(ForcedTabletPosture(L"Yes") == std::optional<bool>(true));
        VERIFY_IS_TRUE(ForcedTabletPosture(L"0") == std::optional<bool>(false));
        VERIFY_IS_TRUE(ForcedTabletPosture(L"off") == std::optional<bool>(false));
        VERIFY_IS_FALSE(ForcedTabletPosture(L"").has_value());
        VERIFY_IS_FALSE(ForcedTabletPosture(L"maybe").has_value());

        VERIFY_IS_TRUE(IsPostureSetting(L"ConvertibleSlateMode"));
        VERIFY_IS_TRUE(IsPostureSetting(L"UserInteractionMode"));
        VERIFY_IS_FALSE(IsPostureSetting(L"ImmersiveColorSet"));
    }
};
