// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the settings model (SettingsCatalog.h, SettingsStore.h): search order and what it
// finds, paths as the tree shows them, values as people read and write them, and the settings
// file keeping what it doesn't know.

#include "pch.h"

#include "SettingsCatalog.h"
#include "SettingsStore.h"
#include "..\settings\view\SettingsTitleLayout.h"

using namespace settingskit;
using commandkit::Value;

namespace
{
    Setting Make(_In_z_ wchar_t const* id, _In_z_ wchar_t const* tab, _In_z_ wchar_t const* label, _In_ Kind kind)
    {
        Setting setting;
        setting.id = id;
        setting.tab = tab;
        setting.label = label;
        setting.kind = kind;
        return setting;
    }

    Setting Number(_In_z_ wchar_t const* id, _In_z_ wchar_t const* tab, _In_z_ wchar_t const* label, _In_ double min, _In_ double max, _In_z_ wchar_t const* unit, _In_ int value)
    {
        auto setting = Make(id, tab, label, Kind::Number);
        setting.min = min;
        setting.max = max;
        setting.unit = unit;
        setting.defaultValue = Value(value);
        return setting;
    }

    // A small catalog; the "border" settings come in the opposite order to how search lists them.
    void Fill(_Inout_ Catalog& catalog)
    {
        VERIFY_IS_TRUE(catalog.AddArea({ L"editing", L"Editing", L"", L"\uE70F" }));
        VERIFY_IS_TRUE(catalog.AddArea({ L"view", L"View", L"", L"\uE7B3" }));
        VERIFY_IS_TRUE(catalog.AddArea({ L"view.panels", L"Panels", L"view", L"" }));
        VERIFY_IS_TRUE(catalog.AddTab({ L"editing.grid", L"editing", L"Grid" }));
        VERIFY_IS_TRUE(catalog.AddTab({ L"view.look", L"view", L"Look" }));
        VERIFY_IS_TRUE(catalog.AddTab({ L"view.panels.list", L"view.panels", L"List" }));

        auto outline = Make(L"view.outline", L"view.look", L"Outline", Kind::Switch);
        outline.description = L"Draws a thin line around each panel.";
        outline.keywords = { L"border" };
        outline.defaultValue = Value(false);
        VERIFY_IS_TRUE(catalog.AddSetting(std::move(outline)));

        auto highlight = Make(L"view.highlight", L"view.look", L"Highlight", Kind::Color);
        highlight.description = L"The border color of the selected panel.";
        highlight.defaultValue = Value(L"#FF0078D4");
        VERIFY_IS_TRUE(catalog.AddSetting(std::move(highlight)));

        VERIFY_IS_TRUE(catalog.AddSetting(Number(L"view.borderWidth", L"view.look", L"Border width", 0, 4, L"epx", 1)));

        auto density = Make(L"view.density", L"view.look", L"Density", Kind::Choice);
        density.description = L"How much room the controls take.";
        density.choices = { { Value(L"compact"), L"Compact" }, { Value(L"touch"), L"Touch (larger)" } };
        density.defaultValue = Value(L"compact");
        VERIFY_IS_TRUE(catalog.AddSetting(std::move(density)));

        auto textSize = Number(L"view.textSize", L"view.look", L"Text size", 8, 32, L"epx", 0);
        textSize.zeroLabel = L"Default";
        VERIFY_IS_TRUE(catalog.AddSetting(std::move(textSize)));

        auto gridSize = Number(L"editing.gridSize", L"editing.grid", L"Grid size", 1, 64, L"epx", 8);
        gridSize.description = L"How far apart the grid lines are.";
        VERIFY_IS_TRUE(catalog.AddSetting(std::move(gridSize)));

        auto snap = Make(L"editing.snap", L"editing.grid", L"Snap to grid", Kind::Switch);
        snap.description = L"Moves dragged items to the nearest grid line.";
        snap.defaultValue = Value(true);
        VERIFY_IS_TRUE(catalog.AddSetting(std::move(snap)));

        VERIFY_IS_TRUE(catalog.AddSetting(Number(L"view.panels.listWidth", L"view.panels.list", L"List width", 100, 400, L"", 200)));
    }

