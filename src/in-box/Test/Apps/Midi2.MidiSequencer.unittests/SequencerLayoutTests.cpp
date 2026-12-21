// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerLayoutTests.h"
#include "SequencerLayout.h"

#include <stdexcept>

using namespace WEX::TestExecution;
using namespace midisequencer;

void SequencerLayoutTests::DefaultLayoutKeepsToolbarArrangementAndBottomEditors()
{
    for (auto const showMixer : { false, true })
    {
        auto const layout = MakeDefaultSequencerLayout(showMixer);
        VERIFY_IS_TRUE(layout.IsTidy());
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
        auto const& root = *layout.MainWindow()->root;
        VERIFY_IS_FALSE(root.isGroup);
        VERIFY_IS_TRUE(root.orientation == docking::Orientation::Vertical);
        VERIFY_ARE_EQUAL(size_t{ 3 }, root.children.size());
        VERIFY_IS_TRUE(root.children[0]->panes == std::vector<docking::PaneId>{ L"bar.toolbar" });
        VERIFY_IS_TRUE(root.children[1]->panes == std::vector<docking::PaneId>{ L"pane.arrangement" });
        auto const& editors = *root.children[2];
        VERIFY_IS_TRUE(IsClipEditorLayoutSlot(editors.panes.front()));
        VERIFY_ARE_EQUAL(showMixer, layout.Contains(L"pane.mixer"));
        VERIFY_ARE_EQUAL(showMixer ? std::wstring{ L"pane.mixer" } : editors.panes.front(), *editors.ActivePane());
        VERIFY_IS_FALSE(layout.Contains(L"pane.eventList"));
        VERIFY_IS_FALSE(layout.Contains(L"pane.stage"));
        VERIFY_IS_TRUE(MakeStoredSequencerLayout(layout).AllPanes() == layout.AllPanes());
    }
}

void SequencerLayoutTests::FixedPanesUseTheirDefaultHosts()
{
    auto layout = MakeDefaultSequencerLayout(false);
    auto const main = layout.MainWindow()->id;
    auto const editorGroup = layout.MainWindow()->root->children[2]->id;
    VERIFY_IS_TRUE(layout.Open(L"pane.mixer", PlaceFixedSequencerPane));
    VERIFY_ARE_EQUAL(main, layout.Find(L"pane.mixer")->window);
    VERIFY_ARE_EQUAL(editorGroup, layout.Find(L"pane.mixer")->group);
    VERIFY_IS_TRUE(layout.Open(L"pane.eventList", PlaceFixedSequencerPane));
    VERIFY_IS_TRUE(layout.Open(L"pane.stage", PlaceFixedSequencerPane));
    auto const events = layout.Find(L"pane.eventList")->window;
    auto const stage = layout.Find(L"pane.stage")->window;
    VERIFY_ARE_NOT_EQUAL(main, events);
    VERIFY_ARE_NOT_EQUAL(main, stage);
    VERIFY_ARE_NOT_EQUAL(events, stage);
    VERIFY_IS_TRUE(layout.Panes(events) == std::vector<docking::PaneId>{ L"pane.eventList" });
    VERIFY_IS_TRUE(layout.Panes(stage) == std::vector<docking::PaneId>{ L"pane.stage" });
    VERIFY_IS_TRUE(layout.IsTidy());

    docking::Layout missingFixed{};
    missingFixed.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditor:open" }));
    VERIFY_IS_TRUE(missingFixed.Open(L"pane.mixer", PlaceFixedSequencerPane));
    VERIFY_ARE_EQUAL(missingFixed.Find(L"pane.clipEditor:open")->group, missingFixed.Find(L"pane.mixer")->group);
    VERIFY_IS_TRUE(missingFixed.Open(L"bar.toolbar", PlaceFixedSequencerPane));
    VERIFY_IS_TRUE(missingFixed.Open(L"pane.arrangement", PlaceFixedSequencerPane));
    VERIFY_ARE_EQUAL(std::wstring{ L"bar.toolbar" }, missingFixed.Panes(missingFixed.MainWindow()->id).front());
    VERIFY_ARE_EQUAL(missingFixed.MainWindow()->id, missingFixed.Find(L"pane.arrangement")->window);
    VERIFY_IS_TRUE(missingFixed.IsTidy());
}

