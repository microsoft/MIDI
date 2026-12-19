// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the dock model: every operation, the tidy-up rules, close and reopen, undo, and a
// long run of random operations that must never break the tree or lose a pane.

#include "pch.h"

#include "DockLayout.h"
#include "DockTransition.h"
#include "EscapeRule.h"
#include "LayoutHistory.h"
#include "PaneRegistrations.h"

#include <algorithm>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>

using namespace docking;

namespace
{
    // The demo's usual main window:
    //   H [ (browser, outline) | V [ (tracks) / (editor, assets, markers) ] ]
    Layout Sample()
    {
        Layout layout;
        std::vector<std::unique_ptr<Node>> right;
        right.push_back(Layout::MakeGroup({ L"tracks" }));
        right.push_back(Layout::MakeGroup({ L"editor", L"assets", L"markers" }));
        std::vector<std::unique_ptr<Node>> top;
        top.push_back(Layout::MakeGroup({ L"browser", L"outline" }));
        top.push_back(Layout::MakeSplit(Orientation::Vertical, std::move(right), { 1.7, 1 }));
        layout.SetMainRoot(Layout::MakeSplit(Orientation::Horizontal, std::move(top), { 1, 3 }));
        return layout;
    }

    NodeId GroupOf(_In_ Layout const& layout, _In_ PaneId const& pane)
    {
        auto place = layout.Find(pane);
        return place ? place->group : NoNode;
    }

    std::vector<std::vector<PaneId>> GroupPanes(_In_ Layout const& layout, _In_ WindowId window)
    {
        std::vector<std::vector<PaneId>> out;

        for (auto g : layout.Groups(window))
        {
            out.push_back(g->panes);
        }

        return out;
    }

    void VerifyTidy(_In_ Layout const& layout)
    {
        std::wstring problem;
        bool tidy = layout.IsTidy(&problem);

        if (!tidy)
        {
            WEX::Logging::Log::Comment(problem.c_str());
        }

        VERIFY_IS_TRUE(tidy);
    }

    Placement At(_In_ int x, _In_ int y)
    {
        Placement p;
        p.bounds = Rect{ x, y, 400, 300 };
        return p;
    }

    WindowId MainId(_In_ Layout const& layout)
    {
        return layout.MainWindow()->id;
    }
}

class ModelTests : public WEX::TestClass<ModelTests>
{
public:
    TEST_CLASS(ModelTests);

