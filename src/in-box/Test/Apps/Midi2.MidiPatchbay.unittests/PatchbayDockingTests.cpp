// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbayDockingTests.h"

#include "PatchbayDocking.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace midipatchbay;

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

    constexpr uint16_t KeyA = 'A';
    constexpr uint16_t KeyDelete = 0x2E;
    constexpr uint16_t KeyF6 = 0x75;
    constexpr uint16_t KeyOemMinus = 0xBD;
}

void PatchbayDockingTests::TheDefaultLayoutLooksLikeTheOldWindow()
{
    auto const layout = MakeDefaultPatchbayLayout(0);

    std::vector<std::vector<docking::PaneId>> const expected{
        { StepsPaneId, EndpointsPaneId },
        { PatchPaneId },
        { InspectorPaneId },
    };
    VERIFY_IS_TRUE(MainGroups(layout) == expected);
    VERIFY_IS_FALSE(MainRoot(layout).isGroup);
    VERIFY_IS_TRUE(MainRoot(layout).orientation == docking::Orientation::Horizontal);

    // Memories and tags waits until it's asked for.
    VERIFY_IS_FALSE(layout.Contains(MemoriesPaneId));
    VERIFY_ARE_EQUAL(layout.Windows().size(), static_cast<size_t>(1));
}

void PatchbayDockingTests::TheDefaultLayoutGivesTheRestToTheCanvas()
{
    // The layout keeps weights as shares of the row, so compare each column's share of the total.
    auto const share = [](docking::Layout const& layout, size_t column)
    {
        auto const& weights = MainRoot(layout).weights;
        double total = 0;
        for (auto const weight : weights) { total += weight; }
        return total > 0 ? weights[column] / total : 0.0;
    };
    auto const near = [](double actual, double expected) { return std::abs(actual - expected) < 0.0001; };

    auto const defaults = MakeDefaultPatchbayLayout(1360);
    VERIFY_ARE_EQUAL(MainRoot(defaults).weights.size(), static_cast<size_t>(3));
    VERIFY_IS_TRUE(near(share(defaults, 0), 240.0 / 1360.0));
    VERIFY_IS_TRUE(near(share(defaults, 1), 760.0 / 1360.0));
    VERIFY_IS_TRUE(near(share(defaults, 2), 360.0 / 1360.0));

    // In a narrow window the canvas still keeps some room.
    auto const narrow = MakeDefaultPatchbayLayout(600);
    VERIFY_IS_TRUE(near(share(narrow, 0), 240.0 / 840.0));
    VERIFY_IS_TRUE(near(share(narrow, 1), 240.0 / 840.0));
    VERIFY_IS_TRUE(near(share(narrow, 2), 360.0 / 840.0));
}

void PatchbayDockingTests::EachPaneOpensWhereItBelongs()
{
    auto layout = MakeDefaultPatchbayLayout(0);

    // Memories and tags goes under the details.
    VERIFY_IS_TRUE(PlacePatchbayPane(layout, MemoriesPaneId));
    auto const memories = layout.Find(MemoriesPaneId);
    auto const inspector = layout.Find(InspectorPaneId);
    VERIFY_IS_TRUE(memories.has_value() && inspector.has_value());
    VERIFY_ARE_NOT_EQUAL(memories->group, inspector->group);
    auto const* column = layout.Parent(memories->group);
    VERIFY_IS_NOT_NULL(column);
    VERIFY_IS_TRUE(column->orientation == docking::Orientation::Vertical);
    VERIFY_IS_TRUE(layout.Parent(inspector->group) == column);

    // Steps closed and opened again with nowhere remembered goes back beside Endpoints.
    layout.Close(StepsPaneId);
    layout.closedHints.erase(StepsPaneId);
    VERIFY_IS_TRUE(PlacePatchbayPane(layout, StepsPaneId));
    VERIFY_ARE_EQUAL(layout.Find(StepsPaneId)->group, layout.Find(EndpointsPaneId)->group);

    // A pane that's open already is only brought to the front.
    VERIFY_IS_TRUE(PlacePatchbayPane(layout, PatchPaneId));
    VERIFY_ARE_EQUAL(MainGroups(layout).size(), static_cast<size_t>(4));

    // Somebody else's pane isn't placed.
    VERIFY_THROWS(PlacePatchbayPane(layout, L"pane.arrangement"), std::invalid_argument);
}