void SequencerLayoutTests::ToolsFloatFirstAndRetainTheirDockedPlacement()
{
    for (auto const& pane : { L"pane.script", L"pane.effects", L"pane.chords", L"pane.key" })
    {
        auto layout = MakeDefaultSequencerLayout(false);
        VERIFY_IS_FALSE(layout.Contains(pane));
        VERIFY_IS_TRUE(layout.Open(pane, PlaceFixedSequencerPane));
        auto const floating = layout.Find(pane)->window;
        VERIFY_ARE_NOT_EQUAL(layout.MainWindow()->id, floating);
        VERIFY_IS_TRUE(layout.Open(pane, PlaceFixedSequencerPane));
        VERIFY_ARE_EQUAL(floating, layout.Find(pane)->window);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
        VERIFY_IS_TRUE(layout.OpenBeside(pane, L"pane.arrangement", docking::Side::Right));
        auto const group = layout.Find(pane)->group;
        auto saved = MakeStoredSequencerLayout(layout);
        VERIFY_ARE_EQUAL(group, saved.Find(pane)->group);
        VERIFY_IS_TRUE(saved.Close(pane));
        VERIFY_IS_TRUE(saved.Open(pane, PlaceFixedSequencerPane));
        VERIFY_ARE_EQUAL(saved.MainWindow()->id, saved.Find(pane)->window);
        VERIFY_IS_TRUE(saved.Contains(pane));
        VERIFY_IS_TRUE(saved.Open(pane, PlaceFixedSequencerPane));
        VERIFY_IS_TRUE(saved.IsTidy());
    }
}

void SequencerLayoutTests::ChordsAndKeyOpenAsTabsTogether()
{
    // Whichever opens second goes beside the other as a tab, after it.
    for (auto const& [first, second] : { std::pair{ L"pane.chords", L"pane.key" }, std::pair{ L"pane.key", L"pane.chords" } })
    {
        auto layout = MakeDefaultSequencerLayout(false);
        VERIFY_IS_TRUE(layout.Open(first, PlaceFixedSequencerPane));
        VERIFY_IS_TRUE(layout.Open(second, PlaceFixedSequencerPane));
        auto const one = layout.Find(first);
        auto const two = layout.Find(second);
        VERIFY_ARE_EQUAL(one->group, two->group);
        VERIFY_ARE_NOT_EQUAL(layout.MainWindow()->id, one->window);
        VERIFY_ARE_EQUAL(one->index + 1, two->index);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
        VERIFY_IS_TRUE(layout.IsTidy());
    }
}

void SequencerLayoutTests::FirstChordsWindowStaysBesideTheRow()
{
    auto const below = FirstChordsBounds({ -500, -1600, 120, 87 }, { -2400, -1800, 2400, 1750 }, 144);
    VERIFY_ARE_EQUAL(-1245, below.x);
    VERIFY_ARE_EQUAL(-1501, below.y);
    VERIFY_ARE_EQUAL(1275, below.height);
    auto const above = FirstChordsBounds({ 200, 980, 80, 58 }, { 0, 0, 1920, 1040 }, 96);
    VERIFY_IS_TRUE(above.Bottom() < 980);
    auto const side = FirstChordsBounds({ 150, 260, 80, 58 }, { 0, 0, 1366, 728 }, 96);
    VERIFY_IS_TRUE(side.x > 230 && side.Bottom() <= 728);
    auto const small = FirstChordsBounds({ 300, 220, 60, 58 }, { 0, 0, 760, 650 }, 96);
    VERIFY_IS_TRUE(small.y > 278 && small.Bottom() <= 650 && small.Right() <= 760);
}