    TEST_METHOD(SampleIsTidy)
    {
        auto layout = Sample();
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Groups(MainId(layout)).size());
        VERIFY_ARE_EQUAL(size_t{ 6 }, layout.AllPanes().size());
    }

    TEST_METHOD(DockBelowJoinsTheColumn)
    {
        auto layout = Sample();
        // Tracks sits in a vertical split already, so Markers joins that split instead of nesting.
        VERIFY_IS_TRUE(layout.Dock(L"markers", GroupOf(layout, L"tracks"), Side::Bottom));
        VerifyTidy(layout);
        auto groups = GroupPanes(layout, MainId(layout));
        VERIFY_ARE_EQUAL(size_t{ 4 }, groups.size());
        VERIFY_IS_TRUE(groups[1] == std::vector<PaneId>{ L"tracks" });
        VERIFY_IS_TRUE(groups[2] == std::vector<PaneId>{ L"markers" });
        VERIFY_IS_TRUE((groups[3] == std::vector<PaneId>{ L"editor", L"assets" }));
        auto parent = layout.Parent(GroupOf(layout, L"markers"));
        VERIFY_IS_NOT_NULL(parent);
        VERIFY_ARE_EQUAL(size_t{ 3 }, parent->children.size());
    }

    TEST_METHOD(DockLeftNestsAcrossDirections)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Dock(L"markers", GroupOf(layout, L"tracks"), Side::Left));
        VerifyTidy(layout);
        auto parent = layout.Parent(GroupOf(layout, L"markers"));
        VERIFY_IS_NOT_NULL(parent);
        VERIFY_IS_TRUE(parent->orientation == Orientation::Horizontal);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), parent->children[1]->id);
    }

    TEST_METHOD(DockCenterAddsATabAndShowsIt)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Dock(L"outline", GroupOf(layout, L"editor"), Side::Center));
        VerifyTidy(layout);
        auto group = layout.FindNode(GroupOf(layout, L"editor"));
        VERIFY_ARE_EQUAL(size_t{ 4 }, group->panes.size());
        VERIFY_IS_TRUE(*group->ActivePane() == L"outline");
        VERIFY_IS_TRUE(layout.FindNode(GroupOf(layout, L"browser"))->panes == std::vector<PaneId>{ L"browser" });
    }

    TEST_METHOD(MovingTheLastPaneRemovesItsGroupAndSplit)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Dock(L"browser", GroupOf(layout, L"tracks"), Side::Center));
        VERIFY_IS_TRUE(layout.Dock(L"outline", GroupOf(layout, L"tracks"), Side::Center));
        VerifyTidy(layout);
        // The horizontal root had two children; with one gone, the vertical split is the root.
        auto root = layout.MainWindow()->root.get();
        VERIFY_IS_FALSE(root->isGroup);
        VERIFY_IS_TRUE(root->orientation == Orientation::Vertical);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Groups(MainId(layout)).size());
    }

    TEST_METHOD(DockingOntoItselfIsRefused)
    {
        auto layout = Sample();
        auto before = GroupPanes(layout, MainId(layout));
        VERIFY_IS_FALSE(layout.Dock(L"tracks", GroupOf(layout, L"tracks"), Side::Left));
        VERIFY_IS_FALSE(layout.Dock(L"editor", GroupOf(layout, L"editor"), Side::Center));
        VERIFY_IS_FALSE(layout.DockGroup(GroupOf(layout, L"editor"), GroupOf(layout, L"editor"), Side::Top));
        VERIFY_IS_FALSE(layout.Dock(L"nothing", GroupOf(layout, L"editor"), Side::Top));
        VERIFY_IS_FALSE(layout.Dock(L"editor", 9999, Side::Top));
        VERIFY_IS_TRUE(before == GroupPanes(layout, MainId(layout)));
    }

    TEST_METHOD(DockATabBesideItsOwnGroup)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Dock(L"editor", GroupOf(layout, L"editor"), Side::Right));
        VerifyTidy(layout);
        VERIFY_ARE_NOT_EQUAL(GroupOf(layout, L"editor"), GroupOf(layout, L"assets"));
        auto parent = layout.Parent(GroupOf(layout, L"editor"));
        VERIFY_IS_TRUE(parent->orientation == Orientation::Horizontal);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"assets"), parent->children[0]->id);
    }

    TEST_METHOD(DockAWholeGroup)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.DockGroup(GroupOf(layout, L"browser"), GroupOf(layout, L"editor"), Side::Right));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"outline"));
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Groups(MainId(layout)).size());
    }

    TEST_METHOD(FloatThenDockTheWindowBack)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"markers", At(100, 100));
        VERIFY_ARE_NOT_EQUAL(NoWindow, floating);
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
        VERIFY_IS_TRUE(layout.Window(floating)->placement.bounds == (Rect{ 100, 100, 400, 300 }));

        VERIFY_IS_FALSE(layout.DockWindowInto(MainId(layout), GroupOf(layout, L"markers"), Side::Left));
        VERIFY_IS_TRUE(layout.DockWindowInto(floating, GroupOf(layout, L"tracks"), Side::Bottom));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
        VERIFY_ARE_EQUAL(MainId(layout), layout.Find(L"markers")->window);
    }

    TEST_METHOD(FloatingTheOnlyPaneJustMovesItsWindow)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"markers", At(100, 100));
        VERIFY_ARE_EQUAL(floating, layout.Float(L"markers", At(500, 50)));
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
        VERIFY_ARE_EQUAL(500, layout.Window(floating)->placement.bounds.x);
    }

    TEST_METHOD(HeaderlessNavigationCanFloatAfterSettingsPagesTearOut)
    {
        for (auto const wholeGroup : { false, true })
        {
            Layout layout;
            layout.SetMainRoot(Layout::MakeGroup({ L"sequence" }));
            std::vector<std::unique_ptr<Node>> settings;
            settings.push_back(Layout::MakeGroup({ L"settings:tree" }));
            settings.push_back(Layout::MakeGroup({ L"settings:first", L"settings:second", L"settings:third" }));
            auto const host = layout.AddFloatingWindow(
                Layout::MakeSplit(Orientation::Horizontal, std::move(settings), { 1, 3 }), At(100, 100));
            VERIFY_IS_TRUE(layout.DockWindowInto(host, GroupOf(layout, L"sequence"), Side::Right));
            VerifyTidy(layout);
            auto const pages = wholeGroup ? layout.FloatGroup(GroupOf(layout, L"settings:first"), At(200, 200)) :
                layout.Float(L"settings:first", At(200, 200));
            VERIFY_ARE_NOT_EQUAL(NoWindow, pages);
            VERIFY_ARE_EQUAL(MainId(layout), layout.Find(L"settings:tree")->window);
            auto const pagePanes = layout.Panes(pages);
            auto const secondHost = layout.Find(L"settings:second")->window;
            auto const tree = layout.Float(L"settings:tree", At(300, 300));
            VERIFY_ARE_NOT_EQUAL(NoWindow, tree);
            VERIFY_ARE_NOT_EQUAL(pages, tree);
            VERIFY_IS_TRUE(layout.Panes(tree) == std::vector<PaneId>{ L"settings:tree" });
            VERIFY_IS_TRUE(layout.Panes(pages) == pagePanes);
            VERIFY_ARE_EQUAL(secondHost, layout.Find(L"settings:second")->window);
            VERIFY_ARE_EQUAL(MainId(layout), layout.Find(L"sequence")->window);
            VERIFY_ARE_EQUAL(size_t{ 5 }, layout.AllPanes().size());
            auto const windows = layout.Windows().size();
            VERIFY_ARE_EQUAL(tree, layout.Float(L"settings:tree", At(400, 400)));
            VERIFY_ARE_EQUAL(windows, layout.Windows().size());
            VerifyTidy(layout);
        }
    }

    TEST_METHOD(FloatingWindowsDockInsideThemselves)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"editor", At(0, 0));
        VERIFY_IS_TRUE(layout.Dock(L"assets", GroupOf(layout, L"editor"), Side::Right));
        VERIFY_IS_TRUE(layout.DockToEdge(L"markers", floating, Side::Top));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Panes(floating).size());
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Groups(floating).size());
        auto root = layout.Window(floating)->root.get();
        VERIFY_IS_TRUE(root->orientation == Orientation::Vertical);
    }

    TEST_METHOD(DockToTheWindowEdge)
    {
        auto layout = Sample();
        layout.Float(L"markers", At(0, 0));
        VERIFY_IS_TRUE(layout.DockToEdge(L"markers", MainId(layout), Side::Top));
        VerifyTidy(layout);
        auto root = layout.MainWindow()->root.get();
        VERIFY_IS_TRUE(root->orientation == Orientation::Vertical);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"markers"), root->children[0]->id);
        // The new piece gets about a quarter.
        VERIFY_IS_TRUE(root->weights[0] < root->weights[1] / 2.5);

        VERIFY_IS_TRUE(layout.DockGroupToEdge(GroupOf(layout, L"browser"), MainId(layout), Side::Right));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.MainWindow()->root->orientation == Orientation::Horizontal);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), layout.MainWindow()->root->children.back()->id);
    }

    TEST_METHOD(EdgeDockingAWindowIntoAnother)
    {
        auto layout = Sample();
        WindowId a = layout.Float(L"markers", At(0, 0));
        WindowId b = layout.Float(L"assets", At(0, 0));
        VERIFY_IS_FALSE(layout.DockWindowToEdge(a, a, Side::Left));
        VERIFY_IS_TRUE(layout.DockWindowToEdge(a, b, Side::Left));
        VerifyTidy(layout);
        VERIFY_IS_NULL(layout.Window(a));
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Panes(b).size());
    }

    TEST_METHOD(DockingTheOnlyPaneToItsOwnWindowEdgeIsRefused)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"markers", At(0, 0));
        VERIFY_IS_FALSE(layout.DockToEdge(L"markers", floating, Side::Left));
        VERIFY_IS_FALSE(layout.DockGroupToEdge(GroupOf(layout, L"markers"), floating, Side::Left));
    }

    TEST_METHOD(ClosedTabComesBackToItsGroup)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Close(L"assets"));
        VERIFY_IS_FALSE(layout.Contains(L"assets"));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.Open(L"assets"));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"editor"), GroupOf(layout, L"assets"));
    }

    TEST_METHOD(ClosedGroupComesBackBesideItsNeighbor)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Close(L"tracks"));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.Open(L"tracks"));
        VerifyTidy(layout);
        auto parent = layout.Parent(GroupOf(layout, L"tracks"));
        VERIFY_IS_NOT_NULL(parent);
        VERIFY_IS_TRUE(parent->orientation == Orientation::Vertical);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), parent->children[0]->id);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"editor"), parent->children[1]->id);
    }

    TEST_METHOD(ClosingAFloatingWindowClosesItsPanes)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"markers", At(0, 0));
        VERIFY_IS_FALSE(layout.CloseWindow(MainId(layout)));
        VERIFY_IS_TRUE(layout.CloseWindow(floating));
        VERIFY_IS_NULL(layout.Window(floating));
        VERIFY_IS_FALSE(layout.Contains(L"markers"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
        // Its window is gone, but its hint keeps the window's placement, so it opens in a new
        // floating window there, not with the fallback, and the main window doesn't change.
        auto const mainGroups = GroupPanes(layout, MainId(layout));
        bool usedFallback = false;
        VERIFY_IS_TRUE(layout.Open(L"markers", [&](Layout&, PaneId const&) { usedFallback = true; return false; }));
        VerifyTidy(layout);
        VERIFY_IS_FALSE(usedFallback);
        auto const place = layout.Find(L"markers");
        VERIFY_IS_TRUE(place.has_value());
        auto const reopened = layout.Window(place->window);
        VERIFY_IS_NOT_NULL(reopened);
        VERIFY_IS_FALSE(reopened->isMain);
        VERIFY_IS_TRUE(reopened->id != floating);
        VERIFY_IS_TRUE(reopened->placement == At(0, 0));
        VERIFY_IS_TRUE(layout.Panes(reopened->id) == std::vector<PaneId>{ L"markers" });
        VERIFY_IS_TRUE(GroupPanes(layout, MainId(layout)) == mainGroups);
    }

    TEST_METHOD(ClosedPaneWithNothingSavedOpensWithTheFallback)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"markers", At(0, 0));
        VERIFY_IS_TRUE(layout.CloseWindow(floating));
        // With its hint forgotten there's nowhere saved: a tab in the main window's first group.
        VERIFY_IS_TRUE(layout.Forget(L"markers"));
        VERIFY_IS_TRUE(layout.Open(L"markers"));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"markers"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
    }

    TEST_METHOD(OpenUsesTheAppsFallback)
    {
        auto layout = Sample();
        bool called = false;
        VERIFY_IS_TRUE(layout.Open(L"navigator", [&](Layout& l, PaneId const& p)
            {
                called = true;
                return l.Float(p, At(10, 10)) != NoWindow || l.AddTab(p, l.Groups(l.MainWindow()->id).back()->id);
            }));
        VERIFY_IS_TRUE(called);
        VERIFY_IS_TRUE(layout.Contains(L"navigator"));
        VerifyTidy(layout);
    }

    TEST_METHOD(OpenBesideEachSide)
    {
        struct Case
        {
            Side side;
            Orientation orientation;
            bool before;
        };

        // Tracks sits in a vertical column: above and below join it, left and right nest a row.
        for (auto const& c : { Case{ Side::Left, Orientation::Horizontal, true }, Case{ Side::Right, Orientation::Horizontal, false }, Case{ Side::Top, Orientation::Vertical, true }, Case{ Side::Bottom, Orientation::Vertical, false } })
        {
            auto layout = Sample();
            VERIFY_IS_TRUE(layout.OpenBeside(L"navigator", L"tracks", c.side, 0.25));
            VerifyTidy(layout);
            VERIFY_IS_TRUE(layout.FindNode(GroupOf(layout, L"navigator"))->panes == std::vector<PaneId>{ L"navigator" });
            size_t index = 0;
            auto parent = layout.Parent(GroupOf(layout, L"navigator"), &index);
            VERIFY_IS_NOT_NULL(parent);
            VERIFY_IS_TRUE(parent->orientation == c.orientation);
            size_t other = c.before ? index + 1 : index - 1;
            VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), parent->children[other]->id);
            double pair = parent->weights[index] + parent->weights[other];
            VERIFY_IS_TRUE(std::abs(parent->weights[index] / pair - 0.25) < 1e-9);
        }

        // No share: half. Center: a tab, showing.
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.OpenBeside(L"navigator", L"browser", Side::Right));
        size_t index = 0;
        auto parent = layout.Parent(GroupOf(layout, L"navigator"), &index);
        VERIFY_ARE_EQUAL(parent->weights[index], parent->weights[index - 1]);
        VERIFY_IS_TRUE(layout.OpenBeside(L"messages", L"editor", Side::Center));
        VERIFY_ARE_EQUAL(GroupOf(layout, L"editor"), GroupOf(layout, L"messages"));
        VERIFY_IS_TRUE(*layout.FindNode(GroupOf(layout, L"editor"))->ActivePane() == L"messages");
        VerifyTidy(layout);
    }

    TEST_METHOD(OpenBesideMovesAnOpenPane)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.OpenBeside(L"outline", L"tracks", Side::Right, 0.4));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.FindNode(GroupOf(layout, L"browser"))->panes == std::vector<PaneId>{ L"browser" });
        size_t index = 0;
        auto parent = layout.Parent(GroupOf(layout, L"outline"), &index);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), parent->children[index - 1]->id);
        VERIFY_ARE_EQUAL(size_t{ 6 }, layout.AllPanes().size());

        // A tab beside its own group, and as a tab where it already is.
        VERIFY_IS_TRUE(layout.OpenBeside(L"assets", L"editor", Side::Bottom));
        VERIFY_ARE_NOT_EQUAL(GroupOf(layout, L"editor"), GroupOf(layout, L"assets"));
        VERIFY_IS_TRUE(layout.OpenBeside(L"markers", L"editor", Side::Center));
        VERIFY_IS_TRUE(*layout.FindNode(GroupOf(layout, L"editor"))->ActivePane() == L"markers");
        VerifyTidy(layout);
    }

    TEST_METHOD(OpenBesideAMissingTargetOpensWhereItWould)
    {
        auto layout = Sample();
        bool called = false;
        auto fallback = [&](Layout& l, PaneId const& p)
        {
            called = true;
            return l.AddTab(p, GroupOf(l, L"tracks"));
        };

        VERIFY_IS_TRUE(layout.OpenBeside(L"navigator", L"nowhere", Side::Left, 0.3, fallback));
        VERIFY_IS_TRUE(called);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), GroupOf(layout, L"navigator"));

        // Without a fallback: a tab in the main window's first group.
        VERIFY_IS_TRUE(layout.OpenBeside(L"messages", L"nowhere", Side::Right));
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"messages"));

        // Beside itself, or an open pane with the target missing: it stays, showing.
        auto before = GroupPanes(layout, MainId(layout));
        VERIFY_IS_TRUE(layout.OpenBeside(L"outline", L"nowhere", Side::Left));
        VERIFY_IS_TRUE(layout.OpenBeside(L"tracks", L"tracks", Side::Left));
        VERIFY_IS_TRUE(before == GroupPanes(layout, MainId(layout)));
        VERIFY_IS_TRUE(*layout.FindNode(GroupOf(layout, L"outline"))->ActivePane() == L"outline");
        VerifyTidy(layout);
    }

    TEST_METHOD(OpenBesideAPaneInAFloatingWindow)
    {
        auto layout = Sample();
        WindowId floating = layout.Float(L"markers", At(100, 100));
        VERIFY_IS_TRUE(layout.OpenBeside(L"navigator", L"markers", Side::Bottom, 0.5));
        VERIFY_IS_TRUE(layout.OpenBeside(L"tracks", L"markers", Side::Left));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(floating, layout.Find(L"navigator")->window);
        VERIFY_ARE_EQUAL(floating, layout.Find(L"tracks")->window);
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Groups(floating).size());
        auto root = layout.Window(floating)->root.get();
        VERIFY_IS_TRUE(root->orientation == Orientation::Vertical);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"navigator"), root->children[1]->id);
    }

    TEST_METHOD(OpenBesideACollapsedGroupJoinsItsTabs)
    {
        auto layout = Sample();
        NodeId bottom = GroupOf(layout, L"editor");
        VERIFY_IS_TRUE(layout.Collapse(bottom, Side::Bottom));

        VERIFY_IS_TRUE(layout.OpenBeside(L"navigator", L"assets", Side::Left));
        VERIFY_IS_TRUE(layout.OpenBeside(L"outline", L"assets", Side::Top));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(bottom, GroupOf(layout, L"navigator"));
        VERIFY_ARE_EQUAL(bottom, GroupOf(layout, L"outline"));
        VERIFY_IS_TRUE(layout.Find(L"outline")->collapsed);
        VERIFY_IS_TRUE(*layout.FindNode(bottom)->ActivePane() == L"outline");
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.MainWindow()->collapsed.size());
        VERIFY_IS_TRUE(layout.FindNode(GroupOf(layout, L"browser"))->panes == std::vector<PaneId>{ L"browser" });
    }

    TEST_METHOD(EmptyMainWindowTakesTheNextPane)
    {
        Layout layout;
        VERIFY_IS_NULL(layout.MainWindow()->root.get());
        VERIFY_IS_TRUE(layout.Open(L"tracks"));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.MainWindow()->root->isGroup);

        WindowId floating = layout.Float(L"tracks", At(0, 0));
        VERIFY_IS_NULL(layout.MainWindow()->root.get());
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.DockWindowToEdge(floating, MainId(layout), Side::Left));
        VERIFY_IS_TRUE(layout.MainWindow()->root->isGroup);
    }

    TEST_METHOD(ReorderKeepsTheShowingTab)
    {
        auto layout = Sample();
        NodeId g = GroupOf(layout, L"editor");
        layout.Activate(L"assets");
        VERIFY_IS_TRUE(layout.Reorder(g, 2, 0));
        auto group = layout.FindNode(g);
        VERIFY_IS_TRUE((group->panes == std::vector<PaneId>{ L"markers", L"editor", L"assets" }));
        VERIFY_IS_TRUE(*group->ActivePane() == L"assets");
        VERIFY_IS_FALSE(layout.Reorder(g, 0, 3));
        VERIFY_IS_FALSE(layout.Reorder(g, 1, 1));
    }

    TEST_METHOD(SplitterMovesWithinLimits)
    {
        auto layout = Sample();
        NodeId split = layout.MainWindow()->root->id;
        VERIFY_IS_TRUE(layout.MoveSplitter(split, 1, 0.10));
        auto const& w = layout.MainWindow()->root->weights;
        VERIFY_IS_TRUE(std::abs(w[0] / (w[0] + w[1]) - 0.35) < 1e-9);
        VERIFY_IS_TRUE(layout.MoveSplitter(split, 1, -5.0));
        VERIFY_IS_TRUE(std::abs(w[0] / (w[0] + w[1]) - 0.05) < 1e-9);
        VERIFY_IS_FALSE(layout.MoveSplitter(split, 1, -0.1));
        VERIFY_IS_FALSE(layout.MoveSplitter(split, 0, 0.1));
        VERIFY_IS_FALSE(layout.MoveSplitter(GroupOf(layout, L"tracks"), 1, 0.1));
        VERIFY_IS_FALSE(layout.SetWeights(split, { 1, 0 }));
        VERIFY_IS_TRUE(layout.SetWeights(split, { 1, 1 }));
    }

    TEST_METHOD(FillLastsUntilThePaneLeaves)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Fill(L"tracks"));
        VERIFY_IS_TRUE(layout.MainWindow()->filled == L"tracks");
        layout.Float(L"tracks", At(0, 0));
        VERIFY_IS_TRUE(layout.MainWindow()->filled.empty());
        VERIFY_IS_TRUE(layout.Fill(L"editor"));
        VERIFY_IS_TRUE(layout.Unfill(MainId(layout)));
        VERIFY_IS_FALSE(layout.Unfill(MainId(layout)));
    }

    TEST_METHOD(EscLeavesFillOnlyWhenNothingElseUsesIt)
    {
        EscapeState state;
        VERIFY_IS_TRUE(WhoGetsEscape(state) == EscapeOwner::Nobody);
        state.windowFilled = true;
        VERIFY_IS_TRUE(WhoGetsEscape(state) == EscapeOwner::LeaveFill);
        state.modifiers = true;
        VERIFY_IS_TRUE(WhoGetsEscape(state) == EscapeOwner::Nobody);

        // Not filled: a slid-out pane, a text box, and the pane's content keep Esc as before.
        EscapeState plain;
        plain.paneUsesEscape = true;
        VERIFY_IS_TRUE(WhoGetsEscape(plain) == EscapeOwner::PaneContent);
        plain.slidOut = true;
        VERIFY_IS_TRUE(WhoGetsEscape(plain) == EscapeOwner::SlideOut);
    }

    TEST_METHOD(EscGoesToEachUserInOrder)
    {
        // Everything wants Esc; take each owner away in turn and the next one in line gets it.
        EscapeState state{ true, true, true, true, true, true, true, true, false };
        bool* flags[] = { &state.switcher, &state.keyboardMove, &state.dragging, &state.popupOpen, &state.slidOut, &state.editorFocused, &state.paneUsesEscape, &state.windowFilled };
        EscapeOwner order[] = { EscapeOwner::Switcher, EscapeOwner::KeyboardMove, EscapeOwner::Drag, EscapeOwner::Popup, EscapeOwner::SlideOut, EscapeOwner::Editor, EscapeOwner::PaneContent, EscapeOwner::LeaveFill };

        for (size_t i = 0; i < std::size(order); i++)
        {
            VERIFY_IS_TRUE(WhoGetsEscape(state) == order[i]);
            *flags[i] = false;
        }

        VERIFY_IS_TRUE(WhoGetsEscape(state) == EscapeOwner::Nobody);

        // Modifiers don't stop the modes that take every key, or a menu closing.
        EscapeState held{ true, false, false, false, false, false, false, true, true };
        VERIFY_IS_TRUE(WhoGetsEscape(held) == EscapeOwner::Switcher);
        held.switcher = false;
        held.popupOpen = true;
        VERIFY_IS_TRUE(WhoGetsEscape(held) == EscapeOwner::Popup);
    }

    TEST_METHOD(EscPutsBackWhatTheDragMoved)
    {
        // The manager's own drag: Esc puts back a floating window it moved whole (the Settings grip,
        // or a window's only tab or whole group), and a torn-off window goes back as its panes.
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true, .escape = true }) == DragEnd::PutWindowBack);
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true, .escape = true, .tornOff = true }) == DragEnd::PutTornOffBack);

        // Letting go without Esc drops it, even back where it started.
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true }) == DragEnd::Drop);
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true, .backWhereItStarted = true, .pointerMoved = true }) == DragEnd::Drop);
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true, .tornOff = true, .backWhereItStarted = true, .pointerMoved = true }) == DragEnd::Drop);

        // Windows' move loop shows Esc by putting the window back where it started after the
        // pointer moved, so nothing is left to put back. A click, or a real move, drops.
        VERIFY_IS_TRUE(HowDragEnds({ .backWhereItStarted = true, .pointerMoved = true }) == DragEnd::AlreadyBack);
        VERIFY_IS_TRUE(HowDragEnds({ .backWhereItStarted = true }) == DragEnd::Drop);
        VERIFY_IS_TRUE(HowDragEnds({ .pointerMoved = true }) == DragEnd::Drop);
    }

    TEST_METHOD(ReconcileDropsUnknownPanes)
    {
        auto layout = Sample();
        auto missing = layout.Reconcile({ L"tracks", L"editor", L"assets", L"navigator" });
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.AllPanes().size());
        VERIFY_IS_TRUE(missing == std::vector<PaneId>{ L"navigator" });
    }

    TEST_METHOD(CopiesAreDeep)
    {
        auto layout = Sample();
        Layout copy = layout;
        copy.Dock(L"browser", GroupOf(copy, L"tracks"), Side::Center);
        VERIFY_ARE_NOT_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"tracks"));
        VERIFY_ARE_EQUAL(GroupOf(copy, L"browser"), GroupOf(copy, L"tracks"));
    }

    TEST_METHOD(APaneRemembersTheFloatingWindowItLeaves)
    {
        auto layout = Sample();
        auto const floating = layout.Float(L"markers", At(500, 200));
        VERIFY_IS_TRUE(layout.Dock(L"assets", GroupOf(layout, L"markers"), Side::Center));
        auto const where = layout.Window(floating)->placement;
        VERIFY_IS_FALSE(where.bounds.Empty());

        // One pane leaving: only that pane remembers the window.
        auto docked = layout;
        VERIFY_IS_TRUE(docked.Dock(L"markers", GroupOf(docked, L"tracks"), Side::Center));
        docked.RememberFloating(layout);
        VERIFY_ARE_EQUAL(size_t{ 1 }, docked.lastFloating.size());
        VERIFY_IS_TRUE(docked.lastFloating.at(L"markers") == where);

        auto closed = layout;
        VERIFY_IS_TRUE(closed.Close(L"assets"));
        closed.RememberFloating(layout);
        VERIFY_ARE_EQUAL(size_t{ 1 }, closed.lastFloating.size());
        VERIFY_IS_TRUE(closed.lastFloating.at(L"assets") == where);

        // The whole window going, by closing or docking it: every pane in it remembers.
        auto gone = layout;
        VERIFY_IS_TRUE(gone.CloseWindow(floating));
        gone.RememberFloating(layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, gone.lastFloating.size());
        VERIFY_IS_TRUE(gone.lastFloating.at(L"markers") == where);
        VERIFY_IS_TRUE(gone.lastFloating.at(L"assets") == where);

        auto into = layout;
        VERIFY_IS_TRUE(into.DockWindowInto(floating, GroupOf(into, L"tracks"), Side::Right));
        into.RememberFloating(layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, into.lastFloating.size());
        VERIFY_IS_TRUE(into.lastFloating.at(L"assets") == where);

        // Into another floating window: it remembers the one it left, not the one it joined.
        auto const other = layout.Float(L"browser", At(900, 400));
        auto moved = layout;
        VERIFY_IS_TRUE(moved.Dock(L"markers", GroupOf(moved, L"browser"), Side::Center));
        moved.RememberFloating(layout);
        VerifyTidy(moved);
        VERIFY_ARE_EQUAL(other, moved.Find(L"markers")->window);
        VERIFY_ARE_EQUAL(size_t{ 1 }, moved.lastFloating.size());
        VERIFY_IS_TRUE(moved.lastFloating.at(L"markers") == where);
    }

    TEST_METHOD(OnlyLeavingAPlacedFloatingWindowIsRemembered)
    {
        auto layout = Sample();
        auto const floating = layout.Float(L"markers", At(500, 200));
        VERIFY_ARE_NOT_EQUAL(NoWindow, layout.Float(L"assets", Placement{}));

        auto after = layout;
        VERIFY_IS_TRUE(after.Dock(L"browser", GroupOf(after, L"tracks"), Side::Center));
        VERIFY_ARE_NOT_EQUAL(NoWindow, after.Float(L"outline", At(0, 0)));
        VERIFY_IS_TRUE(after.Dock(L"assets", GroupOf(after, L"editor"), Side::Center));
        after.RememberFloating(layout);

        // Moving within the main window, leaving it, and leaving a window that was never placed.
        VERIFY_ARE_EQUAL(floating, after.Find(L"markers")->window);
        VERIFY_IS_TRUE(after.lastFloating.empty());
    }

    TEST_METHOD(TheNewestMemoryWins)
    {
        auto newer = Sample();
        newer.lastFloating[L"tracks"] = At(2, 2);
        newer.lastFloating[L"browser"] = At(3, 3);
        auto older = Sample();
        older.lastFloating[L"tracks"] = At(1, 1);
        older.lastFloating[L"editor"] = At(4, 4);

        // Undo, redo, and switching layouts go from the current layout to another one, and what
        // the current one remembers is newer.
        older.RememberFloating(newer);
        VERIFY_ARE_EQUAL(size_t{ 3 }, older.lastFloating.size());
        VERIFY_IS_TRUE(older.lastFloating.at(L"tracks") == At(2, 2));
        VERIFY_IS_TRUE(older.lastFloating.at(L"browser") == At(3, 3));
        VERIFY_IS_TRUE(older.lastFloating.at(L"editor") == At(4, 4));

        Layout assigned;
        assigned = older;
        VERIFY_IS_TRUE(assigned.lastFloating == older.lastFloating);
        Layout const constructed = older;
        VERIFY_IS_TRUE(constructed.lastFloating == older.lastFloating);
    }

    TEST_METHOD(ForgettingOrNotKnowingAPaneDropsItsMemory)
    {
        auto layout = Sample();
        layout.lastFloating[L"tracks"] = At(1, 1);
        layout.lastFloating[L"gone"] = At(2, 2);
        layout.lastFloating[L"navigator"] = At(3, 3);

        VERIFY_IS_TRUE(layout.Forget(L"gone"));
        VERIFY_IS_FALSE(layout.lastFloating.contains(L"gone"));
        VERIFY_IS_FALSE(layout.Forget(L"gone"));

        layout.Reconcile({ L"tracks", L"editor", L"assets", L"markers", L"browser", L"outline" });
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.lastFloating.size());
        VERIFY_IS_TRUE(layout.lastFloating.contains(L"tracks"));
    }

    TEST_METHOD(UndoAndRedo)
    {
        auto layout = Sample();
        LayoutHistory history;
        history.Push(layout);
        layout.Dock(L"browser", GroupOf(layout, L"tracks"), Side::Center);
        history.Push(layout);
        layout.Float(L"markers", At(0, 0));

        layout = *history.Undo(layout);
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
        layout = *history.Undo(layout);
        VERIFY_ARE_NOT_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"tracks"));
        VERIFY_IS_FALSE(history.CanUndo());
        layout = *history.Redo(layout);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"tracks"));
        layout = *history.Redo(layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
        VERIFY_IS_FALSE(history.CanRedo());
    }

    TEST_METHOD(AForgottenPaneLeavesNoReference)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Close(L"tracks"));
        VERIFY_IS_TRUE(layout.closedHints.at(L"tracks").nextTo == L"editor");
        NodeId browser = GroupOf(layout, L"browser");
        VERIFY_IS_TRUE(layout.Collapse(browser, Side::Left));
        auto const& beside = layout.Collapsed(browser)->beside;
        VERIFY_IS_TRUE(std::find(beside.begin(), beside.end(), L"editor") != beside.end());

        VERIFY_IS_TRUE(layout.Forget(L"editor"));
        VerifyTidy(layout);
        VERIFY_IS_FALSE(layout.Contains(L"editor"));
        VERIFY_IS_FALSE(layout.closedHints.contains(L"editor"));
        VERIFY_IS_TRUE((layout.AllPanes() == std::vector<PaneId>{ L"assets", L"markers", L"browser", L"outline" }));
        auto const& left = layout.Collapsed(browser)->beside;
        VERIFY_IS_TRUE(std::find(left.begin(), left.end(), L"editor") == left.end());
        VERIFY_IS_FALSE(left.empty());

        // Tracks keeps the rest of its hint; only the reference to Editor goes.
        auto const& hint = layout.closedHints.at(L"tracks");
        VERIFY_IS_TRUE(hint.nextTo.empty());
        VERIFY_ARE_EQUAL(MainId(layout), hint.window);
        VERIFY_IS_FALSE(layout.Forget(L"editor"));

        VERIFY_IS_TRUE(layout.Open(L"tracks"));
        VERIFY_IS_TRUE(layout.Expand(browser));
        VerifyTidy(layout);
        VERIFY_IS_FALSE(layout.Contains(L"editor"));
    }

    TEST_METHOD(ForgettingAPaneKeepsEveryHistoryStep)
    {
        auto layout = Sample();
        LayoutHistory history;
        history.Push(layout);
        layout.Float(L"markers", At(0, 0));
        history.Push(layout);
        layout.Dock(L"browser", GroupOf(layout, L"tracks"), Side::Center);
        history.Push(layout);
        layout.Close(L"assets");
        layout = *history.Undo(layout);

        VERIFY_IS_TRUE(history.Forget(L"markers"));
        layout.Forget(L"markers");
        VERIFY_IS_FALSE(history.Forget(L"markers"));

        // The redo step keeps its own change and Assets' hint, without Markers.
        layout = *history.Redo(layout);
        VERIFY_IS_FALSE(history.CanRedo());
        VERIFY_IS_FALSE(layout.Contains(L"markers"));
        VERIFY_IS_FALSE(layout.Contains(L"assets"));
        VERIFY_IS_TRUE(layout.closedHints.contains(L"assets"));
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"tracks"));

        // Every undo step is still there, including the one that only floated Markers.
        int steps = 0;

        while (history.CanUndo())
        {
            layout = *history.Undo(layout);
            VerifyTidy(layout);
            VERIFY_IS_FALSE(layout.Contains(L"markers"));
            VERIFY_IS_TRUE(layout.Contains(L"assets"));
            ++steps;
        }

        VERIFY_ARE_EQUAL(3, steps);
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
        VERIFY_ARE_EQUAL(size_t{ 5 }, layout.AllPanes().size());
    }

    TEST_METHOD(AWindowTakesItsSizeFromItsOnlyPaneOrItsMoveUnitsOwner)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.SizingPane({ L"tracks" }) == L"tracks");
        VERIFY_IS_TRUE(layout.SizingPane({}).empty());
        VERIFY_IS_TRUE(layout.SizingPane({ L"browser", L"outline" }).empty());

        // Settings' navigation and its pages: the owner sizes the window, wherever it is in the list.
        layout.moveUnits[L"browser"] = { L"outline", L"assets" };
        VERIFY_IS_TRUE(layout.SizingPane({ L"outline", L"browser" }) == L"browser");
        VERIFY_IS_TRUE(layout.SizingPane({ L"browser", L"outline", L"assets" }) == L"browser");

        // A pane outside the unit, or members without their owner: no one pane sizes the window.
        VERIFY_IS_TRUE(layout.SizingPane({ L"browser", L"outline", L"markers" }).empty());
        VERIFY_IS_TRUE(layout.SizingPane({ L"outline", L"assets" }).empty());
    }

    TEST_METHOD(ResettingWindowPlacesForgetsWhereEveryWindowWas)
    {
        auto layout = Sample();
        Placement lost = At(-3000, -2000);
        lost.maximized = true;
        VERIFY_IS_TRUE(layout.SetPlacement(MainId(layout), lost));
        auto const first = layout.Float(L"markers", At(-5000, 100));
        auto const second = layout.Float(L"browser", At(9000, 9000));
        VERIFY_IS_TRUE(layout.Dock(L"outline", GroupOf(layout, L"browser"), Side::Center));
        VERIFY_IS_TRUE(layout.SetName(second, L"Library"));
        VERIFY_IS_TRUE(layout.SetPinned(second, true));
        Placement big = At(7000, 7000);
        big.maximized = true;
        VERIFY_IS_TRUE(layout.SetPlacement(second, big));
        layout.lastFloating[L"tracks"] = At(-800, -600);
        layout.lastFloating[L"assets"] = At(-900, -700);
        auto const before = layout;

        Placement main = At(100, 100);
        main.maximized = true;
        std::vector<std::pair<PaneId, size_t>> asked;
        layout.ResetWindowPlaces(main, [&](PaneId const& sizing, size_t index)
            {
                asked.emplace_back(sizing, index);
                Placement p = At(10 * static_cast<int>(index), 20);
                p.maximized = true;
                return p;
            });

        // Each open floating window is asked for once, in order: Markers sizes its own window, and
        // Browser and Outline don't belong together, so neither sizes theirs.
        VERIFY_IS_TRUE((asked == std::vector<std::pair<PaneId, size_t>>{ { L"markers", size_t{ 0 } }, { L"", size_t{ 1 } } }));
        VERIFY_IS_TRUE(layout.lastFloating.empty());
        VERIFY_IS_TRUE(layout.MainWindow()->placement == At(100, 100));
        VERIFY_IS_TRUE(layout.Window(first)->placement == At(0, 20));
        VERIFY_IS_TRUE(layout.Window(second)->placement == At(10, 20));

        // Nothing else changes: every pane is where it was, and the windows keep their names and pins.
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.AllPanes() == before.AllPanes());

        for (auto const& pane : before.AllPanes())
        {
            auto const was = before.Find(pane);
            auto const now = layout.Find(pane);
            VERIFY_ARE_EQUAL(was->window, now->window);
            VERIFY_ARE_EQUAL(was->group, now->group);
            VERIFY_ARE_EQUAL(was->index, now->index);
        }

        VERIFY_ARE_EQUAL(before.Windows().size(), layout.Windows().size());
        VERIFY_IS_TRUE(layout.Window(second)->name == L"Library");
        VERIFY_IS_TRUE(layout.Window(second)->pinned);
        VERIFY_IS_FALSE(layout.Window(first)->pinned);
    }

    TEST_METHOD(AWindowHoldingExactlyANamedSetOfPanesTakesItsName)
    {
        auto layout = Sample();
        std::vector<PaneSetName> const names{ { { L"browser", L"outline" }, L"Library" }, { { L"browser" }, L"Browser only" } };
        auto const window = layout.Float(L"browser", At(100, 100));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names) == L"Browser only");

        // As tabs together, side by side, and with one collapsed to an edge.
        VERIFY_IS_TRUE(layout.Dock(L"outline", GroupOf(layout, L"browser"), Side::Center));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names) == L"Library");
        VERIFY_IS_TRUE(layout.Dock(L"outline", GroupOf(layout, L"browser"), Side::Right));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names) == L"Library");
        VERIFY_IS_TRUE(layout.Collapse(GroupOf(layout, L"outline"), Side::Right));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names) == L"Library");

        // Another pane in the window, a name someone gave it, and the main window all go without.
        VERIFY_IS_TRUE(layout.Dock(L"markers", GroupOf(layout, L"browser"), Side::Center));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names).empty());
        VERIFY_IS_TRUE(layout.Close(L"markers"));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names) == L"Library");
        VERIFY_IS_TRUE(layout.SetName(window, L"Mine"));
        VERIFY_IS_TRUE(layout.PaneSetNameFor(window, names).empty());
        VERIFY_IS_TRUE(layout.PaneSetNameFor(MainId(layout), { { { L"tracks", L"editor", L"assets" }, L"Main" } }).empty());
        VerifyTidy(layout);
    }

    TEST_METHOD(ResettingWindowPlacesMovesWhereClosedPanesOpenAgain)
    {
        auto layout = Sample();
        auto const kept = layout.Float(L"markers", At(-5000, 100));
        VERIFY_IS_TRUE(layout.Dock(L"assets", GroupOf(layout, L"markers"), Side::Center));
        VERIFY_IS_TRUE(layout.Close(L"assets"));
        auto const gone = layout.Float(L"browser", At(9000, 9000));
        VERIFY_IS_TRUE(layout.Dock(L"outline", GroupOf(layout, L"browser"), Side::Center));
        VERIFY_IS_TRUE(layout.SetName(gone, L"Library"));
        VERIFY_IS_TRUE(layout.SetPinned(gone, true));
        VERIFY_IS_TRUE(layout.CloseWindow(gone));
        auto const alone = layout.Float(L"editor", At(-7000, -7000));
        VERIFY_IS_TRUE(layout.Close(L"editor"));
        VERIFY_IS_TRUE(layout.Window(alone) == nullptr);
        layout.closedHints[L"spare"] = ClosedHint{ MainId(layout), L"tracks", Side::Left, std::nullopt };
        auto const before = layout.closedHints;

        std::vector<std::pair<PaneId, size_t>> asked;
        layout.ResetWindowPlaces(At(100, 100), [&](PaneId const& sizing, size_t index)
            {
                asked.emplace_back(sizing, index);
                Placement p = At(10 * static_cast<int>(index), 20);
                p.maximized = true;
                return p;
            });

        // The open window first, then one place for each closed window, however many panes it held.
        VERIFY_IS_TRUE((asked == std::vector<std::pair<PaneId, size_t>>{ { L"markers", size_t{ 0 } }, { L"", size_t{ 1 } }, { L"editor", size_t{ 2 } } }));
        VERIFY_IS_TRUE(layout.Window(kept)->placement == At(0, 20));
        VERIFY_IS_TRUE(layout.closedHints.at(L"assets").floating->placement == At(0, 20));
        VERIFY_IS_TRUE(layout.closedHints.at(L"browser").floating->placement == At(10, 20));
        VERIFY_IS_TRUE(layout.closedHints.at(L"outline").floating->placement == At(10, 20));
        VERIFY_IS_TRUE(layout.closedHints.at(L"editor").floating->placement == At(20, 20));
        VERIFY_IS_FALSE(layout.closedHints.at(L"spare").floating.has_value());

        // Where each pane goes back to, and the window's name and pin, stay.
        VERIFY_ARE_EQUAL(before.size(), layout.closedHints.size());

        for (auto const& [pane, hint] : before)
        {
            auto const& now = layout.closedHints.at(pane);
            VERIFY_ARE_EQUAL(hint.window, now.window);
            VERIFY_IS_TRUE(hint.nextTo == now.nextTo);
            VERIFY_IS_TRUE(hint.side == now.side);
            VERIFY_ARE_EQUAL(hint.floating.has_value(), now.floating.has_value());

            if (hint.floating)
            {
                VERIFY_IS_TRUE(hint.floating->name == now.floating->name);
                VERIFY_ARE_EQUAL(hint.floating->pinned, now.floating->pinned);
            }
        }

        // Opening them again uses the new places.
        VERIFY_IS_TRUE(layout.Open(L"editor"));
        VERIFY_IS_TRUE(layout.Window(layout.Find(L"editor")->window)->placement == At(20, 20));
        VERIFY_IS_TRUE(layout.Open(L"browser"));
        auto const library = layout.Window(layout.Find(L"browser")->window);
        VERIFY_IS_TRUE(library->placement == At(10, 20));
        VERIFY_IS_TRUE(library->name == L"Library");
        VERIFY_IS_TRUE(library->pinned);
        VerifyTidy(layout);
    }

    TEST_METHOD(ResettingWindowPlacesReachesEveryUndoAndRedoStep)
    {
        auto layout = Sample();
        LayoutHistory history;
        history.Push(layout);
        auto const floating = layout.Float(L"markers", At(-5000, 100));
        history.Push(layout);
        layout.lastFloating[L"tracks"] = At(-800, -600);
        VERIFY_IS_TRUE(layout.SetPlacement(floating, At(-6000, 100)));
        history.Push(layout);
        VERIFY_IS_TRUE(layout.Dock(L"browser", GroupOf(layout, L"tracks"), Side::Center));
        layout = *history.Undo(layout);

        auto const place = [](PaneId const&, size_t index) { return At(10 * static_cast<int>(index), 20); };
        history.ResetWindowPlaces(At(100, 100), place);
        layout.ResetWindowPlaces(At(100, 100), place);

        // Redo keeps its step's own change, with its windows in their new places.
        layout = *history.Redo(layout);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"browser"), GroupOf(layout, L"tracks"));
        VERIFY_IS_TRUE(layout.lastFloating.empty());
        VERIFY_IS_TRUE(layout.MainWindow()->placement == At(100, 100));
        VERIFY_IS_TRUE(layout.Window(floating)->placement == At(0, 20));

        // Every undo step is still there, and none of them remembers an old place.
        int steps = 0;

        while (history.CanUndo())
        {
            layout = *history.Undo(layout);
            VerifyTidy(layout);
            VERIFY_IS_TRUE(layout.lastFloating.empty());
            VERIFY_IS_TRUE(layout.MainWindow()->placement == At(100, 100));

            for (auto const& w : layout.Windows())
            {
                VERIFY_IS_TRUE(w->isMain || w->placement == At(0, 20));
            }

            ++steps;
        }

        VERIFY_ARE_EQUAL(3, steps);
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
    }

    // Thousands of random operations: after each one the tree must be tidy, and no pane may be
    // lost or doubled except by Close.
    TEST_METHOD(CollapseAndExpandPutTheGroupBack)
    {
        auto layout = Sample();
        auto before = GroupPanes(layout, MainId(layout));
        NodeId browser = GroupOf(layout, L"browser");
        VERIFY_ARE_EQUAL(static_cast<int>(Side::Left), static_cast<int>(layout.NearestEdge(browser)));
        VERIFY_IS_TRUE(layout.Collapse(browser, Side::Left));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Groups(MainId(layout)).size());
        VERIFY_IS_TRUE(layout.Find(L"outline")->collapsed);
        VERIFY_IS_TRUE(layout.IsCollapsed(browser));
        VERIFY_ARE_EQUAL(size_t{ 6 }, layout.AllPanes().size());
        VERIFY_IS_FALSE(layout.Collapse(browser, Side::Right));

        VERIFY_IS_TRUE(layout.Expand(browser));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(before == GroupPanes(layout, MainId(layout)));
        auto root = layout.MainWindow()->root.get();
        VERIFY_IS_TRUE(root->orientation == Orientation::Horizontal);
        VERIFY_IS_TRUE(std::abs(root->weights[0] / (root->weights[0] + root->weights[1]) - 0.25) < 0.001);
    }

    TEST_METHOD(ExpandFindsTheColumnItLeft)
    {
        auto layout = Sample();
        NodeId editor = GroupOf(layout, L"editor");
        VERIFY_ARE_EQUAL(static_cast<int>(Side::Bottom), static_cast<int>(layout.NearestEdge(editor)));
        VERIFY_IS_TRUE(layout.Collapse(editor, Side::Bottom));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.MainWindow()->root->children[1]->isGroup);

        VERIFY_IS_TRUE(layout.Expand(editor));
        VerifyTidy(layout);
        auto column = layout.MainWindow()->root->children[1].get();
        VERIFY_IS_TRUE(column->orientation == Orientation::Vertical);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), column->children[0]->id);
        VERIFY_ARE_EQUAL(editor, column->children[1]->id);
        VERIFY_IS_TRUE(std::abs(column->weights[1] / (column->weights[0] + column->weights[1]) - 1 / 2.7) < 0.001);
    }

    TEST_METHOD(GroupsSpanningTheWindowCollapseAcrossIt)
    {
        Layout layout;
        std::vector<std::unique_ptr<Node>> column;
        column.push_back(Layout::MakeGroup({ L"transport" }));
        column.push_back(Layout::MakeGroup({ L"tracks" }));
        column.push_back(Layout::MakeGroup({ L"editor" }));
        column.push_back(Layout::MakeGroup({ L"navigator" }));
        layout.SetMainRoot(Layout::MakeSplit(Orientation::Vertical, std::move(column), { 0.1, 1.6, 1, 0.9 }));
        VERIFY_ARE_EQUAL(static_cast<int>(Side::Top), static_cast<int>(layout.NearestEdge(GroupOf(layout, L"transport"))));
        VERIFY_ARE_EQUAL(static_cast<int>(Side::Bottom), static_cast<int>(layout.NearestEdge(GroupOf(layout, L"editor"))));
        VERIFY_ARE_EQUAL(static_cast<int>(Side::Bottom), static_cast<int>(layout.NearestEdge(GroupOf(layout, L"navigator"))));
    }

    TEST_METHOD(ExpandUsesTheEdgeWhenItsNeighborsAreGone)
    {
        auto layout = Sample();
        NodeId browser = GroupOf(layout, L"browser");
        VERIFY_IS_TRUE(layout.Collapse(browser, Side::Left));
        VERIFY_IS_TRUE(layout.Close(L"tracks"));
        VERIFY_IS_TRUE(layout.Close(L"editor"));
        VERIFY_IS_TRUE(layout.Close(L"assets"));
        VERIFY_IS_TRUE(layout.Close(L"markers"));
        VERIFY_IS_NULL(layout.MainWindow()->root.get());
        VerifyTidy(layout);

        VERIFY_IS_TRUE(layout.Expand(browser));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(browser, layout.MainWindow()->root->id);
    }

    TEST_METHOD(CollapsedGroupsKeepTabsAndLetPanesLeave)
    {
        auto layout = Sample();
        NodeId bottom = GroupOf(layout, L"editor");
        VERIFY_IS_TRUE(layout.Collapse(bottom, Side::Bottom));
        VERIFY_IS_TRUE(layout.Activate(L"assets"));
        VERIFY_IS_TRUE(*layout.FindNode(bottom)->ActivePane() == L"assets");
        VERIFY_IS_TRUE(layout.Reorder(bottom, 0, 2));
        VERIFY_IS_FALSE(layout.Fill(L"assets"));

        // Nothing docks beside or into a collapsed group; the pane stays where it was.
        VERIFY_IS_FALSE(layout.Dock(L"tracks", bottom, Side::Left));
        VERIFY_IS_FALSE(layout.Dock(L"tracks", bottom, Side::Center));
        VERIFY_IS_FALSE(layout.DockGroup(GroupOf(layout, L"browser"), bottom, Side::Top));
        VERIFY_IS_TRUE(layout.Contains(L"tracks"));
        VerifyTidy(layout);

        VERIFY_IS_TRUE(layout.Dock(L"assets", GroupOf(layout, L"tracks"), Side::Center));
        VERIFY_IS_FALSE(layout.Find(L"assets")->collapsed);
        VERIFY_IS_TRUE(layout.Float(L"markers", At(10, 10)) != NoWindow);
        VERIFY_IS_TRUE(layout.Dock(L"editor", GroupOf(layout, L"tracks"), Side::Bottom));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.MainWindow()->collapsed.empty());
    }

    TEST_METHOD(FloatingWindowsKeepSomethingDocked)
    {
        auto layout = Sample();
        WindowId floating = layout.FloatGroup(GroupOf(layout, L"editor"), At(10, 10));
        VERIFY_IS_FALSE(layout.Collapse(GroupOf(layout, L"editor"), Side::Left));
        VERIFY_IS_TRUE(layout.DockToEdge(L"tracks", floating, Side::Top));
        VERIFY_IS_TRUE(layout.Collapse(GroupOf(layout, L"tracks"), Side::Top));
        VerifyTidy(layout);
        VERIFY_IS_TRUE(layout.Find(L"tracks")->collapsed);
        VERIFY_ARE_EQUAL(floating, layout.Find(L"tracks")->window);
    }

    TEST_METHOD(FloatingWindowGetsItsCollapsedGroupBack)
    {
        auto layout = Sample();
        WindowId floating = layout.FloatGroup(GroupOf(layout, L"editor"), At(10, 10));
        VERIFY_IS_TRUE(layout.DockToEdge(L"tracks", floating, Side::Top));
        VERIFY_IS_TRUE(layout.Collapse(GroupOf(layout, L"tracks"), Side::Top));
        VERIFY_IS_TRUE(layout.DockGroup(GroupOf(layout, L"editor"), GroupOf(layout, L"browser"), Side::Bottom));
        VerifyTidy(layout);
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Windows().size());
        VERIFY_IS_FALSE(layout.Find(L"tracks")->collapsed);
        VERIFY_ARE_EQUAL(GroupOf(layout, L"tracks"), layout.Window(floating)->root->id);
    }

    TEST_METHOD(CollapsedGroupsCopyAndCloseWithTheirWindow)
    {
        auto layout = Sample();
        WindowId floating = layout.FloatGroup(GroupOf(layout, L"editor"), At(10, 10));
        VERIFY_IS_TRUE(layout.DockToEdge(L"tracks", floating, Side::Top));
        VERIFY_IS_TRUE(layout.Collapse(GroupOf(layout, L"tracks"), Side::Top));
        VERIFY_IS_TRUE(layout.SetCollapsedSize(GroupOf(layout, L"tracks"), 280));

        Layout copy = layout;
        VERIFY_IS_TRUE(copy.Find(L"tracks")->collapsed);
        VERIFY_ARE_EQUAL(280.0, copy.Collapsed(GroupOf(copy, L"tracks"))->size);

        VERIFY_IS_TRUE(layout.CloseWindow(floating));
        VerifyTidy(layout);
        VERIFY_IS_FALSE(layout.Contains(L"tracks"));
        VERIFY_IS_TRUE(layout.Open(L"tracks"));
        VerifyTidy(layout);
    }

    TEST_METHOD(RandomOperationsKeepTheTreeTidy)
    {
        std::mt19937 rng(20261110);
        std::vector<PaneId> all = { L"browser", L"outline", L"tracks", L"editor", L"assets", L"markers", L"navigator", L"video", L"messages", L"notes" };

        for (int round = 0; round < 20; round++)
        {
            auto layout = Sample();
            std::set<PaneId> open = { L"browser", L"outline", L"tracks", L"editor", L"assets", L"markers" };
            std::set<PaneId> closed = { L"navigator", L"video", L"messages", L"notes" };
            auto pick = [&](auto const& set) { auto it = set.begin(); std::advance(it, std::uniform_int_distribution<size_t>(0, set.size() - 1)(rng)); return *it; };
            auto anyGroup = [&]() -> NodeId
            {
                std::vector<NodeId> ids;

                for (auto const& w : layout.Windows())
                {
                    for (auto g : layout.Groups(w->id))
                    {
                        ids.push_back(g->id);
                    }

                    for (auto const& c : w->collapsed)
                    {
                        ids.push_back(c.group->id);
                    }
                }

                return ids.empty() ? NoNode : ids[std::uniform_int_distribution<size_t>(0, ids.size() - 1)(rng)];
            };
            auto anyWindow = [&]() { auto const& ws = layout.Windows(); return ws[std::uniform_int_distribution<size_t>(0, ws.size() - 1)(rng)]->id; };
            auto anySide = [&]() { return static_cast<Side>(std::uniform_int_distribution<int>(0, 4)(rng)); };

            for (int step = 0; step < 300; step++)
            {
                int op = std::uniform_int_distribution<int>(0, 15)(rng);

                if (open.empty())
                {
                    op = 9;
                }

                switch (op)
                {
                case 0:
                case 1:
                    layout.Dock(pick(open), anyGroup(), anySide());
                    break;
                case 2:
                    layout.DockGroup(anyGroup(), anyGroup(), anySide());
                    break;
                case 3:
                    layout.Float(pick(open), At(10, 10));
                    break;
                case 4:
                    layout.FloatGroup(anyGroup(), At(20, 20));
                    break;
                case 5:
                    layout.DockToEdge(pick(open), anyWindow(), anySide());
                    break;
                case 6:
                    layout.DockGroupToEdge(anyGroup(), anyWindow(), anySide());
                    break;
                case 7:
                    layout.DockWindowInto(anyWindow(), anyGroup(), anySide());
                    break;
                case 8:
                {
                    auto p = pick(open);

                    if (layout.Close(p))
                    {
                        open.erase(p);
                        closed.insert(p);
                    }

                    break;
                }
                case 9:
                    if (!closed.empty())
                    {
                        auto p = pick(closed);
                        VERIFY_IS_TRUE(layout.Open(p));
                        closed.erase(p);
                        open.insert(p);
                    }

                    break;
                case 10:
                {
                    auto w = anyWindow();

                    for (auto const& p : layout.Panes(w))
                    {
                        open.erase(p);
                        closed.insert(p);
                    }

                    if (!layout.CloseWindow(w))
                    {
                        for (auto const& p : layout.Panes(w))
                        {
                            closed.erase(p);
                            open.insert(p);
                        }
                    }

                    break;
                }
                case 11:
                    layout.DockWindowToEdge(anyWindow(), anyWindow(), anySide());
                    break;
                case 13:
                case 14:
                    layout.Collapse(anyGroup(), anySide());
                    break;
                case 15:
                    for (auto const& w : layout.Windows())
                    {
                        if (!w->collapsed.empty())
                        {
                            VERIFY_IS_TRUE(layout.Expand(w->collapsed.front().group->id));
                            break;
                        }
                    }

                    break;
                default:
                    if (auto g = anyGroup(); g != NoNode)
                    {
                        auto n = layout.FindNode(g)->panes.size();
                        layout.Reorder(g, std::uniform_int_distribution<size_t>(0, n - 1)(rng), std::uniform_int_distribution<size_t>(0, n - 1)(rng));
                    }

                    break;
                }

                std::wstring problem;

                if (!layout.IsTidy(&problem))
                {
                    WEX::Logging::Log::Comment(WEX::Common::String().Format(L"round %d step %d op %d: %s", round, step, op, problem.c_str()));
                    VERIFY_FAIL();
                }

                auto panes = layout.AllPanes();
                std::set<PaneId> present(panes.begin(), panes.end());
                VERIFY_ARE_EQUAL(panes.size(), present.size());
                VERIFY_IS_TRUE(present == open);
            }
        }

        (void)all;
    }
};

