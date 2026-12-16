// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "GlassDockingTests.h"

#include "GlassCommands.h"
#include "GlassDocking.h"

#include <cmath>
#include <stdexcept>

using namespace midiglass;

namespace
{
    std::vector<std::vector<docking::PaneId>> MainGroups(docking::Layout const& layout)
    {
        std::vector<std::vector<docking::PaneId>> groups{};
        for (auto const* group : layout.Groups(layout.MainWindow()->id))
        {
            groups.push_back(group->panes);
        }
        return groups;
    }

    docking::Node const& MainRoot(docking::Layout const& layout)
    {
        return *layout.MainWindow()->root;
    }

    docking::ShortcutKeyEvent Down(uint16_t key, uint8_t modifiers)
    {
        docking::ShortcutKeyEvent event{};
        event.key = key;
        event.modifiers = modifiers;
        event.down = true;
        return event;
    }

    double Share(docking::Node const& split, size_t index)
    {
        double total = 0;
        for (auto const weight : split.weights) { total += weight; }
        return total > 0 ? split.weights[index] / total : 0.0;
    }

    bool Near(double actual, double expected)
    {
        return std::abs(actual - expected) < 0.0001;
    }

    constexpr uint16_t KeyDelete = 0x2E;
    constexpr uint16_t KeyLeft = 0x25;
    constexpr uint16_t KeyF5 = 0x74;
    constexpr uint16_t KeyF6 = 0x75;
    constexpr uint16_t KeyOemMinus = 0xBD;
}

void GlassDockingTests::TheDefaultLayoutLooksLikeTheOldWindow()
{
    auto layout = MakeDefaultGlassLayout(0, 0, {});

    std::vector<std::vector<docking::PaneId>> const expected{
        { AddPaneId, OutlinePaneId },
        { PagePaneId },
        { MonitorPaneId },
        { InspectorPaneId },
    };
    VERIFY_IS_TRUE(MainGroups(layout) == expected);
    VERIFY_IS_TRUE(MainRoot(layout).orientation == docking::Orientation::Horizontal);

    // The page sits over what it sent.
    auto const page = layout.Find(PagePaneId);
    auto const monitor = layout.Find(MonitorPaneId);
    VERIFY_IS_TRUE(page.has_value() && monitor.has_value());
    auto const* column = layout.Parent(page->group);
    VERIFY_IS_NOT_NULL(column);
    VERIFY_IS_TRUE(column->orientation == docking::Orientation::Vertical);
    VERIFY_IS_TRUE(layout.Parent(monitor->group) == column);

    // Layout settings wait until they're asked for.
    VERIFY_IS_FALSE(layout.Contains(LayoutSettingsPaneId));
    VERIFY_ARE_EQUAL(layout.Windows().size(), static_cast<size_t>(1));
}

void GlassDockingTests::TheDefaultLayoutKeepsTheSizesFromBefore()
{
    // A 300 pixel left pane, wide enough for both of its tabs at 100% scaling, and the old 300 pixel inspector, in a 1500 pixel window.
    auto const standard = MakeDefaultGlassLayout(1500, 0, {});
    VERIFY_IS_TRUE(Near(Share(MainRoot(standard), 0), 300.0 / 1500.0));
    VERIFY_IS_TRUE(Near(Share(MainRoot(standard), 2), 300.0 / 1500.0));

    // Sizes somebody dragged to before the panes could move.
    GlassPaneSizes sizes{};
    sizes.LeftWidth = 320;
    sizes.InspectorWidth = 400;
    sizes.MonitorHeight = 200;
    auto kept = MakeDefaultGlassLayout(1500, 914, sizes);
    VERIFY_IS_TRUE(Near(Share(MainRoot(kept), 0), 320.0 / 1500.0));
    VERIFY_IS_TRUE(Near(Share(MainRoot(kept), 2), 400.0 / 1500.0));

    auto const* column = kept.Parent(kept.Find(PagePaneId)->group);
    VERIFY_IS_TRUE(Near(Share(*column, 1), 200.0 / 800.0));

    // A size from a damaged setting can't hide a pane.
    sizes.LeftWidth = 5;
    auto const clamped = MakeDefaultGlassLayout(1500, 0, sizes);
    VERIFY_IS_TRUE(Near(Share(MainRoot(clamped), 0), 300.0 / 1500.0));
}