void SequencerLayoutTests::EditorTabsBecomeOneSlotWithoutChangingTheLiveLayout()
{
    docking::Layout live{};
    live.SetMainRoot(docking::Layout::MakeGroup(
        { L"pane.clipEditor:first", L"pane.mixer", L"pane.clipEditor:second", L"pane.eventList" }, 2));
    auto const original = live.AllPanes();
    auto const stored = MakeStoredSequencerLayout(live);
    auto const& group = *stored.MainWindow()->root;
    VERIFY_IS_TRUE(stored.IsTidy());
    VERIFY_ARE_EQUAL(size_t{ 3 }, group.panes.size());
    VERIFY_IS_TRUE(IsClipEditorLayoutSlot(group.panes[0]));
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.mixer" }, group.panes[1]);
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.eventList" }, group.panes[2]);
    VERIFY_ARE_EQUAL(size_t{ 0 }, group.active);
    VERIFY_IS_TRUE(original == live.AllPanes());
    VERIFY_ARE_EQUAL(size_t{ 2 }, live.MainWindow()->root->active);

    live.MainWindow()->root->active = 3;
    auto const fixedActive = MakeStoredSequencerLayout(live);
    VERIFY_ARE_EQUAL(size_t{ 2 }, fixedActive.MainWindow()->root->active);
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.eventList" }, *fixedActive.MainWindow()->root->ActivePane());
}

void SequencerLayoutTests::FloatingAndCollapsedGroupsKeepTheirPlacement()
{
    docking::Layout live{};
    live.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    docking::Placement placement{ { -1900, 100, 1400, 900 }, L"Second monitor", { -1920, 0, 1920, 1080 }, 144, true };
    auto const floating = live.AddFloatingWindow(
        docking::Layout::MakeGroup({ L"pane.clipEditor:floating" }), placement, L"Editing");
    live.Window(floating)->pinned = true;
    VERIFY_IS_TRUE(live.Fill(L"pane.clipEditor:floating"));

    docking::CollapsedGroup collapsed{};
    collapsed.group = docking::Layout::MakeGroup({ L"pane.clipEditor:collapsed", L"pane.eventList" }, 1);
    collapsed.edge = docking::Side::Right;
    collapsed.side = docking::Side::Bottom;
    collapsed.size = 410;
    collapsed.share = 0.3;
    collapsed.beside = { L"pane.arrangement" };
    VERIFY_IS_TRUE(live.AddCollapsed(live.MainWindow()->id, std::move(collapsed)));

    auto const stored = MakeStoredSequencerLayout(live);
    auto const& window = *stored.Window(floating);
    VERIFY_IS_TRUE(stored.IsTidy());
    VERIFY_IS_TRUE(window.placement == placement);
    VERIFY_IS_TRUE(window.pinned);
    VERIFY_ARE_EQUAL(std::wstring{ L"Editing" }, window.name);
    VERIFY_IS_TRUE(IsClipEditorLayoutSlot(window.filled));
    VERIFY_ARE_EQUAL(window.root->panes.front(), window.filled);
    auto const& saved = stored.MainWindow()->collapsed.front();
    VERIFY_IS_TRUE(IsClipEditorLayoutSlot(saved.group->panes.front()));
    VERIFY_ARE_EQUAL(size_t{ 1 }, saved.group->active);
    VERIFY_IS_TRUE(saved.edge == docking::Side::Right);
    VERIFY_IS_TRUE(saved.side == docking::Side::Bottom);
    VERIFY_ARE_EQUAL(410.0, saved.size);
    VERIFY_ARE_EQUAL(0.3, saved.share);
}