namespace
{
    DockTransition Described(_In_ DockTransitionKind kind)
    {
        DockTransition transition;
        transition.kind = kind;
        return transition;
    }

    std::vector<WindowId> HostsOf(_In_ Layout const& layout)
    {
        std::vector<WindowId> hosts;

        for (auto const& w : layout.Windows())
        {
            hosts.push_back(w->id);
        }

        return hosts;
    }

    // A transition from `before` (every window has a host) to `after`, with content shown as the
    // layouts say.
    DockTransition Describe(_In_ DockTransitionKind kind, _In_ Layout const& before, _In_ Layout const& after,
        _In_ PaneId slidOutBefore = {}, _In_ PaneId slidOutAfter = {}, _In_ bool placeExisting = false)
    {
        DockTransition transition = Described(kind);
        transition.before = before;
        transition.after = after;
        transition.slidOutBefore = std::move(slidOutBefore);
        transition.slidOutAfter = std::move(slidOutAfter);
        DescribeDockTransition(transition, HostsOf(before), {}, placeExisting);
        return transition;
    }
}

// The transition hooks' gate and description. The view's own use of them (which change asks, and
// what a refusal leaves on screen) needs a live app; see hosting.md.
class TransitionTests : public WEX::TestClass<TransitionTests>
{
public:
    TEST_CLASS(TransitionTests);