    struct Fixture
    {
        Catalog catalog;
        Store store{ catalog };

        Fixture()
        {
            Fill(catalog);
        }

        Setting const& Get(_In_z_ wchar_t const* id) const
        {
            auto setting = catalog.Find(id);
            THROW_HR_IF_NULL(E_INVALIDARG, setting);
            return *setting;
        }

        // Why Coerce turned a value down; empty when it took it.
        std::wstring Why(_In_z_ wchar_t const* id, _In_ Value const& value) const
        {
            std::wstring why;
            auto coerced = Coerce(Get(id), value, why);
            return coerced.IsNothing() ? why : std::wstring{};
        }
    };

    struct SearchResultsLayout
    {
        mutable double width{};
        mutable float left{};
        mutable float top{};
        mutable size_t invalidations{};

        double Width() const { return width; }
        double HorizontalOffset() const { return left; }
        double VerticalOffset() const { return top; }
        void Width(_In_ double value) const { width = value; ++invalidations; }
        void HorizontalOffset(_In_ double value) const { left = static_cast<float>(value); ++invalidations; }
        void VerticalOffset(_In_ double value) const { top = static_cast<float>(value); ++invalidations; }
    };
}

class SettingsModelTests : public WEX::TestClass<SettingsModelTests>
{
public:
    TEST_CLASS(SettingsModelTests);

    TEST_METHOD(TitleSearchShrinksTheSpacerBeforeTheBox)
    {
        auto const wide = ui::FitTitleSearch(640, 180, 28, 28, true, false);
        VERIFY_IS_TRUE(wide.showSearch);
        VERIFY_ARE_EQUAL(180.0, wide.spacer);
        auto const lessSpace = ui::FitTitleSearch(440, 180, 28, 28, true, false);
        VERIFY_IS_TRUE(lessSpace.showSearch);
        VERIFY_ARE_EQUAL(wide.searchWidth, lessSpace.searchWidth);
        VERIFY_IS_TRUE(lessSpace.spacer < wide.spacer);
        VERIFY_IS_TRUE(lessSpace.spacer + lessSpace.searchWidth + 28 <= 440);
        auto const narrow = ui::FitTitleSearch(310, 180, 28, 28, true, false);
        VERIFY_IS_TRUE(narrow.showSearch);
        VERIFY_ARE_EQUAL(0.0, narrow.spacer);
        VERIFY_IS_TRUE(narrow.searchWidth < lessSpace.searchWidth);
        VERIFY_IS_TRUE(narrow.searchWidth + 28 <= 310);
    }

    TEST_METHOD(TitleSearchKeepsActiveEditingAndRestoresThePreference)
    {
        bool const preference = true;
        auto const narrow = ui::FitTitleSearch(120, 180, 24, 28, preference, false);
        VERIFY_IS_FALSE(narrow.showSearch);
        VERIFY_IS_TRUE(narrow.spacer + 28 <= 120);
        // A click on Search, entered text or keyboard focus keeps a usable field in the same space.
        auto const editing = ui::FitTitleSearch(120, 180, 24, 28, preference, true);
        VERIFY_IS_TRUE(editing.showSearch);
        VERIFY_IS_TRUE(editing.searchWidth >= ui::MinimumTitleSearchWidth);
        VERIFY_IS_TRUE(editing.spacer + editing.searchWidth + 24 <= 120);
        auto const wider = ui::FitTitleSearch(640, 180, 24, 28, preference, false);
        VERIFY_IS_TRUE(wider.showSearch);
        VERIFY_IS_FALSE(ui::FitTitleSearch(640, 180, 24, 28, false, false).showSearch);
    }