void SequencerLayoutTests::ReferencesDoNotRetainDocumentIds()
{
    docking::Layout live{};
    live.SetMainRoot(docking::Layout::MakeGroup(
        { L"pane.clipEditor:first", L"pane.clipEditor:second", L"pane.arrangement" }));
    docking::CollapsedGroup collapsed{};
    collapsed.group = docking::Layout::MakeGroup({ L"pane.mixer" });
    collapsed.beside = { L"pane.clipEditor:first", L"pane.clipEditor:second", L"pane.clipEditor:gone", L"pane.arrangement" };
    VERIFY_IS_TRUE(live.AddCollapsed(live.MainWindow()->id, std::move(collapsed)));
    live.closedHints[L"pane.clipEditor:closed"] = { live.MainWindow()->id, L"pane.arrangement", docking::Side::Bottom };
    live.closedHints[L"settings:appearance.style"] = { live.MainWindow()->id, L"pane.clipEditor:second", docking::Side::Right };
    live.closedHints[L"pane.stage"] = { live.MainWindow()->id, L"pane.clipEditor:gone", docking::Side::Left };

    auto const stored = MakeStoredSequencerLayout(live);
    auto const& beside = stored.MainWindow()->collapsed.front().beside;
    VERIFY_IS_TRUE(stored.IsTidy());
    VERIFY_ARE_EQUAL(size_t{ 2 }, beside.size());
    VERIFY_IS_TRUE(IsClipEditorLayoutSlot(beside.front()));
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.arrangement" }, beside.back());
    VERIFY_ARE_EQUAL(size_t{ 2 }, stored.closedHints.size());
    VERIFY_ARE_EQUAL(beside.front(), stored.closedHints.at(L"settings:appearance.style").nextTo);
    VERIFY_IS_TRUE(stored.closedHints.at(L"pane.stage").nextTo.empty());
    VERIFY_ARE_EQUAL(size_t{ 3 }, live.closedHints.size());
    VERIFY_ARE_EQUAL(size_t{ 4 }, live.MainWindow()->collapsed.front().beside.size());
}

void SequencerLayoutTests::EditorsDoNotKeepWhereTheyLastFloated()
{
    docking::Layout live{};
    live.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditor:first", L"pane.arrangement" }));
    docking::Placement placement{};
    placement.bounds = { 200, 100, 900, 600 };
    live.lastFloating[L"pane.clipEditor:first"] = placement;
    live.lastFloating[L"pane.clipEditorSlot:saved"] = placement;
    live.lastFloating[L"pane.mixer"] = placement;
    live.lastFloating[L"settings:tree"] = placement;

    auto const stored = MakeStoredSequencerLayout(live);
    VERIFY_ARE_EQUAL(size_t{ 2 }, stored.lastFloating.size());
    VERIFY_IS_TRUE(stored.lastFloating.at(L"pane.mixer") == placement);
    VERIFY_IS_TRUE(stored.lastFloating.at(L"settings:tree") == placement);
    VERIFY_ARE_EQUAL(size_t{ 4 }, live.lastFloating.size());
}

void SequencerLayoutTests::SlotsSurviveSavingAgain()
{
    docking::Layout live{};
    live.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditor:first" }));
    auto const floating = live.AddFloatingWindow(docking::Layout::MakeGroup({ L"pane.clipEditor:second" }), {});
    auto const once = MakeStoredSequencerLayout(live);
    auto const twice = MakeStoredSequencerLayout(once);
    VERIFY_IS_TRUE(twice.IsTidy());
    VERIFY_IS_TRUE(once.AllPanes() == twice.AllPanes());
    VERIFY_ARE_EQUAL(size_t{ 2 }, twice.AllPanes().size());
    VERIFY_ARE_NOT_EQUAL(twice.MainWindow()->root->panes.front(), twice.Window(floating)->root->panes.front());
}

void SequencerLayoutTests::InvalidLayoutIsRejected()
{
    docking::Layout live{};
    live.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditor:first" }));
    live.MainWindow()->root->panes.push_back(L"pane.clipEditor:first");
    VERIFY_IS_FALSE(live.IsTidy());
    bool rejected{ false };
    try
    {
        MakeStoredSequencerLayout(live);
    }
    catch (std::invalid_argument const&)
    {
        rejected = true;
    }
    VERIFY_IS_TRUE(rejected);
    VERIFY_ARE_EQUAL(size_t{ 2 }, live.MainWindow()->root->panes.size());
}