void PatchbayDockingTests::ALostPatchPaneIsPutBack()
{
    auto layout = MakeDefaultPatchbayLayout(0);
    VERIFY_ARE_EQUAL(RestoreRequiredPatchbayPanes(layout).size(), static_cast<size_t>(0));

    layout.Close(PatchPaneId);
    VERIFY_IS_FALSE(layout.Contains(PatchPaneId));

    auto const restored = RestoreRequiredPatchbayPanes(layout);
    VERIFY_ARE_EQUAL(restored.size(), static_cast<size_t>(1));
    VERIFY_IS_TRUE(restored[0] == PatchPaneId);

    // Back in the main window, between the palette and the details.
    auto const groups = MainGroups(layout);
    VERIFY_ARE_EQUAL(groups.size(), static_cast<size_t>(3));
    VERIFY_IS_TRUE(groups[1] == std::vector<docking::PaneId>{ PatchPaneId });
}

void PatchbayDockingTests::TraceOpensInAWindowOfItsOwn()
{
    auto layout = MakeDefaultPatchbayLayout(0);

    VERIFY_IS_TRUE(PlacePatchbayEditorPane(layout, TracePaneId));
    auto const window = layout.Find(TracePaneId)->window;
    VERIFY_ARE_NOT_EQUAL(window, layout.MainWindow()->id);
    VERIFY_ARE_EQUAL(layout.Panes(window).size(), static_cast<size_t>(1));

    // The patch keeps the middle of the main window to itself.
    VERIFY_ARE_EQUAL(MainGroups(layout).size(), static_cast<size_t>(3));
    VERIFY_IS_TRUE(MainGroups(layout)[1] == std::vector<docking::PaneId>{ PatchPaneId });

    // Opening it while it's open only brings it to the front.
    VERIFY_IS_TRUE(PlacePatchbayEditorPane(layout, TracePaneId));
    VERIFY_ARE_EQUAL(layout.Windows().size(), static_cast<size_t>(2));

    // Closed and opened again, it goes back to where its window was.
    docking::Placement placement{};
    placement.bounds = { 100, 120, 500, 400 };
    layout.SetPlacement(window, placement);
    auto const before = layout;
    VERIFY_IS_TRUE(layout.Close(TracePaneId));
    layout.RememberFloating(before);
    VERIFY_IS_TRUE(PlacePatchbayEditorPane(layout, TracePaneId));
    VERIFY_IS_TRUE(layout.Window(layout.Find(TracePaneId)->window)->placement.bounds == placement.bounds);

    // The other panes aren't editors.
    VERIFY_THROWS(PlacePatchbayEditorPane(layout, InspectorPaneId), std::invalid_argument);
}

void PatchbayDockingTests::TheScriptPaneOpensBesideTheDetails()
{
    auto layout = MakeDefaultPatchbayLayout(0);

    VERIFY_IS_TRUE(PlacePatchbayEditorPane(layout, ScriptPaneId));
    VERIFY_ARE_EQUAL(layout.Find(ScriptPaneId)->group, layout.Find(InspectorPaneId)->group);
    VERIFY_ARE_EQUAL(MainGroups(layout).size(), static_cast<size_t>(3));

    // Without the details, at the right edge, so the patch stays in sight.
    auto bare = MakeDefaultPatchbayLayout(0);
    VERIFY_IS_TRUE(bare.Close(InspectorPaneId));
    VERIFY_IS_TRUE(PlacePatchbayEditorPane(bare, ScriptPaneId));
    VERIFY_ARE_NOT_EQUAL(bare.Find(ScriptPaneId)->group, bare.Find(PatchPaneId)->group);
}