    TEST_METHOD(WithoutHooksTheWorkRunsAsBefore)
    {
        DockTransitionGate gate;
        std::vector<std::wstring> steps;
        bool approved = gate.Run({}, {},
            [&] { steps.push_back(L"describe"); return Described(DockTransitionKind::Change); },
            [&] { steps.push_back(L"prepare"); },
            [&] { steps.push_back(L"apply"); });

        VERIFY_IS_TRUE(approved);
        VERIFY_IS_TRUE((steps == std::vector<std::wstring>{ L"prepare", L"apply" }));
        VERIFY_IS_FALSE(gate.Running());
    }

    TEST_METHOD(ARefusalChangesNothing)
    {
        DockTransitionGate gate;
        std::vector<std::wstring> steps;
        bool approved = gate.Run(
            [&](DockTransition const& t) { VERIFY_IS_TRUE(t.canRefuse); steps.push_back(L"ask"); return false; },
            [&](DockTransition const&, DockTransitionOutcome) { steps.push_back(L"finish"); },
            [] { return Described(DockTransitionKind::Change); },
            [&] { steps.push_back(L"prepare"); },
            [&] { steps.push_back(L"apply"); });

        VERIFY_IS_FALSE(approved);
        VERIFY_IS_TRUE((steps == std::vector<std::wstring>{ L"ask" }));
        VERIFY_IS_FALSE(gate.Running());
    }