void SequencerLayoutTests::FullScreenStageGetsAHostWithoutCollapsedPeers()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    docking::Placement placement{ { -1900, 100, 1400, 900 }, L"Second monitor", { -1920, 0, 1920, 1080 }, 144, false };
    auto const oldHost = layout.AddFloatingWindow(docking::Layout::MakeGroup({ L"pane.stage" }), placement);
    layout.SetPinned(oldHost, true);
    VERIFY_IS_TRUE(layout.OpenBeside(L"pane.mixer", L"pane.stage", docking::Side::Right));
    VERIFY_IS_TRUE(layout.Collapse(layout.Find(L"pane.mixer")->group, docking::Side::Right));
    VERIFY_IS_TRUE(layout.IsTidy());

    auto const separate = FloatPaneSeparately(layout, L"pane.stage");
    VERIFY_ARE_NOT_EQUAL(docking::NoWindow, separate);
    VERIFY_ARE_NOT_EQUAL(oldHost, separate);
    VERIFY_IS_TRUE(layout.IsTidy());
    VERIFY_ARE_EQUAL(size_t{ 3 }, layout.AllPanes().size());
    VERIFY_ARE_EQUAL(oldHost, layout.Find(L"pane.mixer")->window);
    VERIFY_ARE_EQUAL(separate, layout.Find(L"pane.stage")->window);
    VERIFY_IS_TRUE(layout.Panes(separate) == std::vector<docking::PaneId>{ L"pane.stage" });
    VERIFY_IS_TRUE(layout.Window(separate)->placement == placement);
    VERIFY_IS_TRUE(layout.Window(separate)->pinned);
    VERIFY_IS_FALSE(layout.closedHints.contains(L"pane.stage"));
}

void SequencerLayoutTests::NewEditorsUseTheBottomGroup()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    auto const arrangement = layout.Find(L"pane.arrangement")->group;
    VERIFY_IS_TRUE(layout.Open(L"pane.clipEditor:first", PlaceNewClipEditor));
    auto const editor = layout.Find(L"pane.clipEditor:first")->group;
    VERIFY_ARE_NOT_EQUAL(arrangement, editor);
    VERIFY_ARE_EQUAL(arrangement, layout.MainWindow()->root->children.front()->id);
    VERIFY_ARE_EQUAL(editor, layout.MainWindow()->root->children.back()->id);
    VERIFY_IS_TRUE(layout.Open(L"pane.clipEditor:second", PlaceNewClipEditor));
    VERIFY_ARE_EQUAL(editor, layout.Find(L"pane.clipEditor:second")->group);
    VERIFY_IS_TRUE(layout.IsTidy());

    docking::Layout withMixer{};
    withMixer.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    VERIFY_IS_TRUE(withMixer.OpenBeside(L"pane.mixer", L"pane.arrangement", docking::Side::Bottom));
    VERIFY_IS_TRUE(withMixer.Open(L"pane.clipEditor:first", PlaceNewClipEditor));
    VERIFY_ARE_EQUAL(withMixer.Find(L"pane.mixer")->group, withMixer.Find(L"pane.clipEditor:first")->group);
    VERIFY_IS_TRUE(withMixer.IsTidy());

    docking::Layout withoutArrangement{};
    withoutArrangement.SetMainRoot(docking::Layout::MakeGroup({ L"bar.toolbar" }));
    VERIFY_IS_TRUE(withoutArrangement.Open(L"pane.clipEditor:first", PlaceNewClipEditor));
    VERIFY_ARE_NOT_EQUAL(withoutArrangement.Find(L"bar.toolbar")->group,
        withoutArrangement.Find(L"pane.clipEditor:first")->group);
    VERIFY_ARE_EQUAL(withoutArrangement.Find(L"pane.clipEditor:first")->group,
        withoutArrangement.MainWindow()->root->children.back()->id);
    VERIFY_IS_TRUE(withoutArrangement.IsTidy());
}

void SequencerLayoutTests::EmptyEditorSlotsCanBeReopened()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    docking::PaneId const slot{ L"pane.clipEditorSlot:saved" };
    auto const arrangement = layout.Find(L"pane.arrangement")->group;
    VERIFY_IS_TRUE(layout.Open(slot, PlaceNewClipEditor));
    VERIFY_ARE_NOT_EQUAL(arrangement, layout.Find(slot)->group);
    VERIFY_ARE_EQUAL(layout.Find(slot)->group, layout.MainWindow()->root->children.back()->id);
    VERIFY_IS_TRUE(layout.Close(slot));
    VERIFY_IS_TRUE(layout.Open(slot, PlaceNewClipEditor));
    VERIFY_ARE_NOT_EQUAL(arrangement, layout.Find(slot)->group);
    VERIFY_ARE_EQUAL(layout.MainWindow()->id, layout.Find(slot)->window);
    VERIFY_IS_TRUE(layout.IsTidy());
}