void GlassDockingTests::EachPaneOpensWhereItBelongs()
{
    auto layout = MakeDefaultGlassLayout(0, 0, {});

    // Layout settings open as a tab beside the page.
    VERIFY_IS_TRUE(PlaceGlassPane(layout, LayoutSettingsPaneId));
    VERIFY_ARE_EQUAL(layout.Find(LayoutSettingsPaneId)->group, layout.Find(PagePaneId)->group);
    VERIFY_IS_TRUE(PlaceGlassPane(layout, SequencePaneId));
    VERIFY_ARE_EQUAL(layout.Find(SequencePaneId)->group, layout.Find(PagePaneId)->group);

    // Outline closed and opened again with nowhere remembered goes back beside Add.
    layout.Close(OutlinePaneId);
    layout.closedHints.erase(OutlinePaneId);
    VERIFY_IS_TRUE(PlaceGlassPane(layout, OutlinePaneId));
    VERIFY_ARE_EQUAL(layout.Find(OutlinePaneId)->group, layout.Find(AddPaneId)->group);

    // The monitor goes back under the page.
    layout.Close(MonitorPaneId);
    layout.closedHints.erase(MonitorPaneId);
    VERIFY_IS_TRUE(PlaceGlassPane(layout, MonitorPaneId));
    auto const* column = layout.Parent(layout.Find(MonitorPaneId)->group);
    VERIFY_IS_NOT_NULL(column);
    VERIFY_IS_TRUE(column->orientation == docking::Orientation::Vertical);
    VERIFY_IS_TRUE(layout.Parent(layout.Find(PagePaneId)->group) == column);

    // Somebody else's pane isn't placed.
    VERIFY_THROWS(PlaceGlassPane(layout, L"pane.steps"), std::invalid_argument);
}

void GlassDockingTests::ALostPagePaneIsPutBack()
{
    auto layout = MakeDefaultGlassLayout(0, 0, {});
    VERIFY_ARE_EQUAL(RestoreRequiredGlassPanes(layout).size(), static_cast<size_t>(0));

    layout.Close(PagePaneId);
    VERIFY_IS_FALSE(layout.Contains(PagePaneId));

    auto const restored = RestoreRequiredGlassPanes(layout);
    VERIFY_ARE_EQUAL(restored.size(), static_cast<size_t>(1));
    VERIFY_IS_TRUE(layout.Contains(PagePaneId));
    VERIFY_ARE_EQUAL(layout.Find(PagePaneId)->window, layout.MainWindow()->id);
}

void GlassDockingTests::ATextBoxKeepsItsEditingKeys()
{
    // Nothing typed into: every key goes to the commands.
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyDelete, commandkit::None), false) == GlassKeyRoute::Commands);

    // Typing: the box keeps its keys and the clipboard.
    VERIFY_IS_TRUE(RouteGlassKey(Down('A', commandkit::None), true) == GlassKeyRoute::FocusedControl);
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyDelete, commandkit::None), true) == GlassKeyRoute::FocusedControl);
    VERIFY_IS_TRUE(RouteGlassKey(Down('C', commandkit::Ctrl), true) == GlassKeyRoute::FocusedControl);
    VERIFY_IS_TRUE(RouteGlassKey(Down('Z', commandkit::Ctrl), true) == GlassKeyRoute::FocusedControl);
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyLeft, commandkit::Ctrl | commandkit::Shift), true) == GlassKeyRoute::FocusedControl);

    // But saving, running and moving between panes still work.
    VERIFY_IS_TRUE(RouteGlassKey(Down('S', commandkit::Ctrl), true) == GlassKeyRoute::CommandsWithoutPane);
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyF5, commandkit::None), true) == GlassKeyRoute::CommandsWithoutPane);
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyF6, commandkit::None), true) == GlassKeyRoute::Commands);
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyF6, commandkit::Shift), true) == GlassKeyRoute::Commands);
    VERIFY_IS_TRUE(RouteGlassKey(Down(KeyOemMinus, commandkit::Alt), true) == GlassKeyRoute::Commands);

    // Key-up always reaches the commands, so a two-key shortcut can finish.
    auto up = Down('A', commandkit::None);
    up.down = false;
    VERIFY_IS_TRUE(RouteGlassKey(up, true) == GlassKeyRoute::Commands);
}

void GlassDockingTests::ThePageKeysAreScopedToThePagePane()
{
    // The docking library names the focused pane's scope "pane:" and its id.
    VERIFY_ARE_EQUAL(std::wstring{ commands::SurfaceScope }, std::wstring{ L"pane:" } + PagePaneId);
}