void PatchbayDockingTests::TheProfileBuilderOpensBesideTheDetails()
{
    auto const editors = PatchbayEditorPaneIds();
    VERIFY_IS_TRUE(std::find(editors.begin(), editors.end(), ProfileBuilderPaneId) != editors.end());

    auto layout = MakeDefaultPatchbayLayout(0);

    VERIFY_IS_TRUE(PlacePatchbayEditorPane(layout, ProfileBuilderPaneId));
    VERIFY_ARE_EQUAL(layout.Find(ProfileBuilderPaneId)->group, layout.Find(InspectorPaneId)->group);
    VERIFY_ARE_EQUAL(MainGroups(layout).size(), static_cast<size_t>(3));

    auto bare = MakeDefaultPatchbayLayout(0);
    VERIFY_IS_TRUE(bare.Close(InspectorPaneId));
    VERIFY_IS_TRUE(PlacePatchbayEditorPane(bare, ProfileBuilderPaneId));
    VERIFY_ARE_NOT_EQUAL(bare.Find(ProfileBuilderPaneId)->group, bare.Find(PatchPaneId)->group);
}

void PatchbayDockingTests::AnEarlierStepEditorPaneIsDroppedFromASavedLayout()
{
    // Earlier versions edited some steps in a pane of their own, and saved layouts can still have it.
    docking::PaneId const retired{ L"pane.stepEditor" };

    auto layout = MakeDefaultPatchbayLayout(0);
    VERIFY_IS_TRUE(layout.OpenBeside(retired, PatchPaneId, docking::Side::Center));
    VERIFY_IS_TRUE(PlacePatchbayEditorPane(layout, TracePaneId));
    VERIFY_ARE_NOT_EQUAL(layout.Float(retired, docking::Placement{}), docking::NoWindow);

    // What the window registers is all it knows, so starting docking drops the pane and its window.
    auto known = PatchbayPaneIds();
    for (auto const& pane : PatchbayEditorPaneIds()) { known.push_back(pane); }
    VERIFY_IS_TRUE(std::find(known.begin(), known.end(), retired) == known.end());

    layout.Reconcile(known);

    VERIFY_IS_FALSE(layout.Contains(retired));

    // The main window, and trace's own.
    VERIFY_ARE_EQUAL(layout.Windows().size(), static_cast<size_t>(2));
    VERIFY_IS_TRUE(layout.Contains(PatchPaneId));
    VERIFY_IS_TRUE(layout.Contains(TracePaneId));
}

void PatchbayDockingTests::ATextBoxKeepsItsKeysButF6AndThePaneMenus()
{
    using docking::ShortcutRoute;

    // Without a text box, every key goes to the commands.
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyDelete, commandkit::None), false) == ShortcutRoute::Registry);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyA, commandkit::Ctrl), false) == ShortcutRoute::Registry);

    // In one, typing and editing keys stay with the box.
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyDelete, commandkit::None), true) == ShortcutRoute::FocusedControl);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyA, commandkit::Ctrl), true) == ShortcutRoute::FocusedControl);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyOemMinus, commandkit::Ctrl), true) == ShortcutRoute::FocusedControl);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyF6, commandkit::Ctrl), true) == ShortcutRoute::FocusedControl);

    // But the keyboard can always leave it.
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyF6, commandkit::None), true) == ShortcutRoute::Registry);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyF6, commandkit::Shift), true) == ShortcutRoute::Registry);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyOemMinus, commandkit::Alt), true) == ShortcutRoute::Registry);
    VERIFY_IS_TRUE(RoutePatchbayKey(Down(KeyOemMinus, static_cast<uint8_t>(commandkit::Alt | commandkit::Shift)), true) == ShortcutRoute::Registry);

    // Key-up always goes to the commands, so a two-key shortcut can finish.
    auto up = Down(KeyA, commandkit::None);
    up.down = false;
    VERIFY_IS_TRUE(RoutePatchbayKey(up, true) == ShortcutRoute::Registry);
}