    TEST_METHOD(TitleSearchFitsDifferentHostAndControlSizes)
    {
        for (auto const menu : { 24.0, 32.0, 48.0 })
        {
            for (auto const room : { 144.0, 230.0, 420.0, 980.0 })
            {
                for (auto const active : { false, true })
                {
                    auto const layout = ui::FitTitleSearch(room, 250, menu, menu, true, active);
                    auto const used = layout.spacer + (layout.showSearch ? layout.searchWidth + menu : menu);
                    VERIFY_IS_TRUE(used <= room);
                    VERIFY_IS_TRUE(layout.spacer >= 0);
                    VERIFY_IS_TRUE(layout.searchWidth >= 0);
                    if (active) { VERIFY_IS_TRUE(layout.showSearch); }
                }
            }
        }
    }

    TEST_METHOD(SearchResultsStopInvalidatingOnceArranged)
    {
        for (auto const bottom : { 32.0f, 31.1f })
        {
            SearchResultsLayout results;
            ui::PlaceSearchResults(results, results, 411.2f, 195, bottom);
            auto const firstPass = results.invalidations;
            VERIFY_IS_TRUE(firstPass > 0);
            for (size_t pass = 0; pass < 8; ++pass)
            {
                ui::PlaceSearchResults(results, results, 411.2f, 195, bottom);
            }
            VERIFY_ARE_EQUAL(firstPass, results.invalidations);
        }
    }

    TEST_METHOD(SearchResultsRefitWithoutAResizeFeedbackLoop)
    {
        SearchResultsLayout results;
        for (auto const width : { 1700.0f, 720.0f, 411.2f, 720.0f })
        {
            ui::PlaceSearchResults(results, results, width, width - 150, 33.6f);
            VERIFY_IS_TRUE(results.left >= 8);
            VERIFY_IS_TRUE(results.left + results.width <= static_cast<double>(width) - 8);
            auto const arranged = results.invalidations;
            ui::PlaceSearchResults(results, results, width, width - 150, 33.6f);
            VERIFY_ARE_EQUAL(arranged, results.invalidations);
        }
    }

    TEST_METHOD(CatalogTakesOnlyWhatFits)
    {
        Fixture f;
        VERIFY_IS_FALSE(f.catalog.AddArea({ L"view", L"Again" }));
        VERIFY_IS_FALSE(f.catalog.AddArea({ L"orphan", L"Orphan", L"missing" }));
        VERIFY_IS_FALSE(f.catalog.AddTab({ L"nowhere.tab", L"nowhere", L"Tab" }));
        VERIFY_IS_FALSE(f.catalog.AddSetting(Make(L"editing.snap", L"editing.grid", L"Again", Kind::Switch)));
        VERIFY_IS_FALSE(f.catalog.AddSetting(Make(L"nowhere.setting", L"nowhere.tab", L"Setting", Kind::Switch)));
        VERIFY_ARE_EQUAL(size_t{ 8 }, f.catalog.All().size());
    }

    TEST_METHOD(SearchFindsNamesFirstThenDescriptionsThenKeywords)
    {
        Fixture f;
        auto border = f.catalog.Search(L"BORDER");
        VERIFY_ARE_EQUAL(size_t{ 3 }, border.size());

        VERIFY_ARE_EQUAL(std::wstring(L"view.borderWidth"), border[0].setting->id);
        VERIFY_IS_TRUE(border[0].match == SearchResult::Match::Name);
        VERIFY_ARE_EQUAL(size_t{ 0 }, border[0].start);
        VERIFY_ARE_EQUAL(size_t{ 6 }, border[0].length);

        VERIFY_ARE_EQUAL(std::wstring(L"view.highlight"), border[1].setting->id);
        VERIFY_IS_TRUE(border[1].match == SearchResult::Match::Description);
        VERIFY_ARE_EQUAL(std::wstring(L"The border color of the selected panel."), border[1].matched);
        VERIFY_ARE_EQUAL(size_t{ 4 }, border[1].start);

        VERIFY_ARE_EQUAL(std::wstring(L"view.outline"), border[2].setting->id);
        VERIFY_IS_TRUE(border[2].match == SearchResult::Match::Keyword);

        // The names in a setting's list are found too.
        auto larger = f.catalog.Search(L"larger");
        VERIFY_ARE_EQUAL(size_t{ 1 }, larger.size());
        VERIFY_ARE_EQUAL(std::wstring(L"view.density"), larger[0].setting->id);
        VERIFY_IS_TRUE(larger[0].match == SearchResult::Match::Choice);
        VERIFY_ARE_EQUAL(std::wstring(L"Touch (larger)"), larger[0].matched);

        VERIFY_ARE_EQUAL(size_t{ 0 }, f.catalog.Search(L"   ").size());
        VERIFY_ARE_EQUAL(size_t{ 0 }, f.catalog.Search(L"nothing like this").size());
    }