void SequencerLayoutTests::OpeningAnEditorConsumesAStoredSlotAndItsReferences()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    docking::Placement placement{ { -1900, 100, 1400, 900 }, L"Second monitor", { -1920, 0, 1920, 1080 }, 144, true };
    auto const floating = layout.AddFloatingWindow(docking::Layout::MakeGroup({ L"pane.clipEditor:old" }), placement);
    layout.SetPinned(floating, true);
    VERIFY_IS_TRUE(layout.Fill(L"pane.clipEditor:old"));
    docking::CollapsedGroup collapsed{};
    collapsed.group = docking::Layout::MakeGroup({ L"pane.mixer" });
    collapsed.beside = { L"pane.clipEditor:old" };
    VERIFY_IS_TRUE(layout.AddCollapsed(layout.MainWindow()->id, std::move(collapsed)));
    layout.closedHints[L"settings:appearance.style"] = { floating, L"pane.clipEditor:old", docking::Side::Right };
    auto stored = MakeStoredSequencerLayout(layout);
    auto const slot = stored.Window(floating)->root->panes.front();
    auto const group = stored.Window(floating)->root->id;

    VERIFY_IS_TRUE(stored.Open(L"pane.clipEditor:new", PlaceNewClipEditor));
    VERIFY_IS_FALSE(stored.Contains(slot));
    VERIFY_IS_FALSE(stored.Contains(L"pane.clipEditor:old"));
    VERIFY_ARE_EQUAL(group, stored.Find(L"pane.clipEditor:new")->group);
    VERIFY_ARE_EQUAL(floating, stored.Find(L"pane.clipEditor:new")->window);
    VERIFY_IS_TRUE(stored.Window(floating)->placement == placement);
    VERIFY_IS_TRUE(stored.Window(floating)->pinned);
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.clipEditor:new" }, stored.Window(floating)->filled);
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.clipEditor:new" }, stored.MainWindow()->collapsed.front().beside.front());
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.clipEditor:new" }, stored.closedHints.at(L"settings:appearance.style").nextTo);
    VERIFY_IS_TRUE(stored.IsTidy());
    VERIFY_ARE_EQUAL(slot, MakeStoredSequencerLayout(stored).Window(floating)->root->panes.front());
}

void SequencerLayoutTests::SavedSlotsAreUsedBeforeExistingEditorGroups()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditor:first" }));
    auto const floating = layout.AddFloatingWindow(docking::Layout::MakeGroup({ L"pane.clipEditor:second" }), {});
    auto stored = MakeStoredSequencerLayout(layout);
    stored.MainWindow()->root->panes.front() = L"pane.clipEditor:alreadyOpen";

    VERIFY_IS_TRUE(stored.Open(L"pane.clipEditor:new", PlaceNewClipEditor));
    VERIFY_ARE_EQUAL(floating, stored.Find(L"pane.clipEditor:new")->window);
    VERIFY_ARE_EQUAL(size_t{ 1 }, stored.MainWindow()->root->panes.size());
    VERIFY_IS_TRUE(stored.IsTidy());
}