    TEST_METHOD(AnApprovedTransitionFinishesAfterTheWork)
    {
        DockTransitionGate gate;
        std::vector<std::wstring> steps;
        std::optional<DockTransitionOutcome> outcome;
        bool approved = gate.Run(
            [&](DockTransition const& t)
            {
                VERIFY_IS_TRUE(gate.Running());
                VERIFY_IS_TRUE(t.kind == DockTransitionKind::Undo);
                steps.push_back(L"ask");
                return true;
            },
            [&](DockTransition const& t, DockTransitionOutcome o)
            {
                VERIFY_IS_TRUE(gate.Running());
                VERIFY_IS_TRUE(t.kind == DockTransitionKind::Undo);
                outcome = o;
                steps.push_back(L"finish");
            },
            [&] { steps.push_back(L"describe"); return Described(DockTransitionKind::Undo); },
            [&] { steps.push_back(L"prepare"); },
            [&] { steps.push_back(L"apply"); });

        VERIFY_IS_TRUE(approved);
        VERIFY_IS_TRUE((steps == std::vector<std::wstring>{ L"describe", L"ask", L"prepare", L"apply", L"finish" }));
        VERIFY_IS_TRUE(outcome == DockTransitionOutcome::Completed);
        VERIFY_IS_FALSE(gate.Running());
    }