    TEST_METHOD(SearchFindsPagesByNameAfterTheSettings)
    {
        // A page the app draws itself, with no settings of its own, is found by its name.
        Fixture f;
        VERIFY_IS_TRUE(f.catalog.AddTab({ L"view.sync", L"view", L"Clock and sync", L"", L"clock" }));
        auto sync = f.catalog.FindTab(L"view.sync");
        VERIFY_ARE_EQUAL(size_t{ 0 }, f.catalog.Search(L"Clock and sync").size());

        auto pages = f.catalog.SearchPages(L"  clock AND sync ");
        VERIFY_ARE_EQUAL(size_t{ 1 }, pages.size());
        VERIFY_ARE_EQUAL(sync, pages[0].tab);
        VERIFY_ARE_EQUAL(size_t{ 0 }, pages[0].start);
        VERIFY_ARE_EQUAL(size_t{ 14 }, pages[0].length);

        pages = f.catalog.SearchPages(L"SYNC");
        VERIFY_ARE_EQUAL(size_t{ 1 }, pages.size());
        VERIFY_ARE_EQUAL(size_t{ 10 }, pages[0].start);
        VERIFY_ARE_EQUAL(size_t{ 4 }, pages[0].length);

        // Picking it goes to the page, with no setting to mark.
        auto found = f.catalog.SearchAll(L"Clock and sync");
        VERIFY_ARE_EQUAL(size_t{ 1 }, found.size());
        VERIFY_IS_TRUE(std::holds_alternative<PageResult>(found[0]));
        auto target = TargetOf(found[0]);
        VERIFY_ARE_EQUAL(std::wstring(L"view.sync"), target.tab);
        VERIFY_IS_TRUE(target.setting.empty());

        // The settings keep their places, and the pages that match come after them.
        auto settings = f.catalog.Search(L"grid");
        auto grid = f.catalog.SearchAll(L"grid");
        VERIFY_ARE_EQUAL(size_t{ 2 }, settings.size());
        VERIFY_ARE_EQUAL(size_t{ 3 }, grid.size());

        for (size_t i = 0; i < settings.size(); i++)
        {
            auto result = std::get_if<SearchResult>(&grid[i]);
            VERIFY_IS_NOT_NULL(result);
            VERIFY_ARE_EQUAL(settings[i].setting, result->setting);
        }

        VERIFY_ARE_EQUAL(f.catalog.FindTab(L"editing.grid"), std::get<PageResult>(grid[2]).tab);
        target = TargetOf(grid[0]);
        VERIFY_ARE_EQUAL(std::wstring(L"editing.grid"), target.tab);
        VERIFY_ARE_EQUAL(std::wstring(L"editing.gridSize"), target.setting);

        // A result with nothing behind it goes nowhere.
        VERIFY_IS_TRUE(TargetOf(Found{}).tab.empty());
        VERIFY_IS_TRUE(TargetOf(Found{ PageResult{} }).tab.empty());

        VERIFY_ARE_EQUAL(size_t{ 0 }, f.catalog.SearchAll(L"   ").size());
        VERIFY_ARE_EQUAL(size_t{ 0 }, f.catalog.SearchAll(L"nothing like this").size());
    }