void SequencerLayoutTests::OpeningACollapsedSlotKeepsItsPlacement()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    docking::CollapsedGroup collapsed{};
    collapsed.group = docking::Layout::MakeGroup({ L"pane.clipEditor:old" });
    collapsed.edge = docking::Side::Right;
    collapsed.side = docking::Side::Bottom;
    collapsed.size = 410;
    collapsed.share = 0.3;
    VERIFY_IS_TRUE(layout.AddCollapsed(layout.MainWindow()->id, std::move(collapsed)));
    auto stored = MakeStoredSequencerLayout(layout);
    auto const group = stored.MainWindow()->collapsed.front().group->id;

    VERIFY_IS_TRUE(stored.Open(L"pane.clipEditor:new", PlaceNewClipEditor));
    VERIFY_IS_TRUE(stored.Find(L"pane.clipEditor:new")->collapsed);
    VERIFY_ARE_EQUAL(group, stored.Find(L"pane.clipEditor:new")->group);
    auto const& placed = stored.MainWindow()->collapsed.front();
    VERIFY_IS_TRUE(placed.edge == docking::Side::Right);
    VERIFY_IS_TRUE(placed.side == docking::Side::Bottom);
    VERIFY_ARE_EQUAL(410.0, placed.size);
    VERIFY_ARE_EQUAL(0.3, placed.share);
    VERIFY_IS_TRUE(stored.IsTidy());
}

void SequencerLayoutTests::ReopeningAConsumedSlotLeavesOtherSlotsIntact()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditor:first", L"pane.arrangement" }));
    docking::Placement placement{ { 100, 50, 900, 600 }, L"Main monitor", { 0, 0, 1920, 1080 }, 96, false };
    auto const floating = layout.AddFloatingWindow(docking::Layout::MakeGroup({ L"pane.clipEditor:second" }), placement);
    layout.SetPinned(floating, true);
    VERIFY_IS_TRUE(layout.Fill(L"pane.clipEditor:second"));
    docking::CollapsedGroup collapsed{};
    collapsed.group = docking::Layout::MakeGroup({ L"pane.mixer" });
    collapsed.beside = { L"pane.clipEditor:second" };
    VERIFY_IS_TRUE(layout.AddCollapsed(layout.MainWindow()->id, std::move(collapsed)));
    layout.closedHints[L"settings:appearance.style"] = { floating, L"pane.clipEditor:second", docking::Side::Right };
    auto stored = MakeStoredSequencerLayout(layout);
    auto const first = stored.MainWindow()->root->panes.front();
    auto const second = stored.Window(floating)->root->panes.front();
    auto const firstGroup = stored.Find(first)->group;
    auto const secondGroup = stored.Find(second)->group;

    VERIFY_IS_TRUE(stored.Open(L"pane.clipEditor:new", PlaceNewClipEditor));
    VERIFY_IS_FALSE(stored.Contains(first));
    VERIFY_IS_FALSE(stored.closedHints.contains(first));
    VERIFY_ARE_EQUAL(firstGroup, stored.Find(L"pane.clipEditor:new")->group);

    VERIFY_IS_TRUE(stored.Open(first, PlaceNewClipEditor));
    VERIFY_ARE_EQUAL(firstGroup, stored.Find(first)->group);
    VERIFY_IS_TRUE(stored.Contains(second));
    VERIFY_ARE_EQUAL(secondGroup, stored.Find(second)->group);
    VERIFY_ARE_EQUAL(floating, stored.Find(second)->window);
    VERIFY_IS_TRUE(stored.Window(floating)->placement == placement);
    VERIFY_IS_TRUE(stored.Window(floating)->pinned);
    VERIFY_ARE_EQUAL(second, stored.Window(floating)->filled);
    VERIFY_ARE_EQUAL(second, stored.MainWindow()->collapsed.front().beside.front());
    VERIFY_ARE_EQUAL(second, stored.closedHints.at(L"settings:appearance.style").nextTo);
    VERIFY_IS_TRUE(stored.IsTidy());
}

