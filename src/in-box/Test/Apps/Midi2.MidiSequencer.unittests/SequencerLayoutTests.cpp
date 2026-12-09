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
    live.closedHints[L"pane.settings"] = { live.MainWindow()->id, L"pane.clipEditor:second", docking::Side::Right };
    live.closedHints[L"pane.stage"] = { live.MainWindow()->id, L"pane.clipEditor:gone", docking::Side::Left };

    auto const stored = MakeStoredSequencerLayout(live);
    auto const& beside = stored.MainWindow()->collapsed.front().beside;
    VERIFY_IS_TRUE(stored.IsTidy());
    VERIFY_ARE_EQUAL(size_t{ 2 }, beside.size());
    VERIFY_IS_TRUE(IsClipEditorLayoutSlot(beside.front()));
    VERIFY_ARE_EQUAL(std::wstring{ L"pane.arrangement" }, beside.back());
    VERIFY_ARE_EQUAL(size_t{ 2 }, stored.closedHints.size());
    VERIFY_ARE_EQUAL(beside.front(), stored.closedHints.at(L"pane.settings").nextTo);
    VERIFY_IS_TRUE(stored.closedHints.at(L"pane.stage").nextTo.empty());
    VERIFY_ARE_EQUAL(size_t{ 3 }, live.closedHints.size());
    VERIFY_ARE_EQUAL(size_t{ 4 }, live.MainWindow()->collapsed.front().beside.size());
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