    TEST_METHOD(APrepareFailureFinishesRolledBack)
    {
        DockTransitionGate gate;
        std::vector<std::wstring> steps;
        std::optional<DockTransitionOutcome> outcome;
        bool thrown = false;

        try
        {
            gate.Run([](DockTransition const&) { return true; },
                [&](DockTransition const&, DockTransitionOutcome o) { outcome = o; },
                [] { return Described(DockTransitionKind::Change); },
                [&] { steps.push_back(L"prepare"); throw std::runtime_error("prepare"); },
                [&] { steps.push_back(L"apply"); });
        }
        catch (std::runtime_error const&)
        {
            thrown = true;
        }

        VERIFY_IS_TRUE(thrown);
        VERIFY_IS_TRUE((steps == std::vector<std::wstring>{ L"prepare" }));
        VERIFY_IS_TRUE(outcome == DockTransitionOutcome::RolledBack);
        VERIFY_IS_FALSE(gate.Running());
    }

    TEST_METHOD(AnApplyFailureFinishesIncomplete)
    {
        DockTransitionGate gate;
        std::optional<DockTransitionOutcome> outcome;
        bool thrown = false;

        try
        {
            gate.Run([](DockTransition const&) { return true; },
                [&](DockTransition const&, DockTransitionOutcome o) { outcome = o; },
                [] { return Described(DockTransitionKind::Drag); },
                [] {},
                [] { throw std::runtime_error("apply"); });
        }
        catch (std::runtime_error const&)
        {
            thrown = true;
        }

        VERIFY_IS_TRUE(thrown);
        VERIFY_IS_TRUE(outcome == DockTransitionOutcome::Incomplete);
        VERIFY_IS_FALSE(gate.Running());
    }

