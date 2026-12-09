// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the appearance.* commands' arguments as changes to an Appearance (AppearanceEdit.h), and
// for the names their choices show in the app's language (the docking view's AppearanceNames.h).

#include "pch.h"

#include "AppearanceEdit.h"
#include "Params.h"
#include "StyleSourceChecks.h"
#include "../view/AppearanceNames.h"

#include <map>

using namespace docking;

namespace
{
    // Puts CommandKit's default text lookup back when a test ends, even if it fails.
    struct LookupReset
    {
        ~LookupReset()
        {
            commandkit::strings::SetLookup({});
        }
    };

    // The docking view's text in a made-up translation, for the keys these tests read.
    void UseTranslatedText()
    {
        static std::map<std::wstring, std::wstring> const table{
            { L"DensityMax", L"Dicht" }, { L"DensityCompact", L"Kompakt" }, { L"DensityStandard", L"Normal" }, { L"DensityTouch", L"Gross" },
            { L"DensityFollowsApp", L"Wie die App" },
            { L"BackdropTheme", L"Design" }, { L"BackdropColor", L"Farbe" }, { L"BackdropPicture", L"Bild" }, { L"BackdropMica", L"Glimmer" },
            { L"BackdropAcrylic", L"Acrylglas" },
            { L"PictureFitFill", L"Ausfuellen" }, { L"PictureFitFit", L"Einpassen" }, { L"PictureFitTile", L"Kacheln" }, { L"PictureFitCenter", L"Mitte" },
            { L"FontPlaceEnvironment", L"Umgebung" }, { L"FontPlaceTitleBars", L"Fenstertitel" }, { L"FontPlaceTabs", L"Registerkarten" },
            { L"FontPlaceMenus", L"Menues" }, { L"FontPlaceToolbars", L"Symbolleisten" }, { L"FontPlacePaneText", L"Bereichstext" },
            { L"FontPlaceStatusBar", L"Statusleiste" }, { L"FontPlaceTooltips", L"Quickinfos" }, { L"FontPlaceCounters", L"Zaehler" },
            { L"FontPlaceCommandLine", L"Befehlszeile" }, { L"FontPlaceCode", L"Code" }, { L"FontPlaceNodeEditor", L"Knoteneditor" },
            { L"AppearanceAreaAll", L"Alles" }, { L"AppearanceAreaFonts", L"Schriften" }, { L"AppearanceAreaCorners", L"Ecken" },
            { L"AppearanceAreaPaneSpacing", L"Bereichsabstand" }, { L"AppearanceAreaBackdrop", L"Hintergrund" }, { L"AppearanceAreaDensity", L"Dichte" },
            { L"AppearanceAreaPanes", L"Bereiche" },
            { L"AppearanceLabel", L"Darstellung" },
            { L"DensityIsNow", L"Die Dichte ist jetzt {0}." },
            { L"BackdropIsNow", L"Der Hintergrund ist jetzt {0}." },
            { L"FontLabel", L"Schrift: {0}" },
            { L"FontIsNow", L"Schrift {0}: {1}, {2} epx." },
        };

        commandkit::strings::SetLookup([](std::wstring_view map, std::wstring_view key) -> std::optional<std::wstring>
        {
            if (map != ui::text::Map)
            {
                return std::nullopt;
            }

            auto found = table.find(std::wstring(key));
            return found == table.end() ? std::nullopt : std::optional<std::wstring>(found->second);
        });
    }

    commandkit::ParamInfo ChoiceParam(_In_ ui::ChoiceWords const& choices)
    {
        commandkit::ParamInfo p;
        p.name = L"Choice";
        p.kind = commandkit::ParamKind::Choice;
        ui::SetChoices(p, choices);
        return p;
    }

    std::wstring Coerced(_In_ commandkit::ParamInfo const& param, _In_ wchar_t const* typed)
    {
        std::wstring why;
        auto value = commandkit::Coerce(param, commandkit::Value(typed), why);
        return value.IsNothing() ? L"(not taken: " + why + L")" : value.AsText();
    }
}

class AppearanceEditTests : public WEX::TestClass<AppearanceEditTests>
{
public:
    TEST_CLASS(AppearanceEditTests);