void SequencerLayoutTests::AnAlreadySeparateStageKeepsItsHost()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.arrangement" }));
    docking::Placement placement{ { 100, 50, 900, 600 }, L"Main monitor", { 0, 0, 1920, 1080 }, 96, false };
    auto const host = layout.AddFloatingWindow(docking::Layout::MakeGroup({ L"pane.stage" }), placement, L"Performance");
    layout.SetPinned(host, true);

    VERIFY_ARE_EQUAL(host, FloatPaneSeparately(layout, L"pane.stage"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Performance" }, layout.Window(host)->name);
    VERIFY_IS_TRUE(layout.Window(host)->placement == placement);
    VERIFY_IS_TRUE(layout.Window(host)->pinned);
    VERIFY_IS_TRUE(layout.IsTidy());
}

void SequencerLayoutTests::FloatingFromMainKeepsOtherPanesAndRejectsMissingOnes()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.stage", L"pane.arrangement" }));
    auto const main = layout.MainWindow()->id;
    auto const separate = FloatPaneSeparately(layout, L"pane.stage");
    VERIFY_ARE_NOT_EQUAL(docking::NoWindow, separate);
    VERIFY_ARE_NOT_EQUAL(main, separate);
    VERIFY_ARE_EQUAL(main, layout.Find(L"pane.arrangement")->window);
    VERIFY_IS_TRUE(layout.Panes(separate) == std::vector<docking::PaneId>{ L"pane.stage" });

    auto const panes = layout.AllPanes();
    VERIFY_ARE_EQUAL(docking::NoWindow, FloatPaneSeparately(layout, L"missing"));
    VERIFY_IS_TRUE(layout.AllPanes() == panes);
    VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
    VERIFY_IS_TRUE(layout.IsTidy());
}

void SequencerLayoutTests::AClosedFloatingArrangementComesBackInTheMainWindow()
{
    auto layout = MakeDefaultSequencerLayout(false);
    auto const main = layout.MainWindow()->id;
    docking::Placement placement{ { 100, 50, 900, 600 }, L"Main monitor", { 0, 0, 1920, 1080 }, 96, false };
    auto const floating = layout.Float(L"pane.arrangement", placement);
    VERIFY_ARE_NOT_EQUAL(docking::NoWindow, floating);
    VERIFY_IS_TRUE(layout.CloseWindow(floating));
    VERIFY_IS_FALSE(layout.Contains(L"pane.arrangement"));
    VERIFY_IS_TRUE(layout.closedHints.at(L"pane.arrangement").floating.has_value());

    VERIFY_IS_TRUE(RestoreRequiredSequencerPanes(layout) == std::vector<docking::PaneId>{ L"pane.arrangement" });
    VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
    VERIFY_ARE_EQUAL(main, layout.Find(L"pane.arrangement")->window);
    VERIFY_IS_FALSE(layout.closedHints.contains(L"pane.arrangement"));
    auto const& root = *layout.MainWindow()->root;
    VERIFY_ARE_EQUAL(size_t{ 3 }, root.children.size());
    VERIFY_IS_TRUE(root.children[0]->panes == std::vector<docking::PaneId>{ L"bar.toolbar" });
    VERIFY_IS_TRUE(root.children[1]->panes == std::vector<docking::PaneId>{ L"pane.arrangement" });
    // About the space the default layout gives it, not half of the toolbar's.
    VERIFY_IS_TRUE(root.weights[1] > root.weights[2] * 0.8);
    VERIFY_IS_TRUE(layout.IsTidy());

    auto const panes = layout.AllPanes();
    VERIFY_IS_TRUE(RestoreRequiredSequencerPanes(layout).empty());
    VERIFY_IS_TRUE(layout.AllPanes() == panes);
}

void SequencerLayoutTests::AMissingToolbarAndArrangementComeBackInOrder()
{
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ L"pane.clipEditorSlot:default", L"pane.mixer" }));
    VERIFY_IS_TRUE((RestoreRequiredSequencerPanes(layout) == std::vector<docking::PaneId>{ L"bar.toolbar", L"pane.arrangement" }));
    auto const& root = *layout.MainWindow()->root;
    VERIFY_IS_FALSE(root.isGroup);
    VERIFY_ARE_EQUAL(size_t{ 3 }, root.children.size());
    VERIFY_IS_TRUE(root.children[0]->panes == std::vector<docking::PaneId>{ L"bar.toolbar" });
    VERIFY_IS_TRUE(root.children[1]->panes == std::vector<docking::PaneId>{ L"pane.arrangement" });
    VERIFY_IS_TRUE(root.children[2]->panes == (std::vector<docking::PaneId>{ L"pane.clipEditorSlot:default", L"pane.mixer" }));
    VERIFY_IS_TRUE(root.weights[1] > root.weights[2] * 0.8);
    VERIFY_IS_TRUE(layout.IsTidy());
}