    TEST_METHOD(AFailingFinishDoesNotHideTheWorkFailure)
    {
        DockTransitionGate gate;
        int reported = 0;
        gate.OnSuppressedError([&] { reported++; });
        bool workError = false;

        try
        {
            gate.Run([](DockTransition const&) { return true; },
                [](DockTransition const&, DockTransitionOutcome) { throw std::logic_error("finish"); },
                [] { return Described(DockTransitionKind::Apply); },
                [] {},
                [] { throw std::runtime_error("apply"); });
        }
        catch (std::runtime_error const&)
        {
            workError = true;
        }
        catch (std::logic_error const&)
        {
        }

        VERIFY_IS_TRUE(workError);
        VERIFY_ARE_EQUAL(1, reported);
        VERIFY_IS_FALSE(gate.Running());
    }

    TEST_METHOD(AnUnrefusableTransitionIgnoresNo)
    {
        DockTransitionGate gate;
        std::vector<std::wstring> steps;
        std::optional<DockTransitionOutcome> outcome;
        bool approved = gate.Run(
            [&](DockTransition const& t) { VERIFY_IS_FALSE(t.canRefuse); steps.push_back(L"ask"); return false; },
            [&](DockTransition const&, DockTransitionOutcome o) { outcome = o; steps.push_back(L"finish"); },
            [] { return Described(DockTransitionKind::MainClose); },
            [&] { steps.push_back(L"prepare"); },
            [&] { steps.push_back(L"apply"); },
            false);

        VERIFY_IS_TRUE(approved);
        VERIFY_IS_TRUE((steps == std::vector<std::wstring>{ L"ask", L"prepare", L"apply", L"finish" }));
        VERIFY_IS_TRUE(outcome == DockTransitionOutcome::Completed);
    }

    TEST_METHOD(ATransitionInsideAHookIsRefusedUnlessItCantBe)
    {
        DockTransitionGate gate;
        int asked = 0;
        std::vector<std::wstring> steps;
        DockTransitionAsk yes = [&](DockTransition const&) { asked++; return true; };

        bool approved = gate.Run(yes, {},
            [] { return Described(DockTransitionKind::Change); },
            [&]
            {
                VERIFY_IS_FALSE(gate.Run(yes, {}, [] { return Described(DockTransitionKind::Change); }, [&] { steps.push_back(L"refusable"); }, {}));
                VERIFY_IS_TRUE(gate.Run(yes, {}, [] { return Described(DockTransitionKind::MainClose); }, [&] { steps.push_back(L"unrefusable"); }, {}, false));
            },
            {});

        VERIFY_IS_TRUE(approved);
        VERIFY_ARE_EQUAL(1, asked);
        VERIFY_IS_TRUE((steps == std::vector<std::wstring>{ L"unrefusable" }));
    }

    TEST_METHOD(ARebuildKeepsEveryHost)
    {
        auto layout = Sample();
        auto t = Describe(DockTransitionKind::Rebuild, layout, layout);

        // Each group's shown tab comes out and goes back into the same host.
        VERIFY_IS_TRUE(t.rebuild);
        VERIFY_ARE_EQUAL(size_t{ 3 }, t.panes.size());

        for (auto const& p : t.panes)
        {
            VERIFY_IS_TRUE(p.shownBefore && p.shownAfter);
            VERIFY_IS_FALSE(p.HostChanges());
            VERIFY_IS_FALSE(p.Leaves());
        }

        VERIFY_IS_NOT_NULL(t.Find(L"editor"));
        VERIFY_IS_NULL(t.Find(L"assets"));
        VERIFY_IS_TRUE(t.hostsAdded.empty());
        VERIFY_IS_TRUE(t.hostsRemoved.empty());
        VERIFY_IS_TRUE(t.hostsPlaced.empty());
    }

    TEST_METHOD(FloatingAPaneAddsAHost)
    {
        auto before = Sample();
        auto after = before;
        WindowId window = after.Float(L"tracks", At(100, 100));
        VERIFY_ARE_NOT_EQUAL(NoWindow, window);
        auto t = Describe(DockTransitionKind::Change, before, after);

        auto tracks = t.Find(L"tracks");
        VERIFY_IS_NOT_NULL(tracks);
        VERIFY_ARE_EQUAL(MainId(before), tracks->from);
        VERIFY_ARE_EQUAL(window, tracks->to);
        VERIFY_IS_TRUE(tracks->HostChanges());
        VERIFY_IS_TRUE(tracks->Leaves());

        auto editor = t.Find(L"editor");
        VERIFY_IS_NOT_NULL(editor);
        VERIFY_IS_FALSE(editor->HostChanges());
        VERIFY_IS_TRUE((t.hostsAdded == std::vector<WindowId>{ window }));
        VERIFY_IS_TRUE(t.hostsRemoved.empty());
    }

    TEST_METHOD(ClosingAFloatingWindowsLastPaneRemovesItsHost)
    {
        auto before = Sample();
        WindowId window = before.Float(L"tracks", At(100, 100));
        auto after = before;
        VERIFY_IS_TRUE(after.Close(L"tracks"));
        VERIFY_IS_NULL(after.Window(window));
        auto t = Describe(DockTransitionKind::Change, before, after);

        auto tracks = t.Find(L"tracks");
        VERIFY_IS_NOT_NULL(tracks);
        VERIFY_ARE_EQUAL(window, tracks->from);
        VERIFY_ARE_EQUAL(NoWindow, tracks->to);
        VERIFY_IS_FALSE(tracks->shownAfter);
        VERIFY_IS_TRUE(tracks->Leaves());
        VERIFY_IS_TRUE((t.hostsRemoved == std::vector<WindowId>{ window }));
        VERIFY_IS_TRUE(t.hostsAdded.empty());
    }

    TEST_METHOD(AFilledWindowShowsOnlyTheFilledGroup)
    {
        auto before = Sample();
        auto after = before;
        VERIFY_IS_TRUE(after.Fill(L"editor"));
        VERIFY_IS_TRUE(IsPaneShown(after, {}, L"editor"));
        VERIFY_IS_FALSE(IsPaneShown(after, {}, L"assets"));
        VERIFY_IS_FALSE(IsPaneShown(after, {}, L"tracks"));
        VERIFY_IS_FALSE(IsPaneShown(after, {}, L"browser"));

        // Tracks leaves the window's tree but keeps its host.
        auto t = Describe(DockTransitionKind::Change, before, after);
        auto tracks = t.Find(L"tracks");
        VERIFY_IS_NOT_NULL(tracks);
        VERIFY_IS_FALSE(tracks->HostChanges());
        VERIFY_IS_TRUE(tracks->Leaves());
    }

    TEST_METHOD(ACollapsedPaneShowsOnlyWhileSlidOut)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Collapse(GroupOf(layout, L"tracks"), Side::Bottom));
        VERIFY_IS_FALSE(IsPaneShown(layout, {}, L"tracks"));
        VERIFY_IS_TRUE(IsPaneShown(layout, L"tracks", L"tracks"));
        VERIFY_IS_TRUE(SlidOutAfter(layout, L"tracks") == L"tracks");

        auto t = Describe(DockTransitionKind::SlideOut, layout, layout, {}, L"tracks");
        auto tracks = t.Find(L"tracks");
        VERIFY_IS_NOT_NULL(tracks);
        VERIFY_IS_FALSE(tracks->shownBefore);
        VERIFY_IS_TRUE(tracks->shownAfter);
        VERIFY_IS_FALSE(tracks->Leaves());

        auto expanded = layout;
        VERIFY_IS_TRUE(expanded.Expand(GroupOf(expanded, L"tracks")));
        VERIFY_IS_TRUE(SlidOutAfter(expanded, L"tracks").empty());
    }

    TEST_METHOD(ATabChangeListsOnlyTheSwappedPanes)
    {
        auto before = Sample();
        auto after = before;
        VERIFY_IS_TRUE(after.Activate(L"assets"));
        auto t = Describe(DockTransitionKind::Activate, before, after);

        VERIFY_IS_FALSE(t.rebuild);
        VERIFY_ARE_EQUAL(size_t{ 2 }, t.panes.size());
        auto editor = t.Find(L"editor");
        auto assets = t.Find(L"assets");
        VERIFY_IS_NOT_NULL(editor);
        VERIFY_IS_NOT_NULL(assets);
        VERIFY_IS_TRUE(editor->Leaves());
        VERIFY_IS_FALSE(assets->Leaves());
        VERIFY_IS_TRUE(assets->shownAfter);
    }

    TEST_METHOD(TheMainWindowClosingTakesEveryHostAndPane)
    {
        auto before = Sample();
        WindowId window = before.Float(L"tracks", At(100, 100));
        auto t = Describe(DockTransitionKind::MainClose, before, before);

        VERIFY_ARE_EQUAL(size_t{ 2 }, t.hostsRemoved.size());
        VERIFY_IS_TRUE(t.hostsAdded.empty());
        VERIFY_ARE_EQUAL(size_t{ 6 }, t.panes.size());

        for (auto const& p : t.panes)
        {
            VERIFY_ARE_EQUAL(NoWindow, p.to);
            VERIFY_IS_FALSE(p.shownAfter);
            VERIFY_ARE_EQUAL(p.shownBefore, p.Leaves());
        }

        auto tracks = t.Find(L"tracks");
        VERIFY_IS_NOT_NULL(tracks);
        VERIFY_ARE_EQUAL(window, tracks->from);
        VERIFY_IS_TRUE(tracks->Leaves());
    }

    TEST_METHOD(ARetirementDescribesEveryPaneButTheRetiredOne)
    {
        auto before = Sample();
        auto after = before;
        VERIFY_IS_TRUE(after.Forget(L"editor"));
        DockTransition transition = Described(DockTransitionKind::Retire);
        transition.before = before;
        transition.after = after;
        transition.retired = L"editor";
        DescribeDockTransition(transition, HostsOf(before), {}, false);

        // A rebuild: every other shown pane is listed, including the tab shown in its place.
        VERIFY_IS_TRUE(transition.rebuild);
        VERIFY_IS_NULL(transition.Find(L"editor"));
        auto assets = transition.Find(L"assets");
        VERIFY_IS_NOT_NULL(assets);
        VERIFY_IS_FALSE(assets->shownBefore);
        VERIFY_IS_TRUE(assets->shownAfter);
        VERIFY_IS_NOT_NULL(transition.Find(L"browser"));
        VERIFY_IS_NOT_NULL(transition.Find(L"tracks"));
        VERIFY_IS_TRUE(transition.hostsRemoved.empty());

        // Retiring a floating window's only pane removes its host.
        auto floating = Sample();
        WindowId window = floating.Float(L"markers", At(0, 0));
        auto gone = floating;
        VERIFY_IS_TRUE(gone.Forget(L"markers"));
        DockTransition fromWindow = Described(DockTransitionKind::Retire);
        fromWindow.before = floating;
        fromWindow.after = gone;
        fromWindow.retired = L"markers";
        DescribeDockTransition(fromWindow, HostsOf(floating), {}, false);
        VERIFY_IS_NULL(fromWindow.Find(L"markers"));
        VERIFY_IS_TRUE(fromWindow.hostsRemoved == std::vector<WindowId>{ window });
        VERIFY_IS_NOT_NULL(fromWindow.Find(L"editor"));
    }

    TEST_METHOD(OnlyPlacingExistingHostsListsThemAsPlaced)
    {
        auto before = Sample();
        WindowId window = before.Float(L"tracks", At(100, 100));
        auto after = before;
        VERIFY_IS_TRUE(after.SetPlacement(window, At(300, 200)));

        auto placed = Describe(DockTransitionKind::Apply, before, after, {}, {}, true);
        VERIFY_IS_TRUE(std::find(placed.hostsPlaced.begin(), placed.hostsPlaced.end(), window) != placed.hostsPlaced.end());

        auto kept = Describe(DockTransitionKind::Redo, before, after);
        VERIFY_IS_TRUE(kept.hostsPlaced.empty());
    }
};