    TEST_METHOD(PathsIgnoreCaseAndSpaces)
    {
        Fixture f;
        auto list = f.catalog.FindTab(L"view.panels.list");
        auto width = f.catalog.Find(L"view.panels.listWidth");
        VERIFY_ARE_EQUAL(std::wstring(L"View > Panels > List"), f.catalog.PathOf(*list));
        VERIFY_ARE_EQUAL(std::wstring(L"View > Panels > List > List width"), f.catalog.PathOf(*width));

        VERIFY_ARE_EQUAL(width, f.catalog.FindByPath(L" view >panels>  LIST > list WIDTH "));
        VERIFY_ARE_EQUAL(width, f.catalog.FindByPath(L"view.panels.listWidth"));
        VERIFY_ARE_EQUAL(list, f.catalog.FindTabByPath(L"view > panels > list"));
        VERIFY_IS_NULL(f.catalog.FindByPath(L"View > Panels > List > Nothing"));
    }

    TEST_METHOD(DescribeReadsValuesAsPeopleDo)
    {
        Fixture f;
        VERIFY_ARE_EQUAL(std::wstring(L"On"), Describe(f.Get(L"editing.snap"), Value(true)));
        VERIFY_ARE_EQUAL(std::wstring(L"Off"), Describe(f.Get(L"editing.snap"), Value(false)));
        VERIFY_ARE_EQUAL(std::wstring(L"8 epx"), Describe(f.Get(L"editing.gridSize"), Value(8)));
        VERIFY_ARE_EQUAL(std::wstring(L"250"), Describe(f.Get(L"view.panels.listWidth"), Value(250)));
        VERIFY_ARE_EQUAL(std::wstring(L"Default"), Describe(f.Get(L"view.textSize"), Value(0)));
        VERIFY_ARE_EQUAL(std::wstring(L"Touch (larger)"), Describe(f.Get(L"view.density"), Value(L"touch")));
    }

    TEST_METHOD(ListsFindEntriesByValueNotByLabel)
    {
        // Two entries that read the same are still two entries, each found by its own value.
        std::vector<Choice> choices{ { Value(L"left"), L"Same" }, { Value(L"right"), L"Same" }, { Value(12), L"Twelve" } };
        VERIFY_ARE_EQUAL(size_t{ 0 }, FindChoice(choices, Value(L"left")));
        VERIFY_ARE_EQUAL(size_t{ 1 }, FindChoice(choices, Value(L"right")));

        // A number matches whether it's kept as a whole number or not, the way Describe reads it.
        VERIFY_ARE_EQUAL(size_t{ 2 }, FindChoice(choices, Value(12.0)));
        VERIFY_ARE_EQUAL(NoChoice, FindChoice(choices, Value(12.5)));

        // A label, other text, and an empty list find nothing.
        VERIFY_ARE_EQUAL(NoChoice, FindChoice(choices, Value(L"Same")));
        VERIFY_ARE_EQUAL(NoChoice, FindChoice(choices, Value(L"12")));
        VERIFY_ARE_EQUAL(NoChoice, FindChoice({}, Value(L"left")));

        // A number with a zero label: zero, or no value at all, is the zero entry.
        Fixture f;
        auto const& density = f.Get(L"view.density");
        VERIFY_ARE_EQUAL(size_t{ 1 }, FindChoice(density.choices, Value(L"touch")));
        std::vector<Choice> sizes{ { Value(0), L"Default" }, { Value(8), L"8 epx" } };
        VERIFY_ARE_EQUAL(size_t{ 0 }, FindChoice(sizes, Value(0)));
        VERIFY_ARE_EQUAL(size_t{ 0 }, FindChoice(sizes, Value()));
        VERIFY_ARE_EQUAL(size_t{ 1 }, FindChoice(sizes, Value(8.0)));
    }

