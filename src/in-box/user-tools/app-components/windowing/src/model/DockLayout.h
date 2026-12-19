// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The dock model: windows, their dock trees, and every operation that changes them.
//
// Plain C++ with no WinUI in it, so it's quick to test. The view builds controls from this model
// and turns pointer and keyboard input into the operations below. Each operation either changes
// the layout and returns true, or leaves it untouched and returns false (a drop that makes no
// sense, such as docking a group beside itself). After every change the tree is tidied:
// empty groups go away, a split with one child is replaced by that child, a split inside a split
// of the same direction is merged into it, a floating window with no docked group gets its
// collapsed groups back, and a floating window with nothing in it is removed.

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace docking
{
    // Horizontal: children side by side, left to right. Vertical: stacked, top to bottom.
    enum class Orientation : uint8_t
    {
        Horizontal,
        Vertical,
    };

    // Where a drop goes, relative to a group or a window's edge. Center means "as a tab".
    enum class Side : uint8_t
    {
        Left,
        Top,
        Right,
        Bottom,
        Center,
    };

    using PaneId = std::wstring;
    using NodeId = uint32_t;
    using WindowId = uint32_t;

    constexpr NodeId NoNode = 0;
    constexpr WindowId NoWindow = 0;

    struct Rect
    {
        int32_t x = 0;
        int32_t y = 0;
        int32_t width = 0;
        int32_t height = 0;

        int32_t Right() const { return x + width; }
        int32_t Bottom() const { return y + height; }
        bool Contains(_In_ int32_t px, _In_ int32_t py) const { return px >= x && py >= y && px < Right() && py < Bottom(); }
        bool Empty() const { return width <= 0 || height <= 0; }
        bool operator==(Rect const&) const = default;
    };

    // Where a window sits. Physical pixels in virtual-screen coordinates, plus the monitor it was
    // on, so a layout can be put back sensibly on a PC with other monitors.
    struct Placement
    {
        Rect bounds;
        std::wstring monitor;
        Rect monitorRect;
        uint32_t dpi = 96;
        bool maximized = false;

        bool operator==(Placement const&) const = default;
    };

    // A node is either a group (tabs) or a split (children with weights).
    struct Node
    {
        NodeId id = NoNode;
        bool isGroup = true;

        std::vector<PaneId> panes;
        size_t active = 0;

        Orientation orientation = Orientation::Horizontal;
        std::vector<std::unique_ptr<Node>> children;
        std::vector<double> weights;

        std::unique_ptr<Node> Clone() const;
        PaneId const* ActivePane() const;
    };

    // A group collapsed to one edge of its window: its tabs sit on a strip there, and a tab slides
    // its pane out over the layout. `group` is an ordinary group node, so tabs, activation, and
    // moving a pane out of it work as they do anywhere else. It docks back on `side` of the
    // smallest part of the tree holding every pane in `beside` (the part it was next to), taking
    // `share` of that split. `size` is how far it slides out, in DIPs (0 means the app's default).
    struct CollapsedGroup
    {
        std::unique_ptr<Node> group;
        Side edge = Side::Left;
        double size = 0;
        std::vector<PaneId> beside;
        Side side = Side::Left;
        double share = 0;
    };

    struct DockWindow
    {
        WindowId id = NoWindow;
        bool isMain = false;
        std::wstring name;
        bool pinned = false;
        Placement placement;
        std::unique_ptr<Node> root;

        // A pane that fills the window for now; empty when every group shows.
        PaneId filled;

        // Groups collapsed to the window's edges, in the order they were collapsed.
        std::vector<CollapsedGroup> collapsed;

        bool HasSingleFloatingTab() const noexcept;
        std::unique_ptr<DockWindow> Clone() const;
    };

    // A window the library doesn't draw (another process's window): a layout still records where it was.
    struct OutsideWindow
    {
        std::wstring id;
        Placement placement;
        bool pinned = false;
        bool open = false;

        bool operator==(OutsideWindow const&) const = default;
    };

    struct PanePlace
    {
        WindowId window = NoWindow;
        NodeId group = NoNode;
        size_t index = 0;
        bool collapsed = false;
    };

    struct ClosedFloatingWindow
    {
        Placement placement;
        std::wstring name;
        bool pinned = false;
    };

    // Where a closed pane goes back to when it's opened again, even if its floating host is gone.
    struct ClosedHint
    {
        WindowId window = NoWindow;
        PaneId nextTo;
        Side side = Side::Center;
        std::optional<ClosedFloatingWindow> floating;
    };

    // A name for a floating window that holds exactly `panes`, docked or collapsed, and no other
    // pane (DockOptions::floatingWindowNames).
    struct PaneSetName
    {
        std::set<PaneId> panes;
        std::wstring name;
    };

    class Layout
    {
    public:
        Layout();
        Layout(_In_ Layout const& other);
        Layout& operator=(_In_ Layout const& other);
        Layout(Layout&&) noexcept = default;
        Layout& operator=(Layout&&) noexcept = default;

        std::wstring name;
        std::vector<OutsideWindow> outside;
        std::map<PaneId, ClosedHint> closedHints;
        // Panes for which Restore layout was chosen while alone in a floating window.
        std::set<PaneId> showSingleTab;

        // Explicit attachments, not inferred from a window or a pane-name prefix. Closed
        // members retain their attachment. An empty entry also records a deliberate separation.
        std::map<PaneId, std::set<PaneId>> moveUnits;

        // Where each pane's floating window was when the pane last left one (docked, closed, or
        // moved to another window), so floating the pane again can put it back there.
        std::map<PaneId, Placement> lastFloating;

        // For a change from `before` to this layout: keeps every memory `before` has (they're the
        // newest, so undo, redo, and switching layouts don't take one back), then remembers the
        // floating window of each pane that's no longer in it. The main window isn't floating.
        void RememberFloating(_In_ Layout const& before);

        // The pane a floating window holding `panes` takes its size from when nothing about the window
        // is remembered: the one pane, or the owner of a move unit (moveUnits) that holds every other
        // pane, as Settings' navigation holds its pages. Empty when there's no such pane, such as two
        // panes that don't belong together.
        PaneId SizingPane(_In_ std::vector<PaneId> const& panes) const;

        // Reset window positions and sizes, in the model: forgets where every window was. lastFloating
        // is emptied, the main window gets `main`, and each floating window gets place(sizing, n): the
        // pane it takes its size from (SizingPane, maybe empty) and its number, counting from 0. Open
        // floating windows come first, in the order Windows() has them. Then comes each window that
        // closed panes open in again (ClosedHint::floating), once for all the panes closed from it; a
        // closed pane whose window is still open gets that window's place. Panes stay where they are,
        // docked, floating or closed, and windows keep their names and pins. No window stays maximized.
        void ResetWindowPlaces(_In_ Placement const& main, _In_ std::function<Placement(PaneId const& sizing, size_t index)> const& place);

        // Registration data isn't serialized. Only an intact, dedicated legacy host can be
        // adopted when there is no saved entry; ambiguous layouts keep their panes independent.
        void ConfigureMoveUnits(_In_ std::map<PaneId, std::set<PaneId>> const& definitions);
        bool AttachToMoveUnit(_In_ PaneId const& owner, _In_ PaneId const& pane);
        bool IsMoveUnitMember(_In_ PaneId const& owner, _In_ PaneId const& pane) const;
        std::vector<PaneId> MovingPanes(_In_ std::vector<PaneId> const& selection) const;
        // A tab/group drag can move this floating host without changing the layout.
        bool DragMovesWholeWindow(_In_ PaneId const& pane, _In_ bool wholeGroup) const;
        NodeId AttachedGroup(_In_ PaneId const& owner) const;
        bool MoveUnitsAreValid(_Out_opt_ std::wstring* problem = nullptr) const;

        // ---- building

        static std::unique_ptr<Node> MakeGroup(_In_ std::vector<PaneId> panes, _In_ size_t active = 0);
        static std::unique_ptr<Node> MakeSplit(_In_ Orientation orientation, _In_ std::vector<std::unique_ptr<Node>> children, _In_ std::vector<double> weights = {});

        // Replaces the main window's tree.
        void SetMainRoot(_In_ std::unique_ptr<Node> root);
        WindowId AddFloatingWindow(_In_ std::unique_ptr<Node> root, _In_ Placement const& placement, _In_ std::wstring name = {});

        // ---- queries

        std::vector<std::unique_ptr<DockWindow>> const& Windows() const { return m_windows; }
        DockWindow* Window(_In_ WindowId id);
        DockWindow const* Window(_In_ WindowId id) const;
        DockWindow* MainWindow();
        DockWindow const* MainWindow() const;
        PaneId const& FilledPane(_In_ DockWindow const& window, _In_ bool fillSingleTab) const noexcept;

        std::optional<PanePlace> Find(_In_ PaneId const& pane) const;
        bool Contains(_In_ PaneId const& pane) const { return Find(pane).has_value(); }
        Node* FindNode(_In_ NodeId id, _Out_opt_ WindowId* window = nullptr);
        Node const* FindNode(_In_ NodeId id, _Out_opt_ WindowId* window = nullptr) const;
        Node* Parent(_In_ NodeId id, _Out_opt_ size_t* index = nullptr);

        // Groups in reading order (depth first, left to right, top to bottom). Collapsed groups
        // aren't in it; Panes and AllPanes include their panes, after the docked ones.
        std::vector<Node const*> Groups(_In_ WindowId window) const;
        std::vector<PaneId> Panes(_In_ WindowId window) const;
        std::vector<PaneId> AllPanes() const;

        // The name of the first entry in `names` whose panes are exactly the panes in `window`, docked
        // or collapsed. Empty for the main window, a window someone named, or no match.
        std::wstring PaneSetNameFor(_In_ WindowId window, _In_ std::vector<PaneSetName> const& names) const;

        bool IsCollapsed(_In_ NodeId group) const;
        CollapsedGroup const* Collapsed(_In_ NodeId group, _Out_opt_ WindowId* window = nullptr) const;

        // The window edge closest to a docked group; of edges equally close, the one it runs
        // along the most, then Left, Right, Bottom, Top. A group spanning the window's whole
        // width goes to the top or bottom; one spanning its whole height, to a side.
        Side NearestEdge(_In_ NodeId group) const;

        // ---- operations

        bool Dock(_In_ PaneId const& pane, _In_ NodeId targetGroup, _In_ Side side);
        bool DockGroup(_In_ NodeId sourceGroup, _In_ NodeId targetGroup, _In_ Side side);
        bool DockWindowInto(_In_ WindowId source, _In_ NodeId targetGroup, _In_ Side side);

        bool DockToEdge(_In_ PaneId const& pane, _In_ WindowId target, _In_ Side side);
        bool DockGroupToEdge(_In_ NodeId sourceGroup, _In_ WindowId target, _In_ Side side);
        bool DockWindowToEdge(_In_ WindowId source, _In_ WindowId target, _In_ Side side);

        WindowId Float(_In_ PaneId const& pane, _In_ Placement const& placement);
        WindowId FloatGroup(_In_ NodeId group, _In_ Placement const& placement);

        // Closing records where the pane was, so Open can put it back.
        bool Close(_In_ PaneId const& pane);
        bool CloseWindow(_In_ WindowId window);

        // For a pane that no longer exists: takes it out as Close would but records no hint, and
        // drops its own hint and every other reference to it (another hint's nextTo, a collapsed
        // group's beside), so a later pane with the same id starts fresh. True when anything changed.
        bool Forget(_In_ PaneId const& pane);

        // For loading layouts: records a hint and keeps its host id from being reused.
        void SetClosedHint(_In_ PaneId const& pane, _In_ ClosedHint const& hint);

        // Opens a pane where it last was. If there's nowhere sensible, `fallback` decides
        // (it should call Dock/AddTab itself); with no fallback it becomes a tab of the main
        // window's first group, or the main window's whole tree when that's empty.
        // With preferDefaultPlace, a closed pane uses fallback instead of its hint; an already-open
        // pane is only activated. fallback may have changed this layout (opened an owner, expanded a
        // group) by the time it returns false or throws, and Open doesn't undo that: the caller must
        // discard this layout, as DockManager does by editing a copy.
        bool Open(_In_ PaneId const& pane, _In_ std::function<bool(Layout&, PaneId const&)> const& fallback = {},
            _In_ bool preferDefaultPlace = false);
        bool AddTab(_In_ PaneId const& pane, _In_ NodeId group);

        // Opens a pane beside another pane, or moves it there when it's open already: on `side`
        // of the target's group (Center makes it a tab there). `share` (between 0 and 1, not
        // counting either) is the part of the target's old space the pane gets; anything else
        // means half. When the target isn't open (or is the pane itself), the pane opens as Open
        // would with `fallback`, or just becomes the active tab when it's open already. Nothing
        // docks beside a collapsed group, so a target there gets the pane as a tab in its group.
        // A closed move-unit pane follows the move rules at a valid target: it detaches, and a
        // center drop (or a collapsed target) joins the one unit whose group it lands in.
        // True when the pane is open afterward.
        bool OpenBeside(_In_ PaneId const& pane, _In_ PaneId const& target, _In_ Side side, _In_ double share = 0, _In_ std::function<bool(Layout&, PaneId const&)> const& fallback = {});

        bool Activate(_In_ PaneId const& pane);
        bool Reorder(_In_ NodeId group, _In_ size_t from, _In_ size_t to);

        bool SetWeights(_In_ NodeId split, _In_ std::vector<double> weights);
        // Moves the splitter between children index-1 and index by `delta` (a fraction of the
        // split's size), keeping each child at least `minFraction`.
        bool MoveSplitter(_In_ NodeId split, _In_ size_t index, _In_ double delta, _In_ double minFraction = 0.05);

        // Fill doesn't apply to a collapsed pane.
        bool Fill(_In_ PaneId const& pane, _In_ bool fillSingleTab = false);
        bool Unfill(_In_ WindowId window, _In_ bool fillSingleTab = false);

        // Collapses a docked group to an edge of its window (not Center). A floating window's
        // last docked group can't collapse, since the window would have nothing to show.
        bool Collapse(_In_ NodeId group, _In_ Side edge);
        // Docks a collapsed group back where it was, or along its edge when that's gone.
        bool Expand(_In_ NodeId group);
        bool SetCollapsedSize(_In_ NodeId group, _In_ double size);
        // For loading layouts: adds a collapsed group to a window as it is.
        bool AddCollapsed(_In_ WindowId window, _In_ CollapsedGroup collapsed);

        bool SetPinned(_In_ WindowId window, _In_ bool pinned);
        bool SetName(_In_ WindowId window, _In_ std::wstring name);
        bool SetPlacement(_In_ WindowId window, _In_ Placement const& placement);

        // Drops panes the app doesn't know (a layout from a newer or older version) and returns
        // the known panes the layout doesn't place.
        std::vector<PaneId> Reconcile(_In_ std::vector<PaneId> const& known);

        // Checks the tidy-up rules hold; tests use it after every operation.
        bool IsTidy(_Out_opt_ std::wstring* problem = nullptr) const;

    private:
        std::vector<std::unique_ptr<docking::DockWindow>> m_windows;
        NodeId m_nextNode = 1;
        WindowId m_nextWindow = 1;
        std::map<PaneId, std::set<PaneId>> m_moveUnitDefinitions;

        bool OpenRemembered(_In_ PaneId const& pane, _In_ std::function<bool(Layout&, PaneId const&)> const& fallback);
        bool UsesMoveUnit(_In_ std::vector<PaneId> const& selection) const;
        // The one owner whose owner or member is in `group` outside `moving`; empty when none or several.
        PaneId SoleMoveUnitOwner(_In_ NodeId group, _In_ std::set<PaneId> const& moving) const;
        // After a closed pane opens at an explicit target: detaches it, then attaches it to `owner`.
        void JoinMoveUnit(_In_ PaneId const& pane, _In_ PaneId const& owner);
        WindowId MoveSelection(_In_ std::vector<PaneId> const& selection, _In_ NodeId targetGroup,
            _In_ WindowId targetWindow, _In_ Side side, _In_opt_ Placement const* floating, _In_ double share = 0);
        void TrimMoveUnits();

        void AssignIds(_Inout_ Node& node);
        void Tidy();

        std::unique_ptr<Node> TakePane(_In_ PaneId const& pane);
        std::unique_ptr<Node> TakeGroup(_In_ NodeId group);
        std::unique_ptr<Node> TakeWindowRoot(_In_ WindowId window);

        bool InsertAt(_In_ std::unique_ptr<Node> payload, _In_ NodeId targetGroup, _In_ Side side);
        bool InsertAtEdge(_In_ std::unique_ptr<Node> payload, _In_ WindowId window, _In_ Side side);

        void RecordClosedHint(_In_ PaneId const& pane);
    };

    Orientation OrientationFor(_In_ Side side);
    bool IsBefore(_In_ Side side);

    // A pane someone closed, offered back to the app (PaneSpec::returnOnClose): given a copy of the
    // layout without the pane, it opens the pane there and returns true, or returns false to leave
    // the pane closed.
    using ReturnOffer = std::function<bool(Layout&, PaneId const&)>;

    // After a close: offers each pane that `layout` no longer has to its offer, in order, each on a
    // copy of the layout. The copy replaces `layout` only when the offer returns true and the pane
    // is open in it, so a refusal, or an offer that throws, leaves only the close. Returns the panes
    // that went back.
    std::vector<PaneId> ReturnClosedPanes(_Inout_ Layout& layout, _In_ std::vector<std::pair<PaneId, ReturnOffer>> const& offers);
}