namespace
{
    // Sample without Tracks: the layout before Tracks opens.
    Layout SampleWithoutTracks()
    {
        auto layout = Sample();
        layout.Close(L"tracks");
        return layout;
    }
}

// Which registration and opening of a pane a handle names. The view's use of them (Busy, the
// rebuild, the queued callbacks that check openings) needs a live app; see hosting.md.
class PaneRegistrationTests : public WEX::TestClass<PaneRegistrationTests>
{
public:
    TEST_CLASS(PaneRegistrationTests);

    TEST_METHOD(EachRegistrationIsNew)
    {
        PaneRegistrations panes;
        VERIFY_IS_FALSE(static_cast<bool>(panes.Current(L"tracks")));

        auto first = panes.Register(L"tracks");
        VERIFY_IS_TRUE(static_cast<bool>(first));
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, first.opening);
        VERIFY_IS_TRUE(panes.Matches(first));

        // The same id registered again (or by another manager) never matches the old handle.
        auto second = panes.Register(L"tracks");
        VERIFY_ARE_NOT_EQUAL(first.registration, second.registration);
        VERIFY_IS_FALSE(panes.Matches(first));
        VERIFY_IS_TRUE(panes.Matches(second));

        PaneRegistrations other;
        auto elsewhere = other.Register(L"tracks");
        VERIFY_IS_FALSE(panes.Matches(elsewhere));
        VERIFY_IS_FALSE(panes.Matches(PaneRegistration{}));
    }

    TEST_METHOD(AnOpeningIsCurrentOnlyOnceItsCommitIsPublished)
    {
        PaneRegistrations panes;
        auto tracks = panes.Register(L"tracks");
        panes.Register(L"editor");
        auto closed = SampleWithoutTracks();
        auto open = Sample();

        // Only the registered pane that the commit places gets an opening. Editor stays where it
        // was, and Browser isn't registered.
        auto staged = panes.Stage(closed, open);
        VERIFY_ARE_EQUAL(size_t{ 1 }, staged.size());
        VERIFY_IS_TRUE(staged.contains(L"tracks"));

        // A commit that rolls back never publishes, so the handle still matches.
        VERIFY_IS_TRUE(panes.Matches(tracks));
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, panes.Opening(L"tracks"));

        panes.Publish(staged);
        auto placed = panes.Current(L"tracks");
        VERIFY_ARE_EQUAL(staged.at(L"tracks"), placed.opening);
        VERIFY_ARE_EQUAL(tracks.registration, placed.registration);
        VERIFY_IS_FALSE(panes.Matches(tracks));
        VERIFY_IS_TRUE(panes.Matches(placed));

        // Moving the pane keeps its opening; closing and opening it again doesn't.
        auto moved = open;
        moved.Float(L"tracks", At(0, 0));
        VERIFY_IS_TRUE(panes.Stage(open, moved).empty());
        auto reopened = panes.Stage(closed, open);
        VERIFY_ARE_NOT_EQUAL(placed.opening, reopened.at(L"tracks"));

        // An id removed while its commit was prepared stays removed.
        panes.Remove(L"tracks");
        panes.Publish(reopened);
        VERIFY_IS_FALSE(static_cast<bool>(panes.Current(L"tracks")));
    }

    TEST_METHOD(AWithdrawnPaneCantBeRegisteredOrPlacedAgain)
    {
        PaneRegistrations panes;
        panes.Register(L"tracks");
        panes.Publish(panes.Stage(SampleWithoutTracks(), Sample()));
        auto tracks = panes.Current(L"tracks");

        VERIFY_IS_FALSE(panes.Withdraw(PaneRegistration{ L"tracks", tracks.registration, tracks.opening + 1 }));
        VERIFY_IS_FALSE(panes.Withdrawn(L"tracks"));
        VERIFY_IS_TRUE(panes.Withdraw(tracks));
        VERIFY_IS_TRUE(panes.Withdrawn(L"tracks"));

        bool refused = false;

        try
        {
            panes.Register(L"tracks");
        }
        catch (std::logic_error const&)
        {
            refused = true;
        }

        VERIFY_IS_TRUE(refused);
        VERIFY_IS_TRUE(panes.Current(L"tracks") == tracks);

        // An opening published after the withdrawal doesn't make the withdrawing handle stale, and
        // the pane it placed anyway never gets its cached content back.
        VERIFY_IS_FALSE(panes.Withheld(L"tracks"));
        panes.Publish(StagedOpenings{ { L"tracks", tracks.opening + 100 } });
        VERIFY_IS_TRUE(panes.Matches(tracks));
        VERIFY_IS_TRUE(panes.Withheld(L"tracks"));
        VERIFY_IS_TRUE(panes.Withdraw(tracks));

        // A layout that would place it again (an undo step, a loaded layout, an Open) loses it;
        // every other pane stays. While it's still placed, a commit can keep or move it.
        auto incoming = Sample();
        VERIFY_IS_TRUE(panes.StripWithdrawn(incoming, SampleWithoutTracks()));
        VERIFY_IS_FALSE(incoming.Contains(L"tracks"));
        VERIFY_ARE_EQUAL(size_t{ 5 }, incoming.AllPanes().size());
        auto kept = Sample();
        VERIFY_IS_FALSE(panes.StripWithdrawn(kept, Sample()));
        VERIFY_IS_TRUE(kept.Contains(L"tracks"));

        // Retirement removes it; the id then starts fresh.
        panes.Remove(L"tracks");
        VERIFY_IS_FALSE(panes.Matches(tracks));
        VERIFY_IS_FALSE(panes.Withdrawn(L"tracks"));
        VERIFY_IS_FALSE(panes.Withheld(L"tracks"));
        auto again = panes.Register(L"tracks");
        VERIFY_ARE_NOT_EQUAL(tracks.registration, again.registration);
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, again.opening);
    }

    TEST_METHOD(AWithdrawalDuringACommitThatOpensThePaneWithholdsItsContent)
    {
        // Placed when withdrawn: it stays usable where it is.
        PaneRegistrations live;
        live.Register(L"tracks");
        live.Publish(live.Stage(SampleWithoutTracks(), Sample()));
        VERIFY_IS_TRUE(live.Withdraw(live.Current(L"tracks")));
        VERIFY_IS_FALSE(live.Withheld(L"tracks"));

        // Closed, and an undo that reopens it is being prepared: the withdrawal comes after the
        // commit staged the opening and before it published it.
        PaneRegistrations panes;
        auto editor = panes.Register(L"editor");
        panes.Register(L"tracks");
        panes.Publish(panes.Stage(SampleWithoutTracks(), Sample()));
        auto closedHandle = panes.Current(L"tracks");
        auto staged = panes.Stage(SampleWithoutTracks(), Sample());
        VERIFY_IS_TRUE(panes.Withdraw(closedHandle));
        VERIFY_IS_FALSE(panes.Withheld(L"tracks"));
        panes.Publish(staged);
        VERIFY_IS_TRUE(panes.Withheld(L"tracks"));

        // The withdrawing handle still names it, the new opening is current, and nothing else
        // changed.
        VERIFY_IS_TRUE(panes.Matches(closedHandle));
        VERIFY_ARE_EQUAL(staged.at(L"tracks"), panes.Current(L"tracks").opening);
        VERIFY_IS_TRUE(panes.Matches(panes.Current(L"tracks")));
        VERIFY_IS_TRUE(panes.Matches(editor));
        VERIFY_IS_FALSE(panes.Withheld(L"editor"));

        // Withdrawn after the commit published its opening, while it still runs.
        PaneRegistrations late;
        late.Register(L"tracks");
        late.Publish(late.Stage(SampleWithoutTracks(), Sample()));
        auto opened = late.Current(L"tracks");
        VERIFY_IS_TRUE(late.Withdraw(opened, true));
        VERIFY_IS_TRUE(late.Withheld(L"tracks"));
        VERIFY_IS_TRUE(late.Matches(opened));

        // A stale handle withdraws nothing.
        PaneRegistrations stale;
        auto first = stale.Register(L"tracks");
        stale.Publish(stale.Stage(SampleWithoutTracks(), Sample()));
        VERIFY_IS_FALSE(stale.Withdraw(first, true));
        VERIFY_IS_FALSE(stale.Withdrawn(L"tracks"));
        VERIFY_IS_FALSE(stale.Withheld(L"tracks"));
    }

    TEST_METHOD(ALineageTellsAnUnplacedPaneFromALaterRegistrationOfItsId)
    {
        PaneRegistrations panes;
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, panes.Lineage(L"tracks"));

        // A spec update keeps it, and placing the pane doesn't change it.
        panes.Register(L"tracks");
        auto lineage = panes.Lineage(L"tracks");
        VERIFY_ARE_NOT_EQUAL(uint64_t{ 0 }, lineage);
        panes.Register(L"tracks");
        VERIFY_ARE_EQUAL(lineage, panes.Lineage(L"tracks"));
        panes.Publish(panes.Stage(SampleWithoutTracks(), Sample()));
        VERIFY_ARE_EQUAL(lineage, panes.Lineage(L"tracks"));

        // An unplaced pane and the next registration of its id both have opening 0; only the
        // lineage tells them apart.
        PaneRegistrations unplaced;
        unplaced.Register(L"editor");
        auto first = unplaced.Lineage(L"editor");
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, unplaced.Opening(L"editor"));
        unplaced.Remove(L"editor");
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, unplaced.Lineage(L"editor"));
        unplaced.Register(L"editor");
        VERIFY_ARE_EQUAL(uint64_t{ 0 }, unplaced.Opening(L"editor"));
        VERIFY_ARE_NOT_EQUAL(uint64_t{ 0 }, unplaced.Lineage(L"editor"));
        VERIFY_ARE_NOT_EQUAL(first, unplaced.Lineage(L"editor"));
    }
};