    TEST_METHOD(WordsIgnoreCaseAndSpaces)
    {
        VERIFY_IS_TRUE(FontPlaceFromWord(L"TitleBars") == FontPlace::TitleBars);
        VERIFY_IS_TRUE(FontPlaceFromWord(L"Window title bars") == FontPlace::TitleBars);
        VERIFY_IS_TRUE(FontPlaceFromWord(L"titleBars") == FontPlace::TitleBars);
        VERIFY_IS_TRUE(FontPlaceFromWord(L"command line") == FontPlace::CommandLine);
        VERIFY_IS_FALSE(FontPlaceFromWord(L"Ruler").has_value());
        VERIFY_IS_TRUE(DensityFromWord(L"touch") == Density::Touch);
        VERIFY_IS_FALSE(DensityFromWord(L"App").has_value());
        VERIFY_IS_TRUE(AppearanceAreaFromWord(L"pane spacing") == AppearanceArea::PaneSpacing);
        VERIFY_IS_TRUE(BackdropKindFromWord(L"MICA") == BackdropKind::Mica);
        VERIFY_IS_TRUE(BackdropKindFromWord(L"acrylic") == BackdropKind::Acrylic);
        VERIFY_ARE_EQUAL(std::wstring(L"Acrylic"), BackdropKindWord(BackdropKind::Acrylic));

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);
            VERIFY_IS_TRUE(FontPlaceFromWord(FontPlaceWord(place)) == place);
            VERIFY_IS_TRUE(FontPlaceWord(place).find(L' ') == std::wstring::npos);
        }
    }

    TEST_METHOD(ColorsReadBothLengths)
    {
        VERIFY_ARE_EQUAL(0xFF2A2440u, ColorFromText(L"#2A2440").value());
        VERIFY_ARE_EQUAL(0x802A2440u, ColorFromText(L"802a2440").value());
        VERIFY_IS_FALSE(ColorFromText(L"#2A244").has_value());
        VERIFY_IS_FALSE(ColorFromText(L"#GG2440").has_value());
        VERIFY_ARE_EQUAL(std::wstring(L"#FF2A2440"), ColorToText(0xFF2A2440u));
    }

    TEST_METHOD(FontEditSetsAndPutsBackDefault)
    {
        Appearance a;
        ApplyFontEdit(a, { FontPlace::Tabs, std::wstring(L"Bahnschrift"), 9.0 });
        VERIFY_ARE_EQUAL(std::wstring(L"Bahnschrift"), a.Resolve(FontPlace::Tabs).family);
        VERIFY_ARE_EQUAL(9.0, a.Resolve(FontPlace::Tabs).size);

        // Over the model's clamp: Tabs stop at 32, Counters go to 48.
        ApplyFontEdit(a, { FontPlace::Tabs, std::nullopt, 48.0 });
        VERIFY_ARE_EQUAL(32.0, a.Font(FontPlace::Tabs).size);
        ApplyFontEdit(a, { FontPlace::Counters, std::nullopt, 48.0 });
        VERIFY_ARE_EQUAL(48.0, a.Font(FontPlace::Counters).size);

        ApplyFontEdit(a, { FontPlace::Tabs, std::wstring(L"Default"), std::nullopt });
        VERIFY_IS_TRUE(a.Font(FontPlace::Tabs).family.empty());
        VERIFY_ARE_EQUAL(32.0, a.Font(FontPlace::Tabs).size);

        FontEdit reset{ FontPlace::Tabs };
        reset.useDefault = true;
        ApplyFontEdit(a, reset);
        VERIFY_ARE_EQUAL(10.0, a.Resolve(FontPlace::Tabs).size);
    }

    TEST_METHOD(BackdropEditChangesOnlyWhatsGiven)
    {
        Appearance a;
        BackdropEdit color;
        color.color = 0xFF102030u;
        ApplyBackdropEdit(a, color);
        VERIFY_IS_TRUE(a.backdrop.kind == BackdropKind::Color);
        VERIFY_ARE_EQUAL(0xFF102030u, a.backdrop.color);
        VERIFY_ARE_EQUAL(24.0, a.backdrop.blur);

        BackdropEdit picture;
        picture.picture = L"C:\\Pictures\\Lights.png";
        picture.blur = 100;
        picture.dimming = 0.9;
        ApplyBackdropEdit(a, picture);
        VERIFY_IS_TRUE(a.backdrop.kind == BackdropKind::Picture);
        VERIFY_ARE_EQUAL(0xFF102030u, a.backdrop.color);
        VERIFY_ARE_EQUAL(MaxBackdropBlur, a.backdrop.blur);
        VERIFY_ARE_EQUAL(MaxBackdropDimming, a.backdrop.dimming);

        // A kind given with a color wins over the color's own kind.
        BackdropEdit both;
        both.kind = BackdropKind::Theme;
        both.color = 0xFF000000u;
        ApplyBackdropEdit(a, both);
        VERIFY_IS_TRUE(a.backdrop.kind == BackdropKind::Theme);
        VERIFY_ARE_EQUAL(0xFF000000u, a.backdrop.color);
    }

    TEST_METHOD(PaneEditMergesResetsAndRemoves)
    {
        Appearance a;
        PaneEdit size{ L"app:browser" };
        size.textSize = 11;
        size.density = Density::Max;
        ApplyPaneEdit(a, size);

        PaneEdit color{ L"app:browser" };
        color.tabTitleColor = 0xFFFFC000u;
        ApplyPaneEdit(a, color);

        auto look = a.panes.at(L"app:browser");
        VERIFY_ARE_EQUAL(11.0, look.textSize);
        VERIFY_IS_TRUE(look.density == Density::Max);
        VERIFY_ARE_EQUAL(0xFFFFC000u, look.tabTitleColor.value());

        // Density=App and TabTitleColor=Default follow the app again.
        PaneEdit follow{ L"app:browser" };
        follow.density = std::optional<Density>{};
        follow.tabTitleColor = std::optional<uint32_t>{};
        ApplyPaneEdit(a, follow);
        VERIFY_IS_FALSE(a.panes.at(L"app:browser").density.has_value());
        VERIFY_IS_FALSE(a.panes.at(L"app:browser").tabTitleColor.has_value());

        PaneEdit reset{ L"app:browser" };
        reset.reset = true;
        reset.tabTitleSize = 4;
        ApplyPaneEdit(a, reset);
        VERIFY_ARE_EQUAL(0.0, a.panes.at(L"app:browser").textSize);
        VERIFY_ARE_EQUAL(MinFontSize, a.panes.at(L"app:browser").tabTitleSize);

        PaneEdit clear{ L"app:browser" };
        clear.reset = true;
        ApplyPaneEdit(a, clear);
        VERIFY_IS_FALSE(a.panes.contains(L"app:browser"));

        PaneEdit family{ L"settings:*" };
        family.tabTitleSize = 9;
        ApplyPaneEdit(a, family);
        VERIFY_ARE_EQUAL(9.0, a.ResolvePane(L"settings:editing").tabTitleSize);
    }

    TEST_METHOD(UseDefaultsByArea)
    {
        Appearance changed;
        changed.Font(FontPlace::Tabs).size = 9;
        changed.cornerRadius = 0;
        changed.paneSpacing = 12;
        changed.backdrop.kind = BackdropKind::Mica;
        changed.density = Density::Touch;
        changed.touchInTabletPosture = true;
        changed.panes[L"app:navigator"].textSize = 11;
        changed.preserved = LR"({"toolScale":{}})";

        auto a = changed;
        UseDefaults(a, AppearanceArea::PaneSpacing);
        VERIFY_ARE_EQUAL(4.0, a.paneSpacing);
        VERIFY_ARE_EQUAL(0.0, a.cornerRadius);
        VERIFY_IS_TRUE(a.density == Density::Touch);
        VERIFY_IS_TRUE(a.touchInTabletPosture);

        a = changed;
        UseDefaults(a, AppearanceArea::Density);
        VERIFY_IS_TRUE(a.density == Density::Compact);
        VERIFY_IS_FALSE(a.touchInTabletPosture);

        a = changed;
        UseDefaults(a, AppearanceArea::Panes);
        VERIFY_IS_TRUE(a.panes.empty());
        VERIFY_ARE_EQUAL(9.0, a.Font(FontPlace::Tabs).size);

        a = changed;
        UseDefaults(a, AppearanceArea::All);
        VERIFY_IS_TRUE(a.SameAs(Appearance{}));
        VERIFY_ARE_EQUAL(changed.preserved, a.preserved);
    }

    TEST_METHOD(DelegatedBackdropSurvivesAllAndDirectReset)
    {
        Appearance changed;
        changed.density = Density::Touch;
        changed.paneSpacing = 12;
        changed.Font(FontPlace::Tabs).size = 19;
        changed.backdrop.kind = BackdropKind::Picture;
        changed.backdrop.picture = L"application-background.png";
        changed.backdrop.color = 0xFF123456;
        changed.backdrop.blur = 7;
        changed.preserved = LR"({"future":true})";

        auto expected = Appearance{};
        expected.backdrop = changed.backdrop;
        auto reset = changed;
        UseDefaults(reset, AppearanceArea::All, true);
        VERIFY_IS_TRUE(reset.SameAs(expected));
        VERIFY_ARE_EQUAL(changed.preserved, reset.preserved);

        reset = changed;
        UseDefaults(reset, AppearanceArea::Backdrop, true);
        VERIFY_IS_TRUE(reset.SameAs(changed));

        UseDefaults(reset, AppearanceArea::All);
        VERIFY_IS_TRUE(reset.SameAs(Appearance{}));
    }

    TEST_METHOD(DelegatedResetChoicesRejectBackdropAndItsTranslatedAlias)
    {
        LookupReset reset;
        UseTranslatedText();
        auto const areas = ChoiceParam(ui::AppearanceAreaChoices(false));
        for (auto const* word : { L"Backdrop", L"Hintergrund" })
        {
            std::wstring why;
            VERIFY_IS_TRUE(commandkit::Coerce(areas, commandkit::Value(word), why).IsNothing());
            VERIFY_IS_FALSE(why.empty());
        }
        VERIFY_ARE_EQUAL(std::wstring{ L"All" }, Coerced(areas, L"Alles"));
        VERIFY_ARE_EQUAL(std::wstring{ L"Density" }, Coerced(areas, L"Dichte"));
    }

    // In a translated app the commands show their choices and say what they did in the app's
    // language, but the choices are still the English words: typed in either language, or in English
    // only with _, a choice reaches the command, the model, and saved command lines as English.
    TEST_METHOD(ChoicesShowTranslatedNamesAndKeepEnglishWords)
    {
        LookupReset reset;
        UseTranslatedText();

        auto density = ChoiceParam(ui::DensityChoices(true));
        VERIFY_IS_TRUE(density.choices == std::vector<std::wstring>({ L"Max", L"Compact", L"Standard", L"Touch", L"App" }));
        VERIFY_IS_TRUE(density.choiceNames == std::vector<std::wstring>({ L"Dicht", L"Kompakt", L"Normal", L"Gross", L"Wie die App" }));
        VERIFY_ARE_EQUAL(std::wstring(L"Kompakt"), commandkit::ChoiceName(density, DensityWord(Density::Compact)));
        VERIFY_ARE_EQUAL(std::wstring(L"Die Dichte ist jetzt Kompakt."), ui::DensityIsNowText(Density::Compact));
        VERIFY_ARE_EQUAL(std::wstring(L"Compact"), Coerced(density, L"Kompakt"));
        VERIFY_ARE_EQUAL(std::wstring(L"Compact"), Coerced(density, L"compact"));
        VERIFY_ARE_EQUAL(std::wstring(L"Compact"), Coerced(density, L"_Compact"));
        VERIFY_ARE_EQUAL(std::wstring(L"App"), Coerced(density, L"Wie die App"));
        VERIFY_IS_FALSE(commandkit::MatchChoice(density, L"_Kompakt").has_value());
        VERIFY_IS_TRUE(DensityFromWord(Coerced(density, L"Normal")) == Density::Standard);
        VERIFY_ARE_EQUAL(std::wstring(L"Compact"), DensityWord(Density::Compact));

        VERIFY_IS_TRUE(ui::BackdropChoices(false).words == std::vector<std::wstring>({ L"Theme", L"Color", L"Picture", L"Mica" }));
        auto backdrop = ChoiceParam(ui::BackdropChoices(true));
        VERIFY_IS_TRUE(backdrop.choices == std::vector<std::wstring>({ L"Theme", L"Color", L"Picture", L"Mica", L"Acrylic" }));
        VERIFY_ARE_EQUAL(std::wstring(L"Acrylglas"), commandkit::ChoiceName(backdrop, L"Acrylic"));
        VERIFY_ARE_EQUAL(std::wstring(L"Der Hintergrund ist jetzt Acrylglas."), ui::BackdropIsNowText(BackdropKind::Acrylic));
        VERIFY_ARE_EQUAL(std::wstring(L"Acrylic"), Coerced(backdrop, L"Acrylglas"));
        VERIFY_ARE_EQUAL(std::wstring(L"Mica"), Coerced(backdrop, L"_Mica"));
        VERIFY_IS_TRUE(BackdropKindFromWord(Coerced(backdrop, L"Acrylglas")) == BackdropKind::Acrylic);

        auto fit = ChoiceParam(ui::PictureFitChoices());
        VERIFY_IS_TRUE(fit.choices == std::vector<std::wstring>({ L"Fill", L"Fit", L"Tile", L"Center" }));
        VERIFY_ARE_EQUAL(std::wstring(L"Kacheln"), commandkit::ChoiceName(fit, L"Tile"));
        VERIFY_ARE_EQUAL(std::wstring(L"Tile"), Coerced(fit, L"Kacheln"));

        auto places = ChoiceParam(ui::FontPlaceChoices());
        VERIFY_ARE_EQUAL(FontPlaceCount, places.choices.size());

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);
            VERIFY_ARE_EQUAL(FontPlaceWord(place), places.choices[i]);
            VERIFY_ARE_EQUAL(ui::FontPlaceName(place), commandkit::ChoiceName(places, FontPlaceWord(place)));
            VERIFY_IS_TRUE(FontPlaceFromWord(Coerced(places, ui::FontPlaceName(place).c_str())) == place);
        }

        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"Fenstertitel"));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"_TitleBars"));
        VERIFY_ARE_EQUAL(std::wstring(L"Schrift: Registerkarten"), ui::FontLabelText(FontPlace::Tabs));
        VERIFY_ARE_EQUAL(std::wstring(L"Schrift Registerkarten: Bahnschrift, 9 epx."), ui::FontIsNowText(FontPlace::Tabs, ResolvedFont{ L"Bahnschrift", 9 }));

        auto areas = ChoiceParam(ui::AppearanceAreaChoices());
        VERIFY_IS_TRUE(areas.choices == std::vector<std::wstring>({ L"All", L"Fonts", L"Corners", L"PaneSpacing", L"Backdrop", L"Density", L"Panes" }));
        VERIFY_ARE_EQUAL(std::wstring(L"Bereichsabstand"), commandkit::ChoiceName(areas, L"PaneSpacing"));
        VERIFY_ARE_EQUAL(std::wstring(L"PaneSpacing"), Coerced(areas, L"Bereichsabstand"));
        VERIFY_ARE_EQUAL(std::wstring(L"Panes"), Coerced(areas, L"Bereiche"));
        VERIFY_ARE_EQUAL(std::wstring(L"All"), Coerced(areas, L"Alles"));
        VERIFY_ARE_EQUAL(std::wstring(L"Darstellung"), ui::UseDefaultsLabel(AppearanceArea::All));
        VERIFY_ARE_EQUAL(std::wstring(L"Bereichsabstand"), ui::UseDefaultsLabel(AppearanceArea::PaneSpacing));
        VERIFY_IS_TRUE(AppearanceAreaFromWord(Coerced(areas, L"Bereichsabstand")) == AppearanceArea::PaneSpacing);
    }

    // Before the names were translated, every language showed, and so took, the English labels
    // ("Window title bars", "Pane spacing"). A translated app still takes them, whole or by a start
    // that's clear, and gives the same English word; it doesn't show them, and _ still means the
    // English words only.
    TEST_METHOD(TranslatedAppStillTakesTheEnglishNames)
    {
        LookupReset reset;
        UseTranslatedText();

        auto places = ChoiceParam(ui::FontPlaceChoices());
        VERIFY_ARE_EQUAL(FontPlaceCount, places.choiceNames.size());
        VERIFY_ARE_EQUAL(FontPlaceCount, places.choiceEnglishNames.size());

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);
            VERIFY_ARE_EQUAL(FontPlaceWord(place), Coerced(places, FontPlaceLabel(place)));
            VERIFY_ARE_EQUAL(ui::FontPlaceName(place), places.choiceNames[i]);
        }

        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"Window title bars"));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"window title bars"));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"Window"));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"Fenster"));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"TitleBars"));
        VERIFY_ARE_EQUAL(std::wstring(L"PaneText"), Coerced(places, L"Pane text"));
        VERIFY_ARE_EQUAL(std::wstring(L"PaneText"), Coerced(places, L"Pane"));
        VERIFY_ARE_EQUAL(std::wstring(L"StatusBar"), Coerced(places, L"Status"));
        VERIFY_ARE_EQUAL(std::wstring(L"NodeEditor"), Coerced(places, L"Node editor"));
        VERIFY_IS_TRUE(FontPlaceFromWord(Coerced(places, L"Window title bars")) == FontPlace::TitleBars);
        VERIFY_ARE_EQUAL(std::wstring(L"Fenstertitel"), commandkit::ChoiceName(places, L"TitleBars"));

        // "Co" starts the translated Code and the English Counters and Command line.
        VERIFY_IS_FALSE(commandkit::MatchChoice(places, L"Co").has_value());
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"_TitleBars"));
        VERIFY_IS_FALSE(commandkit::MatchChoice(places, L"_Window title bars").has_value());
        VERIFY_IS_FALSE(commandkit::MatchChoice(places, L"_Window").has_value());
        VERIFY_IS_FALSE(commandkit::MatchChoice(places, L"_Fenstertitel").has_value());

        auto areas = ChoiceParam(ui::AppearanceAreaChoices());
        VERIFY_IS_TRUE(areas.choiceNames == std::vector<std::wstring>({ L"Alles", L"Schriften", L"Ecken", L"Bereichsabstand", L"Hintergrund", L"Dichte", L"Bereiche" }));
        VERIFY_IS_TRUE(areas.choiceEnglishNames == std::vector<std::wstring>({ L"All", L"Fonts", L"Corners", L"Pane spacing", L"Backdrop", L"Density", L"Panes" }));

        for (auto area : { AppearanceArea::All, AppearanceArea::Fonts, AppearanceArea::Corners, AppearanceArea::PaneSpacing, AppearanceArea::Backdrop, AppearanceArea::Density, AppearanceArea::Panes })
        {
            VERIFY_ARE_EQUAL(AppearanceAreaWord(area), Coerced(areas, AppearanceAreaLabel(area).c_str()));
        }

        VERIFY_ARE_EQUAL(std::wstring(L"PaneSpacing"), Coerced(areas, L"Pane spacing"));
        VERIFY_ARE_EQUAL(std::wstring(L"PaneSpacing"), Coerced(areas, L"Pane s"));
        VERIFY_ARE_EQUAL(std::wstring(L"PaneSpacing"), Coerced(areas, L"Bereichsabstand"));
        VERIFY_ARE_EQUAL(std::wstring(L"Panes"), Coerced(areas, L"Panes"));
        VERIFY_IS_TRUE(AppearanceAreaFromWord(Coerced(areas, L"Pane spacing")) == AppearanceArea::PaneSpacing);
        VERIFY_ARE_EQUAL(std::wstring(L"Bereichsabstand"), commandkit::ChoiceName(areas, L"PaneSpacing"));

        std::wstring why;
        VERIFY_IS_TRUE(commandkit::Coerce(areas, commandkit::Value(L"Pane"), why).IsNothing());
        VERIFY_IS_TRUE(commandkit::Coerce(areas, commandkit::Value(L"Bereich"), why).IsNothing());
        VERIFY_ARE_EQUAL(std::wstring(L"PaneSpacing"), Coerced(areas, L"_PaneSpacing"));
        VERIFY_IS_TRUE(commandkit::Coerce(areas, commandkit::Value(L"_Pane spacing"), why).IsNothing());

        // The others' English names are their words.
        VERIFY_IS_TRUE(ui::DensityChoices(true).englishNames.empty());
        VERIFY_IS_TRUE(ui::BackdropChoices(true).englishNames.empty());
        VERIFY_IS_TRUE(ui::PictureFitChoices().englishNames.empty());
    }

    // A place past the last has no word, key, label, or name.
    TEST_METHOD(NoNameForAPlaceThatIsntOne)
    {
        auto none = static_cast<FontPlace>(FontPlaceCount);
        VERIFY_ARE_EQUAL(std::wstring(), FontPlaceWord(none));
        VERIFY_ARE_EQUAL(std::wstring(), std::wstring(FontPlaceKey(none)));
        VERIFY_ARE_EQUAL(std::wstring(), std::wstring(FontPlaceLabel(none)));
        VERIFY_ARE_EQUAL(std::wstring(), ui::FontPlaceName(none));
    }

    // The English text the docking view ships shows what the commands showed before their names
    // came from it: the model's words and labels.
    TEST_METHOD(EnglishNamesAreTheWordsAndLabelsShownBefore)
    {
        LookupReset reset;
        commandkit::strings::SetLookup(commandkit::strings::ReswFolderLookup(tests::WindowingSourceRoot() / L"view" / L"Strings" / L"en-US"));

        for (size_t i = 0; i < FontPlaceCount; i++)
        {
            auto place = static_cast<FontPlace>(i);
            VERIFY_ARE_EQUAL(std::wstring(FontPlaceLabel(place)), ui::FontPlaceName(place));
        }

        for (auto area : { AppearanceArea::All, AppearanceArea::Fonts, AppearanceArea::Corners, AppearanceArea::PaneSpacing, AppearanceArea::Backdrop, AppearanceArea::Density, AppearanceArea::Panes })
        {
            VERIFY_ARE_EQUAL(AppearanceAreaLabel(area), ui::AppearanceAreaName(area));
        }

        for (auto density : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            VERIFY_ARE_EQUAL(DensityWord(density), ui::DensityName(density));
        }

        for (auto kind : { BackdropKind::Theme, BackdropKind::Color, BackdropKind::Picture, BackdropKind::Mica, BackdropKind::Acrylic })
        {
            VERIFY_ARE_EQUAL(BackdropKindWord(kind), ui::BackdropKindName(kind));
        }

        for (auto fit : { PictureFit::Fill, PictureFit::Fit, PictureFit::Tile, PictureFit::Center })
        {
            VERIFY_ARE_EQUAL(PictureFitWord(fit), ui::PictureFitName(fit));
        }

        VERIFY_ARE_EQUAL(std::wstring(L"Density is now Compact."), ui::DensityIsNowText(Density::Compact));
        VERIFY_ARE_EQUAL(std::wstring(L"The backdrop is now Acrylic."), ui::BackdropIsNowText(BackdropKind::Acrylic));
        VERIFY_ARE_EQUAL(std::wstring(L"Window title bars font"), ui::FontLabelText(FontPlace::TitleBars));
        VERIFY_ARE_EQUAL(std::wstring(L"Pane text font is now Segoe UI at 11 epx."), ui::FontIsNowText(FontPlace::PaneText, ResolvedFont{ L"Segoe UI", 11 }));
        VERIFY_ARE_EQUAL(std::wstring(L"Appearance"), ui::UseDefaultsLabel(AppearanceArea::All));
        VERIFY_ARE_EQUAL(std::wstring(L"Pane spacing"), ui::UseDefaultsLabel(AppearanceArea::PaneSpacing));

        // In English the names shown are the English names, so a start of one is still clear.
        auto places = ChoiceParam(ui::FontPlaceChoices());
        VERIFY_IS_TRUE(places.choiceNames == places.choiceEnglishNames);
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"Window"));
        VERIFY_ARE_EQUAL(std::wstring(L"TitleBars"), Coerced(places, L"Window title bars"));
        VERIFY_ARE_EQUAL(std::wstring(L"Window title bars"), commandkit::ChoiceName(places, L"TitleBars"));

        auto areas = ChoiceParam(ui::AppearanceAreaChoices());
        VERIFY_IS_TRUE(areas.choiceNames == areas.choiceEnglishNames);
        VERIFY_ARE_EQUAL(std::wstring(L"PaneSpacing"), Coerced(areas, L"Pane spacing"));
        VERIFY_IS_FALSE(commandkit::MatchChoice(areas, L"Pane").has_value());
    }
};
