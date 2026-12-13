// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "DockLayout.h"
#include "DockTransition.h"
#include "EscapeRule.h"
#include "LayoutFile.h"
#include "LayoutHistory.h"
#include "..\settings\view\SettingsPaneLayout.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace docking;

namespace
{
    constexpr wchar_t Tree[] = L"settings:tree";
    constexpr wchar_t First[] = L"settings:first";
    constexpr wchar_t Second[] = L"settings:second";
    constexpr wchar_t Third[] = L"settings:third";
    constexpr wchar_t Fourth[] = L"settings:fourth";

    std::map<PaneId, std::set<PaneId>> Definitions()
    {
        return { { Tree, { First, Second, Third, Fourth } } };
    }

    Placement Position()
    {
        Placement result;
        result.bounds = { 100, 100, 900, 600 };
        return result;
    }

    Layout SettingsLayout(_In_ bool configure = true)
    {
        Layout layout;
        layout.SetMainRoot(Layout::MakeGroup({ L"tracks", L"mixer" }));
        std::vector<std::unique_ptr<Node>> parts;
        parts.push_back(Layout::MakeGroup({ Tree }));
        parts.push_back(Layout::MakeGroup({ First, Second }, 1));
        layout.AddFloatingWindow(Layout::MakeSplit(Orientation::Horizontal, std::move(parts), { .236, .764 }), Position(), L"Settings");
        if (configure) { layout.ConfigureMoveUnits(Definitions()); }
        return layout;
    }

    NodeId Group(_In_ Layout const& layout, _In_ PaneId const& pane)
    {
        return layout.Find(pane)->group;
    }

    void Tidy(_In_ Layout const& layout)
    {
        std::wstring problem;
        VERIFY_IS_TRUE(layout.IsTidy(&problem), problem.c_str());
    }

    // The default placement a Settings page registers: opens navigation if needed, then returns beside it.
    std::function<bool(Layout&, PaneId const&)> SettingsDefault(_In_opt_ bool* used = nullptr)
    {
        return [used](Layout& candidate, PaneId const& page)
        {
            if (used) { *used = true; }
            return settingskit::ui::OpenSettingsPane(candidate, Tree, page, .764,
                [](Layout& home, PaneId const& owner)
                {
                    return home.AddFloatingWindow(Layout::MakeGroup({ owner }), Position(), L"Settings") != NoWindow;
                });
        };
    }

    bool OpenPage(_Inout_ Layout& layout, _In_ PaneId const& pane)
    {
        return layout.Open(pane, SettingsDefault(), true);
    }

    // What a Settings page registers as PaneSpec::returnOnClose, past its area check.
    ReturnOffer ReturnToSettings()
    {
        return [](Layout& candidate, PaneId const& page)
        {
            return settingskit::ui::ReturnSettingsPane(candidate, Tree, page, .764);
        };
    }

    // a266 format-1 shapes, without moveUnits; the two closed area pages have chained hints.
    Layout LegacySettings(_In_ bool closed)
    {
        std::wstring json = LR"({"format":1,"windows":[
            {"main":true,"root":{"tabs":["tracks","mixer"],"active":1}})";
        if (!closed)
        {
            json += LR"(,{"main":false,"name":"Settings",
                "placement":{"x":100,"y":100,"width":900,"height":600,"dpi":96},
                "root":{"split":"horizontal","weights":[0.236,0.764],"children":[
                    {"tabs":["settings:tree"]},{"tabs":["settings:first","settings:second"],"active":1}]}})";
        }
        json += LR"(],"closed":[
            {"pane":"settings:third","window":2,"nextTo":"settings:fourth","side":"center",
                "floating":{"name":"Settings","placement":{"x":100,"y":100,"width":900,"height":600,"dpi":96}}},
            {"pane":"settings:fourth","window":2,"nextTo":"settings:first","side":"center",
                "floating":{"name":"Settings","placement":{"x":100,"y":100,"width":900,"height":600,"dpi":96}}})";
        if (closed)
        {
            json += LR"(,
                {"pane":"settings:tree","window":2,"nextTo":"settings:first","side":"left",
                    "floating":{"name":"Settings","placement":{"x":100,"y":100,"width":900,"height":600,"dpi":96}}},
                {"pane":"settings:first","window":2,"nextTo":"settings:second","side":"center",
                    "floating":{"name":"Settings","placement":{"x":100,"y":100,"width":900,"height":600,"dpi":96}}},
                {"pane":"settings:second","window":2,"nextTo":"settings:first","side":"center",
                    "floating":{"name":"Settings","placement":{"x":100,"y":100,"width":900,"height":600,"dpi":96}}})";
        }
        json += L"]}";
        auto loaded = FromJson(json);
        VERIFY_IS_TRUE(loaded.has_value());
        VERIFY_IS_TRUE(loaded->moveUnits.empty());
        return std::move(*loaded);
    }
}

class MoveUnitTests : public WEX::TestClass<MoveUnitTests>
{
public:
    TEST_CLASS(MoveUnitTests);