    TEST_METHOD(FontsMatchExactlyBeforeIgnoringCase)
    {
        std::vector<std::wstring> families{ L"Segoe UI", L"SEGOE UI", L"segoe ui", L"Consolas" };
        VERIFY_ARE_EQUAL(size_t{ 2 }, FindFont(families, L"segoe ui"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, FindFont(families, L"SEGOE UI"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, FindFont(families, L"Segoe ui"));
        VERIFY_ARE_EQUAL(size_t{ 3 }, FindFont(families, L"CONSOLAS"));
        VERIFY_ARE_EQUAL(NoChoice, FindFont(families, L""));
        VERIFY_ARE_EQUAL(NoChoice, FindFont(families, L"Not Installed"));
    }

    TEST_METHOD(CoerceTakesWhatPeopleWriteAndSaysWhyNot)
    {
        Fixture f;
        std::wstring why;
        VERIFY_ARE_EQUAL(int64_t{ 16 }, Coerce(f.Get(L"editing.gridSize"), Value(L"16 epx"), why).AsInt());
        VERIFY_ARE_EQUAL(std::wstring(L"touch"), Coerce(f.Get(L"view.density"), Value(L"Touch"), why).AsText());
        VERIFY_IS_TRUE(Coerce(f.Get(L"editing.snap"), Value(L"yes"), why).AsBool());
        VERIFY_ARE_EQUAL(std::wstring(L"#FF2A2440"), Coerce(f.Get(L"view.highlight"), Value(L"#2a2440"), why).AsText());
        VERIFY_ARE_EQUAL(std::wstring(L""), why);

        VERIFY_ARE_EQUAL(std::wstring(L"Grid size goes from 1 to 64 epx."), f.Why(L"editing.gridSize", Value(100)));
        VERIFY_ARE_EQUAL(std::wstring(L"List width goes from 100 to 400."), f.Why(L"view.panels.listWidth", Value(500)));
        VERIFY_ARE_EQUAL(std::wstring(L"List width is a number from 100 to 400."), f.Why(L"view.panels.listWidth", Value(L"wide")));
        VERIFY_ARE_EQUAL(std::wstring(L"Text size is Default, or from 8 to 32 epx."), f.Why(L"view.textSize", Value(5)));
        VERIFY_ARE_EQUAL(std::wstring(L"Density takes one of: Compact, Touch (larger)."), f.Why(L"view.density", Value(L"Wide")));
        VERIFY_ARE_EQUAL(std::wstring(L"Snap to grid is on or off."), f.Why(L"editing.snap", Value(L"maybe")));
        VERIFY_ARE_EQUAL(std::wstring(L"Highlight is a color like #FF2A2440."), f.Why(L"view.highlight", Value(L"red")));
    }

    TEST_METHOD(SettingsFileKeepsUnknownValues)
    {
        Fixture f;
        VERIFY_IS_TRUE(f.store.FromJson(LR"({"format":1,"values":{"editing.snap":false,"future.thing":{"a":1},"editing.gridSize":"wrong"}})"));
        VERIFY_IS_FALSE(f.store.Get(L"editing.snap").AsBool());
        VERIFY_IS_TRUE(f.store.IsDefault(L"editing.gridSize"));

        auto text = f.store.ToJson();
        VERIFY_IS_TRUE(text.find(L"future.thing") != std::wstring::npos);
        VERIFY_IS_TRUE(text.find(L"gridSize") == std::wstring::npos);

        // What's kept survives the next save too.
        Fixture again;
        VERIFY_IS_TRUE(again.store.FromJson(text));
        VERIFY_IS_FALSE(again.store.Get(L"editing.snap").AsBool());
        VERIFY_IS_TRUE(again.store.ToJson().find(L"future.thing") != std::wstring::npos);

        std::wstring error;
        VERIFY_IS_FALSE(again.store.FromJson(L"not json", &error));
        VERIFY_ARE_EQUAL(std::wstring(L"The settings file isn't JSON."), error);
    }
};