    TEST_METHOD(WholeUnitSurvivesWindowDockAndNormalization)
    {
        auto layout = SettingsLayout();
        auto const main = layout.MainWindow()->id;
        VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, main, Side::Right));
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Groups(main).size());
        auto const floating = layout.Float(Tree, Position());
        VERIFY_ARE_NOT_EQUAL(NoWindow, floating);
        VERIFY_ARE_EQUAL(floating, layout.Find(First)->window);
        VERIFY_ARE_EQUAL(floating, layout.Find(Second)->window);
        VERIFY_ARE_EQUAL(main, layout.Find(L"tracks")->window);
        auto const root = layout.Window(floating)->root.get();
        VERIFY_IS_FALSE(root->isGroup);
        VERIFY_IS_TRUE(std::abs(root->weights[0] / (root->weights[0] + root->weights[1]) - .236) < 1e-9);
        VERIFY_ARE_EQUAL(PaneId{ Second }, *layout.FindNode(Group(layout, First))->ActivePane());
        auto const count = layout.Windows().size();
        VERIFY_ARE_EQUAL(floating, layout.Float(Tree, Position()));
        VERIFY_ARE_EQUAL(count, layout.Windows().size());
        Tidy(layout);
    }

    TEST_METHOD(IndividualPageAndGroupStayIndependentInMain)
    {
        auto layout = SettingsLayout();
        auto const main = layout.MainWindow()->id;
        VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, main, Side::Right));
        VERIFY_IS_TRUE(layout.Dock(First, Group(layout, L"tracks"), Side::Bottom));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Second));
        auto floating = layout.Float(Tree, Position());
        VERIFY_ARE_EQUAL(main, layout.Find(First)->window);
        VERIFY_ARE_EQUAL(floating, layout.Find(Second)->window);
        VERIFY_IS_TRUE(layout.DockWindowToEdge(floating, main, Side::Right));
        VERIFY_IS_TRUE(layout.DockGroupToEdge(Group(layout, Second), main, Side::Bottom));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Second));
        floating = layout.Float(Tree, Position());
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Panes(floating).size());
        VERIFY_ARE_EQUAL(main, layout.Find(Second)->window);
        Tidy(layout);
    }

    TEST_METHOD(CenterDropReattachesOnlyEligiblePages)
    {
        auto layout = SettingsLayout();
        layout.Float(First, Position());
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.Dock(First, Group(layout, Second), Side::Center));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.Dock(L"mixer", Group(layout, Second), Side::Center));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, L"mixer"));
        auto const old = layout.Find(Tree)->window;
        auto const moved = layout.Float(Tree, Position());
        VERIFY_ARE_NOT_EQUAL(old, moved);
        VERIFY_ARE_EQUAL(old, layout.Find(L"mixer")->window);
        VERIFY_ARE_EQUAL(moved, layout.Find(First)->window);
        Tidy(layout);
    }

    TEST_METHOD(MixedCenterTargetKeepsUnrelatedTabsAndSelection)
    {
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(layout.DockWindowInto(layout.Find(Tree)->window, Group(layout, L"tracks"), Side::Center));
        layout.Activate(L"mixer");
        auto const main = layout.MainWindow()->id;
        auto const moved = layout.Float(Tree, Position());
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Panes(moved).size());
        VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Panes(main).size());
        VERIFY_ARE_EQUAL(PaneId{ L"mixer" }, *layout.FindNode(Group(layout, L"mixer"))->ActivePane());
        auto const before = ToJson(layout);
        VERIFY_IS_FALSE(layout.Dock(Tree, Group(layout, First), Side::Center));
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        Tidy(layout);
    }

    TEST_METHOD(CollapsedMembersTravelWithWindowAndOwner)
    {
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(layout.Collapse(Group(layout, First), Side::Right));
        auto const main = layout.MainWindow()->id;
        VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, main, Side::Right));
        VERIFY_ARE_EQUAL(main, layout.Find(First)->window);
        VERIFY_IS_TRUE(layout.Find(First)->collapsed);
        auto const moved = layout.Float(Tree, Position());
        VERIFY_ARE_EQUAL(moved, layout.Find(First)->window);
        VERIFY_IS_TRUE(layout.Find(First)->collapsed);
        VERIFY_ARE_EQUAL(PaneId{ Second }, *layout.FindNode(Group(layout, First))->ActivePane());
        auto const separate = layout.FloatGroup(Group(layout, First), Position());
        VERIFY_ARE_NOT_EQUAL(moved, separate);
        VERIFY_IS_FALSE(layout.Find(First)->collapsed);
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Second));
        Tidy(layout);
    }

    TEST_METHOD(CenterDockWithinTheSameGroupLeavesMembershipAndTabsUnchanged)
    {
        auto layout = SettingsLayout();
        layout.Activate(First);
        auto before = ToJson(layout);
        VERIFY_IS_FALSE(layout.Dock(First, Group(layout, First), Side::Center));
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.Dock(First, Group(layout, Second), Side::Bottom));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.Dock(First, Group(layout, L"tracks"), Side::Center));
        before = ToJson(layout);
        VERIFY_IS_FALSE(layout.Dock(First, Group(layout, First), Side::Center));
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        Tidy(layout);

        auto mixed = SettingsLayout();
        VERIFY_IS_TRUE(mixed.DockWindowInto(mixed.Find(Tree)->window, Group(mixed, L"tracks"), Side::Center));
        before = ToJson(mixed);
        VERIFY_IS_FALSE(mixed.Dock(Tree, Group(mixed, Tree), Side::Center));
        VERIFY_ARE_EQUAL(before, ToJson(mixed));
        Tidy(mixed);
    }

    TEST_METHOD(OrdinaryFloatingRootDragKeepsItsCollapsedGroups)
    {
        Layout layout;
        layout.SetMainRoot(Layout::MakeGroup({ L"main" }));
        std::vector<std::unique_ptr<Node>> parts;
        parts.push_back(Layout::MakeGroup({ L"first", L"second" }));
        parts.push_back(Layout::MakeGroup({ L"collapsed" }));
        auto const floating = layout.AddFloatingWindow(
            Layout::MakeSplit(Orientation::Horizontal, std::move(parts)), Position());
        VERIFY_IS_TRUE(layout.Collapse(Group(layout, L"collapsed"), Side::Right));
        layout.ConfigureMoveUnits(Definitions());
        auto const before = ToJson(layout);
        VERIFY_IS_TRUE(layout.DragMovesWholeWindow(L"first", true));
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(L"first", false));
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(L"collapsed", true));
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(L"main", true));
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        VERIFY_ARE_EQUAL(floating, layout.Find(L"collapsed")->window);
        layout.Close(L"second");
        VERIFY_IS_TRUE(layout.DragMovesWholeWindow(L"first", true));
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(L"first", false));
        layout.Close(L"collapsed");
        VERIFY_IS_TRUE(layout.DragMovesWholeWindow(L"first", false));
        Tidy(layout);
    }

    TEST_METHOD(MoveUnitDragReusesAHostOnlyWhenEveryPaneMoves)
    {
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(layout.Collapse(Group(layout, First), Side::Right));
        VERIFY_IS_TRUE(layout.DragMovesWholeWindow(Tree, false));
        VERIFY_IS_TRUE(layout.DragMovesWholeWindow(Tree, true));
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(First, true));
        VERIFY_IS_TRUE(layout.Dock(L"mixer", Group(layout, Tree), Side::Bottom));
        VERIFY_IS_TRUE(layout.Collapse(Group(layout, L"mixer"), Side::Bottom));
        auto const before = ToJson(layout);
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(Tree, false));
        VERIFY_IS_FALSE(layout.DragMovesWholeWindow(Tree, true));
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        auto const moved = layout.Float(Tree, Position());
        VERIFY_ARE_NOT_EQUAL(moved, layout.Find(L"mixer")->window);
        VERIFY_ARE_EQUAL(moved, layout.Find(First)->window);
        VERIFY_IS_TRUE(layout.Find(First)->collapsed);
        Tidy(layout);
    }

    TEST_METHOD(EscAfterGripDragPutsTheSettingsWindowBack)
    {
        // Navigation with two attached pages, and a third page floating in its own window.
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(OpenPage(layout, Third));
        auto const settings = layout.Find(Tree)->window;
        auto const separate = layout.Float(Third, Position());
        VERIFY_ARE_NOT_EQUAL(settings, separate);
        auto const before = ToJson(layout);

        // The grip drags navigation as a tab. Its whole window moves, so the manager moves that
        // window rather than tearing it off, and Esc puts the window back. Nothing in the layout
        // changes, and the separate page keeps its own window.
        bool const gripTearsOff = !layout.DragMovesWholeWindow(Tree, false);
        VERIFY_IS_FALSE(gripTearsOff);
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true, .escape = true, .tornOff = gripTearsOff }) == DragEnd::PutWindowBack);
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        VERIFY_ARE_EQUAL(separate, layout.Find(Third)->window);

        // A page tab dragged out of the attached group tears off, and Esc puts the page back.
        bool const pageTearsOff = !layout.DragMovesWholeWindow(First, false);
        VERIFY_IS_TRUE(pageTearsOff);
        VERIFY_IS_TRUE(HowDragEnds({ .movedByManager = true, .escape = true, .tornOff = pageTearsOff }) == DragEnd::PutTornOffBack);
        Tidy(layout);
    }

    TEST_METHOD(SavedMembershipAndLegacyAdoptionAreExplicit)
    {
        auto layout = SettingsLayout();
        layout.FloatGroup(Group(layout, First), Position());
        VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(First)->window, layout.Find(Tree)->window, Side::Right));
        auto restored = FromJson(ToJson(layout));
        VERIFY_IS_TRUE(restored.has_value());
        restored->ConfigureMoveUnits(Definitions());
        VERIFY_IS_FALSE(restored->IsMoveUnitMember(Tree, First));
        VERIFY_ARE_EQUAL(size_t{ 1 }, restored->MovingPanes({ Tree }).size());

        auto legacy = SettingsLayout(false);
        legacy.ConfigureMoveUnits(Definitions());
        VERIFY_IS_TRUE(legacy.IsMoveUnitMember(Tree, First));
        auto ambiguous = SettingsLayout(false);
        VERIFY_IS_TRUE(ambiguous.DockWindowToEdge(ambiguous.Find(Tree)->window, ambiguous.MainWindow()->id, Side::Right));
        auto const before = ambiguous.AllPanes();
        ambiguous.ConfigureMoveUnits(Definitions());
        VERIFY_IS_FALSE(ambiguous.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(before == ambiguous.AllPanes());
        auto separateGroups = SettingsLayout(false);
        VERIFY_IS_TRUE(separateGroups.Dock(First, Group(separateGroups, Second), Side::Bottom));
        separateGroups.ConfigureMoveUnits(Definitions());
        VERIFY_IS_FALSE(separateGroups.IsMoveUnitMember(Tree, First));
        VERIFY_IS_FALSE(separateGroups.IsMoveUnitMember(Tree, Second));
        Tidy(*restored);
        Tidy(legacy);
        Tidy(ambiguous);
        Tidy(separateGroups);
    }

    TEST_METHOD(MalformedMembershipIsRefused)
    {
        auto const base = ToJson(SettingsLayout(false));
        for (auto const* units : {
            LR"([{"owner":"","members":[]}])",
            LR"([{"owner":"x","members":["x"]}])",
            LR"([{"owner":"x","members":["a","a"]}])",
            LR"([{"owner":"x","members":[]},{"owner":"x","members":[]}])",
            LR"([{"owner":"x","members":["y"]},{"owner":"y","members":[]}])",
            LR"([{"owner":"x","members":["a"]},{"owner":"y","members":["a"]}])",
            LR"([{"owner":"settings:tree","members":["tracks"]}])",
            LR"([{"owner":"settings:tree","members":[9]}])",
            LR"([{"owner":"settings:tree","members":{}}])" })
        {
            auto json = base;
            json.pop_back();
            json += L",\"moveUnits\":";
            json += units;
            json += L"}";
            std::wstring problem;
            VERIFY_IS_FALSE(FromJson(json, &problem).has_value());
            VERIFY_IS_FALSE(problem.empty());
        }
    }

    TEST_METHOD(AreaSwitchDoesNotClaimIndependentOrForeignPanes)
    {
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, layout.MainWindow()->id, Side::Right));
        VERIFY_IS_TRUE(layout.Dock(First, Group(layout, L"tracks"), Side::Center));
        VERIFY_IS_TRUE(layout.Dock(L"mixer", Group(layout, Second), Side::Center));
        VERIFY_IS_TRUE(settingskit::ui::ShowSettingsPanes(layout, Tree, { Third }, Third, .764));
        VERIFY_IS_TRUE(layout.Contains(First));
        VERIFY_IS_TRUE(layout.Contains(L"mixer"));
        VERIFY_IS_FALSE(layout.Contains(Second));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Third));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        layout.Close(First);
        VERIFY_IS_TRUE(settingskit::ui::ShowSettingsPanes(layout, Tree, { First, Second }, Second, .764));
        VERIFY_ARE_EQUAL(Group(layout, Second), Group(layout, First));
        VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, First));
        VERIFY_ARE_NOT_EQUAL(Group(layout, L"tracks"), Group(layout, First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Second));
        VERIFY_IS_TRUE(layout.Contains(L"mixer"));
        Tidy(layout);
    }

    TEST_METHOD(LegacyOpenSettingsReturnOnlyRequestedClosedPages)
    {
        auto layout = LegacySettings(false);
        layout.ConfigureMoveUnits(Definitions());
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Third));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Fourth));
        auto const fourthHint = layout.closedHints.at(Fourth);
        auto const pageGroup = Group(layout, First);
        VERIFY_IS_TRUE(OpenPage(layout, Third));
        VERIFY_ARE_EQUAL(pageGroup, Group(layout, Third));
        VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, Third));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Third));
        VERIFY_IS_FALSE(layout.Contains(Fourth));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Fourth));
        VERIFY_IS_FALSE(layout.closedHints.contains(Third));
        VERIFY_ARE_EQUAL(fourthHint.window, layout.closedHints.at(Fourth).window);
        VERIFY_ARE_EQUAL(fourthHint.nextTo, layout.closedHints.at(Fourth).nextTo);
        VERIFY_IS_TRUE(settingskit::ui::ShowSettingsPanes(layout, Tree, { Third, Fourth }, Fourth, .764));
        VERIFY_ARE_EQUAL(pageGroup, Group(layout, Fourth));
        VERIFY_ARE_EQUAL(PaneId{ Fourth }, *layout.FindNode(pageGroup)->ActivePane());
        VERIFY_IS_FALSE(layout.Contains(First));
        VERIFY_IS_FALSE(layout.Contains(Second));
        VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, layout.MainWindow()->id, Side::Right));
        auto const floating = layout.Float(Tree, Position());
        VERIFY_ARE_EQUAL(floating, layout.Find(Third)->window);
        VERIFY_ARE_EQUAL(floating, layout.Find(Fourth)->window);
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.FindNode(Group(layout, Tree))->panes.size());
        Tidy(layout);
    }

    TEST_METHOD(LegacyClosedSettingsReopenThroughGenericPlacement)
    {
        for (bool throughArea : { false, true })
        {
            auto layout = LegacySettings(true);
            auto const before = ToJson(layout);
            layout.ConfigureMoveUnits(Definitions());
            VERIFY_ARE_EQUAL(before, ToJson(layout));
            VERIFY_IS_FALSE(layout.moveUnits.contains(Tree));
            if (throughArea)
            {
                VERIFY_IS_TRUE(layout.Open(Tree));
                VERIFY_IS_TRUE(settingskit::ui::ShowSettingsPanes(layout, Tree, { Third, Fourth }, Fourth, .764));
            }
            else
            {
                VERIFY_IS_TRUE(OpenPage(layout, Third));
                VERIFY_IS_FALSE(layout.Contains(Fourth));
                VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Fourth));
                VERIFY_IS_TRUE(OpenPage(layout, Fourth));
            }
            VERIFY_ARE_EQUAL(layout.Find(Tree)->window, layout.Find(Third)->window);
            VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, Third));
            VERIFY_ARE_EQUAL(Group(layout, Third), Group(layout, Fourth));
            VERIFY_ARE_EQUAL(PaneId{ Fourth }, *layout.FindNode(Group(layout, Third))->ActivePane());
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Third));
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Fourth));
            VERIFY_IS_FALSE(layout.Contains(First));
            VERIFY_IS_FALSE(layout.Contains(Second));
            VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
            VERIFY_IS_TRUE(layout.closedHints.contains(First));
            VERIFY_ARE_EQUAL(PaneId{ L"mixer" }, *layout.FindNode(Group(layout, L"tracks"))->ActivePane());
            Tidy(layout);
        }
    }

    TEST_METHOD(OpeningUndecidedOwnerCanAdoptOnlyAnIntactOpenHost)
    {
        for (bool savedEmpty : { false, true })
        {
            auto source = SettingsLayout(false);
            source.Close(Tree);
            if (savedEmpty) { source.moveUnits.emplace(Tree, std::set<PaneId>{}); }
            auto loaded = FromJson(ToJson(source));
            VERIFY_IS_TRUE(loaded.has_value());
            auto& layout = *loaded;
            auto const before = ToJson(layout);
            auto const pages = Group(layout, First);
            layout.ConfigureMoveUnits(Definitions());
            VERIFY_ARE_EQUAL(before, ToJson(layout));
            VERIFY_ARE_EQUAL(savedEmpty, layout.moveUnits.contains(Tree));
            VERIFY_IS_TRUE(layout.Open(Tree));
            VERIFY_ARE_EQUAL(!savedEmpty, layout.IsMoveUnitMember(Tree, First));
            VERIFY_ARE_EQUAL(!savedEmpty, layout.IsMoveUnitMember(Tree, Second));
            VERIFY_ARE_EQUAL(pages, Group(layout, First));
            VERIFY_ARE_EQUAL(PaneId{ Second }, *layout.FindNode(pages)->ActivePane());
            Tidy(layout);
        }
    }

    TEST_METHOD(ClosedDetachedPagesReturnButOpenPeersStayIndependent)
    {
        for (bool sameWindow : { false, true })
        {
            auto layout = SettingsLayout();
            if (sameWindow)
            {
                VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, layout.MainWindow()->id, Side::Right));
                VERIFY_IS_TRUE(layout.DockGroup(Group(layout, First), Group(layout, L"tracks"), Side::Bottom));
            }
            else
            {
                VERIFY_ARE_NOT_EQUAL(NoWindow, layout.FloatGroup(Group(layout, First), Position()));
            }
            VERIFY_IS_TRUE(layout.Dock(L"mixer", Group(layout, Second), Side::Center));
            layout.Activate(Second);
            auto const independentGroup = Group(layout, Second);
            auto const independentHost = layout.Find(Second)->window;
            VERIFY_IS_TRUE(layout.Close(First));
            VERIFY_IS_TRUE(OpenPage(layout, First));
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
            VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Second));
            VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, First));
            VERIFY_ARE_NOT_EQUAL(independentGroup, Group(layout, First));
            VERIFY_ARE_EQUAL(independentGroup, Group(layout, Second));
            VERIFY_ARE_EQUAL(independentGroup, Group(layout, L"mixer"));
            VERIFY_ARE_EQUAL(PaneId{ Second }, *layout.FindNode(independentGroup)->ActivePane());
            auto const moved = layout.Float(Tree, Position());
            VERIFY_ARE_EQUAL(moved, layout.Find(First)->window);
            VERIFY_ARE_EQUAL(independentHost, layout.Find(Second)->window);
            VERIFY_ARE_EQUAL(independentHost, layout.Find(L"mixer")->window);
            Tidy(layout);
        }
    }

    TEST_METHOD(ClosingDetachedPageGroupReturnsOnlyPagesExplicitlyOpened)
    {
        for (bool closeWindow : { false, true })
        {
            auto layout = SettingsLayout();
            auto const detached = layout.FloatGroup(Group(layout, First), Position());
            if (closeWindow)
            {
                VERIFY_IS_TRUE(layout.CloseWindow(detached));
            }
            else
            {
                VERIFY_IS_TRUE(layout.Close(First));
                VERIFY_IS_TRUE(layout.Close(Second));
            }
            VERIFY_IS_TRUE(OpenPage(layout, Second));
            VERIFY_IS_FALSE(layout.Contains(First));
            VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
            VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, Second));
            VERIFY_IS_TRUE(OpenPage(layout, First));
            VERIFY_ARE_EQUAL(Group(layout, Second), Group(layout, First));
            VERIFY_ARE_EQUAL(PaneId{ First }, *layout.FindNode(Group(layout, First))->ActivePane());
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Second));
            VERIFY_ARE_EQUAL(layout.MainWindow()->id, layout.Find(L"mixer")->window);
            Tidy(layout);
        }
    }

    TEST_METHOD(SavedEmptyDecisionAndReopenHistoryRemainExplicit)
    {
        auto source = SettingsLayout(false);
        source.moveUnits.emplace(Tree, std::set<PaneId>{});
        VERIFY_IS_TRUE(source.Close(First));
        auto loaded = FromJson(ToJson(source));
        VERIFY_IS_TRUE(loaded.has_value());
        auto before = *loaded;
        before.ConfigureMoveUnits(Definitions());
        VERIFY_IS_TRUE(before.moveUnits.at(Tree).empty());
        auto after = before;
        auto const independentGroup = Group(before, Second);
        VERIFY_IS_TRUE(OpenPage(after, First));
        VERIFY_IS_TRUE(after.IsMoveUnitMember(Tree, First));
        VERIFY_IS_FALSE(after.IsMoveUnitMember(Tree, Second));
        VERIFY_ARE_EQUAL(independentGroup, Group(after, Second));
        VERIFY_ARE_NOT_EQUAL(independentGroup, Group(after, First));
        VERIFY_ARE_NOT_EQUAL(Group(after, Tree), Group(after, First));
        LayoutHistory history;
        history.Push(before);
        auto undone = history.Undo(after);
        VERIFY_IS_TRUE(undone.has_value());
        VERIFY_ARE_EQUAL(ToJson(before), ToJson(*undone));
        VERIFY_IS_TRUE(undone->moveUnits.at(Tree).empty());
        auto redone = history.Redo(*undone);
        VERIFY_IS_TRUE(redone.has_value());
        VERIFY_ARE_EQUAL(ToJson(after), ToJson(*redone));
        Tidy(*undone);
        Tidy(*redone);
    }

    TEST_METHOD(ReopenedPagesNeverJoinNavigationTabsOrCollapsedNavigation)
    {
        for (bool collapsed : { false, true })
        {
            auto layout = SettingsLayout();
            VERIFY_IS_TRUE(layout.Dock(First, Group(layout, Tree), Side::Center));
            VERIFY_IS_TRUE(OpenPage(layout, Third));
            VERIFY_ARE_EQUAL(Group(layout, Second), Group(layout, Third));
            VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, Third));
            VERIFY_IS_TRUE(layout.Close(Second));
            VERIFY_IS_TRUE(layout.Close(Third));
            if (collapsed)
            {
                VERIFY_IS_TRUE(layout.DockWindowToEdge(layout.Find(Tree)->window, layout.MainWindow()->id, Side::Right));
                VERIFY_IS_TRUE(layout.Collapse(Group(layout, Tree), Side::Right));
            }
            VERIFY_IS_TRUE(OpenPage(layout, Second));
            VERIFY_IS_FALSE(layout.Find(Tree)->collapsed);
            VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, Second));
            VERIFY_ARE_EQUAL(Group(layout, Tree), Group(layout, First));
            VERIFY_ARE_EQUAL(PaneId{ First }, *layout.FindNode(Group(layout, Tree))->ActivePane());
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Second));
            Tidy(layout);
        }
    }

    TEST_METHOD(OrdinaryReopeningKeepsHintsAndOpenSettingsStayPut)
    {
        auto layout = SettingsLayout();
        auto const separate = layout.Float(First, Position());
        VERIFY_IS_TRUE(layout.Close(Tree));
        auto const before = ToJson(layout);
        VERIFY_IS_TRUE(OpenPage(layout, First));
        VERIFY_ARE_EQUAL(before, ToJson(layout));
        VERIFY_IS_FALSE(layout.Contains(Tree));
        VERIFY_ARE_EQUAL(separate, layout.Find(First)->window);
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.Close(L"mixer"));
        auto const closed = ToJson(layout);
        VERIFY_IS_FALSE(layout.Open(L"mixer", [](Layout&, PaneId const&) { return false; }, true));
        VERIFY_ARE_EQUAL(closed, ToJson(layout));
        bool usedFallback = false;
        VERIFY_IS_TRUE(layout.Open(L"mixer", [&](Layout&, PaneId const&) { usedFallback = true; return false; }));
        VERIFY_IS_FALSE(usedFallback);
        VERIFY_ARE_EQUAL(Group(layout, L"tracks"), Group(layout, L"mixer"));
        Tidy(layout);
    }

    TEST_METHOD(ReturningPageExpandsAndJoinsACollapsedAttachedGroup)
    {
        for (bool throughArea : { false, true })
        {
            auto layout = SettingsLayout();
            auto const window = layout.Find(Tree)->window;
            VERIFY_IS_TRUE(layout.Collapse(Group(layout, First), Side::Right));
            VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Groups(window).size());
            VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Window(window)->collapsed.size());
            if (throughArea)
            {
                VERIFY_IS_TRUE(settingskit::ui::ShowSettingsPanes(layout, Tree, { Third }, Third, .764));
            }
            else
            {
                VERIFY_IS_TRUE(OpenPage(layout, Third));
            }
            VERIFY_IS_TRUE(layout.Window(window)->collapsed.empty());
            VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Groups(window).size());
            VERIFY_IS_FALSE(layout.Find(Third)->collapsed);
            VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, Third));
            VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Third));
            VERIFY_ARE_EQUAL(PaneId{ Third }, *layout.FindNode(Group(layout, Third))->ActivePane());
            VERIFY_ARE_EQUAL(!throughArea, layout.Contains(First));
            VERIFY_ARE_EQUAL(!throughArea, layout.Contains(Second));
            if (!throughArea)
            {
                VERIFY_ARE_EQUAL(Group(layout, First), Group(layout, Third));
                VERIFY_ARE_EQUAL(Group(layout, Second), Group(layout, Third));
            }
            Tidy(layout);
        }

        auto both = SettingsLayout();
        auto const host = both.Find(Tree)->window;
        VERIFY_IS_TRUE(both.OpenBeside(Third, First, Side::Bottom, 0, SettingsDefault()));
        VERIFY_IS_TRUE(both.AttachToMoveUnit(Tree, Third));
        VERIFY_IS_TRUE(both.Collapse(Group(both, Third), Side::Bottom));
        VERIFY_IS_TRUE(OpenPage(both, Fourth));
        VERIFY_ARE_EQUAL(Group(both, First), Group(both, Fourth));
        VERIFY_ARE_NOT_EQUAL(Group(both, Tree), Group(both, Fourth));
        VERIFY_IS_TRUE(both.Find(Third)->collapsed);
        VERIFY_ARE_EQUAL(size_t{ 1 }, both.Window(host)->collapsed.size());
        VERIFY_IS_TRUE(both.IsMoveUnitMember(Tree, Fourth));
        Tidy(both);
    }

    TEST_METHOD(ClosingATornOffPageReturnsItBesideNavigation)
    {
        auto layout = SettingsLayout();
        auto const settings = layout.Find(Tree)->window;
        Placement torn = Position();
        torn.bounds = { 1200, 300, 420, 520 };
        auto const separate = layout.Float(First, torn);
        VERIFY_ARE_NOT_EQUAL(NoWindow, separate);
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        auto const before = layout;
        VERIFY_IS_TRUE(layout.CloseWindow(separate));
        VERIFY_IS_FALSE(layout.Contains(First));

        auto const back = ReturnClosedPanes(layout, { { First, ReturnToSettings() } });
        VERIFY_ARE_EQUAL(size_t{ 1 }, back.size());
        VERIFY_ARE_EQUAL(PaneId{ First }, back.front());
        VERIFY_ARE_EQUAL(settings, layout.Find(First)->window);
        VERIFY_ARE_EQUAL(Group(layout, Second), Group(layout, First));
        VERIFY_ARE_NOT_EQUAL(Group(layout, Tree), Group(layout, First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_ARE_EQUAL(PaneId{ Second }, *layout.FindNode(Group(layout, Second))->ActivePane());
        VERIFY_IS_FALSE(layout.closedHints.contains(First));
        VERIFY_IS_TRUE(layout.Window(separate) == nullptr);
        Tidy(layout);

        // The commit remembers the window the page left, so floating it again goes back there.
        layout.RememberFloating(before);
        VERIFY_IS_TRUE(layout.lastFloating.contains(First));
        VERIFY_ARE_EQUAL(torn.bounds.x, layout.lastFloating.at(First).bounds.x);
        VERIFY_ARE_EQUAL(torn.bounds.width, layout.lastFloating.at(First).bounds.width);
        VERIFY_ARE_EQUAL(torn.bounds.height, layout.lastFloating.at(First).bounds.height);

        // Two pages torn off together go back together; the first one back makes the page group
        // beside navigation and stays the tab showing.
        auto both = SettingsLayout();
        auto const group = both.FloatGroup(Group(both, First), torn);
        VERIFY_ARE_NOT_EQUAL(NoWindow, group);
        VERIFY_IS_FALSE(both.IsMoveUnitMember(Tree, First));
        VERIFY_IS_FALSE(both.IsMoveUnitMember(Tree, Second));
        VERIFY_IS_TRUE(both.CloseWindow(group));
        auto const returned = ReturnClosedPanes(both, { { First, ReturnToSettings() }, { Second, ReturnToSettings() } });
        VERIFY_ARE_EQUAL(size_t{ 2 }, returned.size());
        VERIFY_ARE_EQUAL(both.Find(Tree)->window, both.Find(First)->window);
        VERIFY_ARE_EQUAL(Group(both, First), Group(both, Second));
        VERIFY_ARE_NOT_EQUAL(Group(both, Tree), Group(both, First));
        VERIFY_IS_TRUE(both.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(both.IsMoveUnitMember(Tree, Second));
        VERIFY_ARE_EQUAL(PaneId{ First }, *both.FindNode(Group(both, First))->ActivePane());
        Tidy(both);
    }

    TEST_METHOD(PagesStayClosedWhenAttachedOrNavigationIsGoneOrCollapsed)
    {
        auto expectClosed = [](Layout& layout, PaneId const& page)
        {
            VERIFY_IS_FALSE(layout.Contains(page));
            auto const closed = ToJson(layout);
            VERIFY_IS_TRUE(ReturnClosedPanes(layout, { { page, ReturnToSettings() } }).empty());
            VERIFY_IS_FALSE(layout.Contains(page));
            VERIFY_ARE_EQUAL(closed, ToJson(layout));
            Tidy(layout);
        };

        // Closed while attached: the user closed it in Settings, so it stays closed.
        auto attached = SettingsLayout();
        VERIFY_IS_TRUE(attached.Close(First));
        VERIFY_IS_TRUE(attached.IsMoveUnitMember(Tree, First));
        expectClosed(attached, First);

        // Settings closed first.
        auto gone = SettingsLayout();
        auto const pageWindow = gone.Float(First, Position());
        VERIFY_IS_TRUE(gone.CloseWindow(gone.Find(Tree)->window));
        VERIFY_IS_TRUE(gone.CloseWindow(pageWindow));
        expectClosed(gone, First);

        // Navigation collapsed to an edge: picking the area brings the page back later.
        auto collapsed = SettingsLayout();
        auto const separate = collapsed.Float(First, Position());
        VERIFY_IS_TRUE(collapsed.DockWindowToEdge(collapsed.Find(Tree)->window, collapsed.MainWindow()->id, Side::Right));
        VERIFY_IS_TRUE(collapsed.Collapse(Group(collapsed, Tree), Side::Right));
        VERIFY_IS_TRUE(collapsed.CloseWindow(separate));
        expectClosed(collapsed, First);
    }

    TEST_METHOD(ReturnOffersWorkOnACopy)
    {
        auto layout = SettingsLayout();
        auto const separate = layout.Float(First, Position());
        VERIFY_IS_TRUE(layout.CloseWindow(separate));
        auto const closed = ToJson(layout);

        // Changes made before a refusal, a failure, or an answer that didn't open the pane are dropped.
        auto refuses = [](Layout& candidate, PaneId const&) { candidate.Close(L"mixer"); return false; };
        auto throws = [](Layout& candidate, PaneId const&) -> bool { candidate.Close(L"mixer"); throw std::runtime_error("offer failed"); };
        auto claims = [](Layout& candidate, PaneId const&) { candidate.Close(L"mixer"); return true; };
        VERIFY_IS_TRUE(ReturnClosedPanes(layout, { { First, refuses } }).empty());
        VERIFY_ARE_EQUAL(closed, ToJson(layout));
        VERIFY_THROWS(ReturnClosedPanes(layout, { { First, throws } }), std::runtime_error);
        VERIFY_ARE_EQUAL(closed, ToJson(layout));
        VERIFY_IS_TRUE(ReturnClosedPanes(layout, { { First, claims } }).empty());
        VERIFY_ARE_EQUAL(closed, ToJson(layout));

        // A pane that's still open, or has no offer, isn't offered.
        bool asked = false;
        auto counts = [&asked](Layout&, PaneId const&) { asked = true; return false; };
        VERIFY_IS_TRUE(ReturnClosedPanes(layout, { { Second, counts }, { First, ReturnOffer{} } }).empty());
        VERIFY_IS_FALSE(asked);
        VERIFY_ARE_EQUAL(closed, ToJson(layout));
        Tidy(layout);
    }

    TEST_METHOD(ExplicitTargetBeatsReturnToSettingsForAClosedPage)
    {
        bool usedDefault = false;
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(layout.Close(First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.OpenBeside(First, L"tracks", Side::Bottom, .4, SettingsDefault(&usedDefault)));
        VERIFY_IS_FALSE(usedDefault);
        VERIFY_ARE_EQUAL(layout.MainWindow()->id, layout.Find(First)->window);
        VERIFY_ARE_NOT_EQUAL(Group(layout, L"tracks"), Group(layout, First));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Second));
        VERIFY_IS_FALSE(layout.closedHints.contains(First));
        Tidy(layout);

        auto together = SettingsLayout();
        VERIFY_IS_TRUE(together.Close(First));
        VERIFY_IS_TRUE(together.OpenBeside(First, Tree, Side::Bottom, 0, SettingsDefault(&usedDefault)));
        VERIFY_IS_FALSE(usedDefault);
        auto const old = together.Find(Tree)->window;
        VERIFY_ARE_EQUAL(old, together.Find(First)->window);
        VERIFY_ARE_NOT_EQUAL(Group(together, Tree), Group(together, First));
        VERIFY_ARE_NOT_EQUAL(Group(together, Second), Group(together, First));
        VERIFY_IS_FALSE(together.IsMoveUnitMember(Tree, First));
        auto const moved = together.Float(Tree, Position());
        VERIFY_ARE_EQUAL(moved, together.Find(Second)->window);
        VERIFY_ARE_EQUAL(old, together.Find(First)->window);
        Tidy(together);
    }

    TEST_METHOD(ExplicitCenterTargetsFollowTheAttachedGroupRules)
    {
        bool usedDefault = false;
        auto layout = SettingsLayout();
        VERIFY_IS_TRUE(layout.OpenBeside(Third, Second, Side::Center, 0, SettingsDefault(&usedDefault)));
        VERIFY_ARE_EQUAL(Group(layout, Second), Group(layout, Third));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Third));
        VERIFY_ARE_EQUAL(PaneId{ Third }, *layout.FindNode(Group(layout, Third))->ActivePane());
        VERIFY_IS_TRUE(layout.OpenBeside(Fourth, L"tracks", Side::Center, 0, SettingsDefault(&usedDefault)));
        VERIFY_ARE_EQUAL(Group(layout, L"tracks"), Group(layout, Fourth));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, Fourth));
        VERIFY_ARE_EQUAL(Group(layout, First), Group(layout, Second));
        VERIFY_IS_FALSE(usedDefault);
        Tidy(layout);

        auto hidden = SettingsLayout();
        VERIFY_IS_TRUE(hidden.Collapse(Group(hidden, Second), Side::Right));
        VERIFY_IS_TRUE(hidden.OpenBeside(Third, Second, Side::Right, 0, SettingsDefault(&usedDefault)));
        VERIFY_IS_TRUE(hidden.Find(Third)->collapsed);
        VERIFY_ARE_EQUAL(Group(hidden, Second), Group(hidden, Third));
        VERIFY_IS_TRUE(hidden.IsMoveUnitMember(Tree, Third));
        VERIFY_IS_FALSE(usedDefault);
        Tidy(hidden);
    }

    TEST_METHOD(CloseReopenForgetAndReconcileKeepBoundaries)
    {
        auto layout = SettingsLayout();
        layout.CloseWindow(layout.Find(Tree)->window);
        VERIFY_IS_TRUE(layout.Open(Tree));
        VERIFY_IS_TRUE(settingskit::ui::ShowSettingsPanes(layout, Tree, { First, Second }, Second, .764));
        VERIFY_ARE_EQUAL(layout.Find(Tree)->window, layout.Find(First)->window);
        VERIFY_IS_TRUE(layout.Forget(First));
        VERIFY_IS_FALSE(layout.IsMoveUnitMember(Tree, First));
        layout.Reconcile({ Tree, Second, L"tracks", L"mixer" });
        VERIFY_IS_FALSE(layout.Contains(First));
        VERIFY_IS_TRUE(layout.Forget(Tree));
        VERIFY_IS_TRUE(layout.moveUnits.empty());
        Tidy(layout);
    }

    TEST_METHOD(HistoryAndTransitionRefusalKeepMembershipAtomic)
    {
        auto before = SettingsLayout();
        auto after = before;
        after.Float(First, Position());
        LayoutHistory history;
        history.Push(before);
        auto undone = history.Undo(after);
        VERIFY_IS_TRUE(undone->IsMoveUnitMember(Tree, First));
        VERIFY_IS_FALSE(history.CanUndo());
        auto redone = history.Redo(*undone);
        VERIFY_IS_FALSE(redone->IsMoveUnitMember(Tree, First));

        DockTransitionGate gate;
        auto current = before;
        auto describe = [&]
        {
            DockTransition result;
            result.before = current;
            result.after = after;
            return result;
        };
        VERIFY_IS_FALSE(gate.Run([](auto const&) { return false; }, {}, describe, [] {},
            [&] { current = after; }));
        VERIFY_ARE_EQUAL(ToJson(before), ToJson(current));
        bool rolledBack = false;
        bool threw = false;
        try
        {
            gate.Run([](auto const&) { return true; },
                [&](auto const&, DockTransitionOutcome outcome) { rolledBack = outcome == DockTransitionOutcome::RolledBack; },
                describe, [] { throw std::runtime_error("fake host preparation failure"); }, [&] { current = after; });
        }
        catch (std::runtime_error const&) { threw = true; }
        VERIFY_IS_TRUE(threw);
        VERIFY_IS_TRUE(rolledBack);
        VERIFY_ARE_EQUAL(ToJson(before), ToJson(current));
        Tidy(current);
    }

    TEST_METHOD(ClosedAttachedPagesFollowTheOwnerRatherThanAnOldHost)
    {
        auto layout = SettingsLayout();
        layout.Close(First);
        layout.Close(Second);
        VERIFY_IS_TRUE(layout.DockToEdge(Tree, layout.MainWindow()->id, Side::Right));
        auto const floating = layout.Float(Tree, Position());
        VERIFY_IS_TRUE(layout.Open(First));
        VERIFY_IS_TRUE(layout.Open(Second));
        VERIFY_ARE_EQUAL(floating, layout.Find(First)->window);
        VERIFY_ARE_EQUAL(floating, layout.Find(Second)->window);
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, First));
        VERIFY_IS_TRUE(layout.IsMoveUnitMember(Tree, Second));
        Tidy(layout);
    }
};
