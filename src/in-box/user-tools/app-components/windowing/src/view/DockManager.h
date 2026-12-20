// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The docking view: turns the dock model into WinUI 3 windows and handles everything the user
// does with them (drag, drop, tabs, splitters, pins, menus, keys, screen readers).
//
// An app registers its panes, gives the manager a starting layout, and the manager makes and
// owns its hosts; it can reuse an app's main window. Panes keep their content (and
// so their state) when they move between groups and windows.
//
//   docking::ui::DockOptions options;
//   options.appName = L"My app";
//   options.commands = &commandRegistry;
//   docking::ui::DockManager dock(options);
//   dock.RegisterPane({ L"explorer", L"Explorer", L"\uEC50", true, [] { return MakeExplorer(); } });
//   dock.Start(layout);

#pragma once

#include "Appearance.h"
#include "CloseAsk.h"
#include "DockLayout.h"
#include "DockTransition.h"
#include "EscapeRule.h"
#include "Geometry.h"
#include "HostAppearance.h"
#include "LayoutHistory.h"
#include "PaneRegistrations.h"
#include "ShortcutRouting.h"
#include "Splitters.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace commandkit
{
    class CommandRegistry;
}

namespace docking::ui
{
    class HostWindow;
    class GuideOverlay;
    struct GroupView;
    struct DragState;
    struct KeyboardMoveState;
    struct SwitcherState;
    struct PaneOpening;
    class WorkToken;

    // What DockManager::RetirePane did (hosting.md, "Retiring a dynamic pane").
    enum class PaneRetirement : uint8_t
    {
        Retired,     // the registration, its content, and every layout and history reference to it are gone
        Stale,       // the handle isn't the pane's registration and opening now: nothing changed
        Busy,        // a transition, drag, keyboard move, switcher, close question, or app callback is running
        Refused,     // DockOptions::mayTransition refused the Retire transition: nothing else changed
        Failed,      // preparing the change failed and it rolled back; reported
        Incomplete,  // the pane is gone, but putting the hosts back together failed; reported
    };

    struct PaneSpec
    {
        PaneId id;
        std::wstring title;
        std::wstring glyph;
        bool canClose = true;

        // Asked before the pane closes, by every way the user closes it: its tab's close button (or a
        // middle click), window.closePane and Ctrl+F4, the pane and group menus, a group's close
        // button, and a floating window's close button. Call answer(true) to let it close, or
        // answer(false) to keep it open (Cancel in a Save, Discard, or Cancel question), now or later,
        // on the UI thread. Until it answers, closing the pane again does nothing. A no changes nothing
        // and leaves no history line. Unset: it closes without asking. ClosePane and the other
        // operations below close without asking; the main window's close uses mainWindowMayClose.
        std::function<void(PaneId const& pane, std::function<void(bool)> answer)> mayClose;

        // Shown when the pointer rests on the pane's tab. Empty: no tooltip.
        std::wstring tooltip;

        // No tab row while this pane is alone in a docked group (a one-line command bar, say).
        // Its content can start a tab drag by calling OnTabPointerPressed, Moved, and Released;
        // Context requests not handled by a child, and Alt+Minus, open its pane menu. Screen
        // readers read the group as a pane with its title.
        bool headerless = false;

        // Optional owner of an explicitly associated set of panes. Moving this pane moves its
        // attached members; moving a member or page group alone detaches that selection. A
        // center drop into an attached group reattaches eligible members. Empty: ordinary pane.
        std::set<PaneId> moveUnitMembers;

        // Return true while the pane's content uses Esc itself (to cancel its own drag or close its
        // own search box, say). Esc then goes to the content instead of restoring a filled window.
        std::function<bool()> usesEscape;

        // Makes the pane's content. Called once; called again only if WinUI refuses to move the
        // content to another window, so keep the pane's state in your own objects too.
        std::function<winrt::Microsoft::UI::Xaml::UIElement()> create;

        // Where the pane goes when it opens with nowhere saved. Return false to let the manager
        // decide (a tab in the main window's first group).
        std::function<bool(Layout&, PaneId const&)> defaultPlace;

        // For closed panes, use defaultPlace instead of a saved hint when the pane opens by itself
        // (OpenPane, or OpenPaneBeside with no open target). A valid explicit target still decides
        // where it goes. The callback must place the pane; false refuses the opening, and since it may
        // already have changed the layout, DockManager discards that candidate. Open panes still
        // move normally. Unset: keep the ordinary saved-place behavior.
        bool preferDefaultPlace = false;

        // Puts the pane back somewhere when someone closes it, instead of leaving it closed: a page
        // torn off a settings window can go back beside its navigation, say. Called after every way
        // the user closes the pane that mayClose lists, in the same change as the close, so it's one
        // undo step. It gets a copy of the layout without the pane: open the pane in it and return
        // true, or return false to leave the pane closed. A false answer or an exception discards
        // the copy, so nothing it changed stays. Not called when the pane didn't close, or when the
        // app closes it (Layout::Close in ChangeLayout, RetirePane). Unset: closing closes.
        std::function<bool(Layout&, PaneId const&)> returnOnClose;

        // A bar (a toolbar, a transport): while it's alone in a docked group, it's as tall as its
        // content in a split above or below other panes, and as wide as its content in a split beside
        // them, and the others share the rest. A split made only of bars fits its content the same
        // way; along its own length (bars side by side in a row) they share it by weight. Use it
        // with a headerless pane whose content has a natural size.
        bool bar = false;

        // The size, in effective pixels, of a floating window for this pane that Float, Float group,
        // or tearing its tab off makes before the pane has ever floated. For a pane with
        // moveUnitMembers, it's the size of the window that holds its whole unit. 0 (either one):
        // the window starts at DockOptions::floatWidth and floatHeight, or for a move unit or a
        // tear-off, at the shape the pane had docked. Once the pane has floated, a new floating
        // window for it goes back where its last one was, at that size (Layout::lastFloating).
        int floatWidth = 0;
        int floatHeight = 0;

        // Instead of floatWidth and floatHeight, the size of the pane's own content, in effective
        // pixels, so its first floating window fits it: a toolbar's controls on one row, say. The
        // manager adds the gap around the pane, the title bar, and the window's frame. Called on the
        // UI thread when the pane floats and hasn't floated before. Return the size the content
        // wants, not the size it has now (a docked toolbar may be squeezed), or nothing to use the
        // sizes above. Don't change the layout or call the manager from it. A size that isn't a
        // positive number counts as nothing; so does an exception, which is logged.
        std::function<std::optional<winrt::Windows::Foundation::Size>()> floatContentSize;

        // When the pane gives no size above, its first floating window is as big as its docked group
        // (the title bar takes the tab row's place), never smaller than DockOptions::floatWidth and
        // floatHeight. Collapsed, or not shown: those sizes. Off: the existing sizes.
        bool floatAtDockedSize = false;

        // The least height the pane's content needs, in effective pixels, below its tab row: its
        // own rows and controls, never the docking library's tab row, which the manager adds once
        // for the group. Unset: the group needs what it does today (GroupMinHeight). Set: a docked
        // group in a split needs its tab row plus the largest of its tabs' heights, and never less
        // than it would unset. Height only; bars keep following their content.
        //
        // Called on the UI thread, for every tab of every docked group in a split, when the manager
        // builds a window and after ContentMinimumChanged; never from a resize. The pane may have no
        // content yet or not be shown, so return a value the pane keeps (a measured desired height,
        // not a current ActualHeight). Make it cheap, and don't create content, change the layout,
        // or call the manager: ContentMinimumChanged from here is ignored (the value being read is
        // current) and reported once for the pane. A value outside 0 to MaxContentMinimumHeight
        // (Splitters.h) or that isn't a number, or an exception, goes to DockOptions::reportError
        // (once, until the pane gives a usable value again) and the pane counts as unset.
        //
        // It's a minimum the splits keep while there's room, not a floor: in a window too small
        // for every pane's minimum, they all shrink together, and the content is cut off.
        std::function<double()> contentMinHeight;
    };

    // A window the manager doesn't draw, such as a window in another process. The app
    // tells the manager about them so they're in the switcher, can be pinned, and are placed by
    // layouts. They never dock.
    struct OutsideWindowInfo
    {
        std::wstring id;
        std::wstring name;
        std::wstring detail;
        HWND hwnd = nullptr;
        bool pinned = false;
        bool visible = false;
    };

    class IOutsideWindows
    {
    public:
        virtual ~IOutsideWindows() = default;
        virtual std::vector<OutsideWindowInfo> List() = 0;
        virtual void BringToFront(_In_ std::wstring const& id) = 0;
        virtual void SetPinned(_In_ std::wstring const& id, _In_ bool pinned) = 0;
        virtual void SetVisible(_In_ std::wstring const& id, _In_ bool visible) = 0;
        virtual std::optional<Placement> GetPlacement(_In_ std::wstring const& id) = 0;
        virtual void SetPlacement(_In_ std::wstring const& id, _In_ Placement const& placement) = 0;
    };

    struct DockOptions
    {
        std::wstring appName = L"App";

        // Optional borrowed main window, used only for the main host. Without a content host its
        // Content is replaced while docked and restored at teardown. With a content host, that
        // panel must be inside this window's existing Content; only our root is added/removed.
        // The app owns the window and restores its own title bar after destroying the manager.
        // Use mainWindowMayClose for the one save/cancel path, not a second Closing handler.
        winrt::Microsoft::UI::Xaml::Window mainWindow{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Panel mainContentHost{ nullptr };

        // Optional application-owned backgrounds and native backdrop, for every host. Called once
        // before its first appearance pass/show. The app supplies high-contrast fills too, and
        // unwinds its own partial attachment if it throws. Returned cleanup runs once before close
        // or disconnect, including constructor rollback. Neither callback may destroy the manager.
        // Unset: the library owns the backdrop as before.
        HostAppearanceAttacher attachHostAppearance;

        // Content for the main window's title bar, between the name and the pin button (the
        // app's menus, a layout picker). Interactive controls there still work. A MenuBar, given
        // alone or as a child of a panel given here, is fitted to the title bar's height and font.
        std::function<winrt::Microsoft::UI::Xaml::UIElement()> mainTitleContent;

        // Optional controls at the right of the main title bar, before the lock and pin buttons.
        // Uses the same lifetime and native hit testing as mainTitleContent.
        std::function<winrt::Microsoft::UI::Xaml::UIElement()> mainTitleTrailingContent;

        // Puts the main window's icon and name on a plate the color of a selected tab, with a
        // divider between it and the title content, so the name stands apart from the menus. The
        // menu side curves like the window's top-left corner, and is square when the window's
        // corners are. The rest of the title bar keeps its own background. The plate only draws:
        // dragging, double-clicking and the caption buttons work as before. It follows the title
        // bar's theme. Off by default.
        bool mainTitleNamePlate = false;

        // Content for a floating window's title bar, asked once when the window is made (a settings
        // window can put its search box and Undo and Redo there). Return null for none.
        std::function<winrt::Microsoft::UI::Xaml::UIElement(DockWindow const&)> floatingTitleContent;

        // Names for floating windows that hold exactly these panes and no others (two panes that work
        // together as tabs, say). Such a window that nobody has named shows the name alone as its
        // title, as a name someone gave it would, and menus and announcements call it "<name>
        // window". The name isn't saved with the layout: once a pane leaves the window or another
        // joins it, the window goes back to the usual name, the front tab of each group. The first
        // entry that matches wins.
        std::vector<PaneSetName> floatingWindowNames;

        // The app's command registry. The manager registers its own commands (F6, Ctrl+Tab,
        // Alt+Minus and so on) in it and sends every key press in its windows to it.
        commandkit::CommandRegistry* commands = nullptr;

        // Called for down/up with the originating host and all modifier flags, after active
        // docking modes and Escape ownership. Registry continues normal handling; Handled
        // consumes the event; FocusedControl leaves it unhandled without dispatching a command.
        // Unset preserves existing routing. This callback must not destroy the manager.
        ShortcutRouter routeShortcut;

        IOutsideWindows* outside = nullptr;

        // Called with a layout to bring back panes when the main window is empty, and for
        // Reset to default.
        std::function<Layout()> defaultLayout;

        // After any change the user makes to the arrangement (not after ApplyLayout).
        std::function<void()> layoutChanged;

        // After Reset window positions and sizes (ResetWindowPlacements), following layoutChanged, so the
        // app can forget window places it keeps itself, such as the main window's place from its last
        // run. Must not change the layout or destroy the manager.
        std::function<void()> windowPlacesReset;

        // The main window is closing; the app should save and exit. Must not destroy the manager.
        std::function<void()> mainWindowClosing;

        // Asked before the main window closes (its close button, Alt+F4, the taskbar). Return false to keep it open: the
        // app asks its own question (unsaved changes, say) and calls CloseMain when it may go. Unset: it always closes.
        std::function<bool()> mainWindowMayClose;

        // Optional transition hooks (DockTransition.h, hosting.md). mayTransition is asked,
        // synchronously and before anything changes, about every change that takes pane content out
        // of its host or moves it to another host: operations and commands, drags, tab and slide-out
        // changes, ApplyLayout, Undo, Redo, appearance rebuilds, Start, and the main window closing.
        // False refuses it: nothing changes and the operation returns false. Start's first build and
        // MainClose can't be refused. transitionFinished follows each approved transition once, after
        // the new hosts and content are in place (or RolledBack or Incomplete when that failed), and
        // before the operation focuses a pane or announces it. Neither may change the layout or
        // destroy the manager; a refusable transition started inside either is refused. Unset: no
        // transition is described and every change runs as before.
        DockTransitionAsk mayTransition;
        DockTransitionFinished transitionFinished;

        // Optional normal placement, used whenever the manager reads a host's place into the layout
        // (Snapshot, the end of a native move or resize, and a dragged window staying floating).
        // nullopt keeps the measured placement; return the app's remembered bounds while a
        // full-screen or other presenter owns the window's rectangle. Must not change the layout or
        // destroy the manager.
        std::function<std::optional<Placement>(WindowId window, Placement const& measured)> normalPlacement;

        // Floating windows on the main window's monitor hide when it's minimized; ones on other
        // monitors stay up.
        bool hideFloatingWithMain = true;

        // Lock pane dragging: tabs and group headers don't drag and floating
        // windows move without dock guides, so a stray drag can't rearrange anything. Splitters,
        // menus, and the keyboard still work. lockChanged lets the app save the choice.
        bool lockDragging = false;
        std::function<void(bool)> lockChanged;

        // Offer Acrylic among the backdrops people can pick (the SetBackdrop command and
        // FillAppearanceMenu). An appearance that names Acrylic shows it either way; this only
        // decides whether it's offered.
        bool offerAcrylic = false;

        // Problems the app should keep (a style or appearance WinUI wouldn't load, say), so it can
        // write them to its own log. The library carries on with defaults.
        std::function<void(std::wstring const&)> reportError;

        // The app's undo stack, for changes that aren't layout changes (the appearance.* commands):
        // called inside the command's run with how to take the change back and how to make it
        // again, and the step's name ("Density"). An app with an undo stack: undo.Record({ undo, redo })
        // and undo.Rename(name). Without it those commands work but can't be undone.
        std::function<void(std::wstring const& name, std::function<void()> undo, std::function<void()> redo)> recordUndo;

        // Size of a new floating window, in device-independent pixels.
        int floatWidth = 520;
        int floatHeight = 380;
        bool fillSingleFloatingTab = false;
    };

    class DockManager
    {
    public:
        explicit DockManager(_In_ DockOptions options);
        ~DockManager();

        DockManager(DockManager const&) = delete;
        DockManager& operator=(DockManager const&) = delete;

        // Registering an id again replaces its spec and keeps its content. Throws
        // winrt::hresult_illegal_state_change while the id is withdrawn (RetirePane), changing nothing.
        void RegisterPane(_In_ PaneSpec spec);
        PaneSpec const* Pane(_In_ PaneId const& id) const;
        std::vector<PaneSpec const*> Panes() const;

        // ---- retiring a dynamic pane (hosting.md)
        //
        // Registration: the pane's registration and opening now, a handle that means something only
        // to this manager; empty when the id isn't registered. The opening changes each time a layout
        // change opens the pane when it wasn't open.
        //
        // RetirePane takes that registration out for good once the app has finished with the pane's
        // content: the pane leaves the layout, the closed panes' places, and undo and redo (their
        // steps stay), the manager lets its content go, and PanesRegistered handlers run. No
        // layoutChanged and no announcement; the app saves what it keeps. The pane's mayClose isn't
        // asked. A placed pane's Retire transition goes through mayTransition and transitionFinished
        // like any rebuild, listing every other shown or attached pane but not the retired one.
        // Neither callback may destroy the manager.
        //
        // Busy, Refused, and Failed leave the registration withdrawn while the handle still names it:
        // the pane can't open, its id can't be registered again, and its content isn't given to a
        // host it isn't in already. A later RetirePane with the same handle finishes it. Busy calls
        // ready once (if given), later, when nothing that makes it Busy is left; another change can
        // start before the retry, so it can be Busy again. Never throws: errors go to the log and to
        // DockOptions::reportError. Failed comes only before the pane is gone; an error after that
        // gives Retired, or Incomplete when the hosts weren't built again.
        PaneRegistration Registration(_In_ PaneId const& pane) const;
        PaneRetirement RetirePane(_In_ PaneRegistration const& registration, _In_ std::function<void()> ready = {}) noexcept;

        // ---- letting the manager go (hosting.md, "Destroying the manager")
        //
        // Calls done once, later, from the UI thread's dispatcher (never from inside this call), when
        // the manager is in no call into the app and nothing that makes RetirePane Busy is left. done
        // may destroy the manager. RetirePane's ready callbacks that are waiting run first, one per
        // check as before; then the done callbacks, oldest first, one per check. Changes nothing in
        // the manager and makes no transition. Dropped without being called when the manager is
        // destroyed first or when the dispatcher stops first. Call it on the manager's UI thread.
        // Never throws: errors go to the log and to DockOptions::reportError, and done is dropped.
        void ReleaseWhenIdle(_In_ std::function<void()> done) noexcept;

        // ---- content minimums (PaneSpec::contentMinHeight)
        //
        // Call when a pane's contentMinHeight would give another value (its rows wrapped, its
        // density or text size changed). Queued: one reading waits however many calls come, and the
        // manager's idle check takes it once no rebuild or transition is running (the end of one
        // checks again; nothing is posted over and over while it runs). The reading reads every
        // docked group's content minimums and refits the splits whose minimums changed. Content,
        // layout, weights, undo history, and layoutChanged stay as they are; RetirePane's answers,
        // and ready and done callbacks' order, don't change. Safe from a SizeChanged handler; an
        // unchanged value lays nothing out again. Not from contentMinHeight (see there). A pane
        // that isn't registered (or was retired) is ignored, and one that isn't shown now is read
        // when it's shown. Dropped when the manager is destroyed first. Never throws. On the UI
        // thread, errors go to the log and to DockOptions::reportError, including a dispatcher that
        // won't take the reading (the splits keep their minimums until the next rebuild). Off the
        // UI thread the call is ignored and only logged: reportError isn't called there.
        void ContentMinimumChanged(_In_ PaneId const& pane) noexcept;

        // Makes the windows for `layout` and shows them. When the windows are there already and the
        // app refuses the transition, nothing changes.
        void Start(_In_ Layout layout);

        Layout const& Current() const { return m_layout; }

        // Reads every window's place on screen into the layout, so a saved layout has them
        // (DockOptions::normalPlacement can give a window's normal place instead).
        Layout Snapshot();

        // Resets to a layout: every window and pane goes where it says. Windows are fitted to
        // the monitors this PC has now; the result says which windows had to move. Empty, with
        // nothing changed, when the app refuses the transition.
        std::vector<std::wstring> ApplyLayout(_In_ Layout layout);

        winrt::Microsoft::UI::Xaml::Window MainWindow() const;
        HWND MainHwnd() const;

        // The main window's title in place of the app's name ("Harbor lights - Night drive"), and its name for Windows and
        // screen readers. Empty: the app's name again.
        void SetMainTitle(_In_ std::wstring const& title, _In_ std::wstring const& accessibleName);

        // Closes the main window, and the app, without asking mainWindowMayClose (a posted WM_CLOSE, so mainWindowClosing
        // runs as for any close). MainMayClose asks it (HostWindow).
        void CloseMain();
        bool MainMayClose();
        std::vector<MonitorInfo> Monitors() const;

        // ---- operations (each one can be undone, and is announced to screen readers)
        //
        // With DockOptions::mayTransition set, an operation, ActivatePane, ShowSlideOut, Undo, and
        // Redo also return false when the app refused the transition; nothing changed then.

        bool OpenPane(_In_ PaneId const& pane);

        // Opens a pane beside another pane, or moves it there when it's open already: Left, Right,
        // Top (Above), or Bottom (Below) of the target's group, or Center for a tab with it.
        // `share` (between 0 and 1) is the part of the target's space the pane gets; 0 means half.
        // When the target isn't open, the pane opens where OpenPane would put it; a target in a
        // collapsed group gets the pane as a tab there (Layout::OpenBeside). It runs window.dock
        // (window.openPane when the target isn't open) through the app's commands, so it's in the
        // command history; without commands it makes the change directly. Undoable either way.
        bool OpenPaneBeside(_In_ PaneId const& pane, _In_ PaneId const& target, _In_ Side side, _In_ double share = 0);
        bool ClosePane(_In_ PaneId const& pane);

        // Asks every pane in panes that has a PaneSpec::mayClose, in order, stopping at the first no;
        // then done(true) when all said yes, or done(false). Without panes: every open pane, the main
        // window's first. False (done never called) when one of them is being asked already. For the
        // app's mainWindowMayClose: return false, ask here, and call CloseMain when done says yes.
        bool AskPanesMayClose(_In_ std::vector<PaneId> const& panes, _In_ std::function<void(bool)> done);
        bool AskPanesMayClose(_In_ std::function<void(bool)> done);
        bool AskingToClose(_In_ PaneId const& pane) const { return m_closeAsker.Asking(pane); }
        bool CloseOtherTabs(_In_ PaneId const& pane);
        bool FloatPane(_In_ PaneId const& pane);
        bool FloatGroup(_In_ NodeId group);
        bool DockPane(_In_ PaneId const& pane, _In_ NodeId targetGroup, _In_ Side side);
        bool DockGroup(_In_ NodeId group, _In_ NodeId targetGroup, _In_ Side side);
        bool DockPaneToEdge(_In_ PaneId const& pane, _In_ WindowId window, _In_ Side side);
        bool DockGroupToEdge(_In_ NodeId group, _In_ WindowId window, _In_ Side side);
        bool MovePaneToNewWindow(_In_ PaneId const& pane);
        bool ToggleFill(_In_ PaneId const& pane);
        bool TogglePinned(_In_ WindowId window);
        bool DraggingLocked() const { return m_locked; }
        void SetDraggingLocked(_In_ bool locked);
        bool OffersAcrylic() const { return m_options.offerAcrylic; }
        bool ActivatePane(_In_ PaneId const& pane);
        bool MoveTab(_In_ PaneId const& pane, _In_ int delta);
        bool Undo();
        bool Redo();

        // Reset window positions and sizes (window.resetPlacements): a recovery for a window that's
        // off the screen or can't be reached. Forgets where every window was (Layout::ResetWindowPlaces)
        // and brings every window back now: out of minimized or maximized, the main window at its first
        // size in the middle of the primary monitor, and each floating window at the size its pane
        // recommends, else floatWidth by floatHeight, stepped down from the middle so their title bars
        // show. Undo and redo steps forget the old places too, so neither puts a window back where it
        // was lost. Panes stay docked, floating or closed. A window another presenter owns (full screen,
        // say) is left as it is. False while the layout is changing, a drag or a keyboard move is
        // running, or the main window is closing; nothing changes then.
        bool ResetWindowPlacements();

        // Several changes to the layout as one step: one rebuild of the windows, one undo step, and
        // one announcement. A settings window can swap an area's tabs this way; doing it a pane at a time rebuilt
        // every window for each pane (about 2 seconds for an area).
        bool ChangeLayout(_In_ std::function<bool(Layout&)> const& op, _In_ std::wstring const& announce, _In_ PaneId const& focusAfter = {}) { return Change(op, announce, focusAfter); }

        // Operations with every detail given, for commands and scripts (DockCommands.cpp).
        bool FloatPaneAt(_In_ PaneId const& pane, _In_ Placement const& placement);
        bool FloatGroupAt(_In_ NodeId group, _In_ Placement const& placement);
        bool DockWindowInto(_In_ WindowId window, _In_ NodeId targetGroup, _In_ Side side);
        bool DockWindowToEdge(_In_ WindowId window, _In_ WindowId target, _In_ Side side);
        bool SetSplit(_In_ PaneId const& first, _In_ PaneId const& second, _In_ double percent);
        bool SetFill(_In_ PaneId const& pane, _In_ bool on);
        bool SetPinned(_In_ WindowId window, _In_ bool on);
        bool CloseGroup(_In_ NodeId group);
        bool CloseFloatingWindow(_In_ WindowId window);
        bool RenameWindow(_In_ WindowId window, _In_ std::wstring const& name);
        winrt::fire_and_forget AskToRenameWindow(_In_ WindowId window);

        // Collapsing groups to a window's edge. A collapsed
        // group's tabs sit on a strip at that edge; choosing one slides its pane out over the
        // layout until you click elsewhere, press Esc, or move focus away. Slides out on a click
        // only, never when the pointer rests on a tab. No edge means the nearest.
        bool CollapseGroup(_In_ NodeId group, _In_ std::optional<Side> edge = std::nullopt);
        bool ExpandGroup(_In_ NodeId group);
        bool ShowSlideOut(_In_ PaneId const& pane);
        void HideSlideOut(_In_ bool restoreFocus);
        PaneId SlidOutPane() const { return m_slidOut; }
        bool SetSlideOutSize(_In_ NodeId group, _In_ double dips);

        // One line in the command history for a mouse gesture that just finished, as the
        // command that does the same thing (every mouse action is also a command).
        // Arguments are text, the way the command line writes them.
        void ReportGesture(_In_ wchar_t const* commandId, _In_ std::vector<std::pair<std::wstring, std::wstring>> const& args);
        std::wstring PaneArg(_In_ PaneId const& pane) const;
        std::wstring WindowArg(_In_ WindowId window) const;

        // ---- focus and keyboard

        // fromKeyboard false: focus in pointer state, which shows no focus rectangle until the user
        // uses the keyboard (at start, say).
        void FocusPane(_In_ PaneId const& pane, _In_ bool fromKeyboard = true);
        PaneId FocusedPane() const { return m_focusedPane; }
        WindowId FocusedWindow() const;

        // The window whose key press the command registry is handling (the innermost one if key
        // handling nests), or NoWindow outside that call. Read it synchronously; see hosting.md.
        WindowId KeyWindow() const noexcept { return m_keyWindow; }
        void FocusNextGroup(_In_ bool backwards);
        void NextTab(_In_ bool backwards);
        void ShowSwitcher(_In_ bool backwards);
        // With the element that was clicked and a point in it (a right-click), the menu opens at that
        // point; otherwise (the keyboard, a menu button) it opens at the pane's tab, menu button, or
        // headerless pane.
        void ShowPaneMenu(_In_ PaneId const& pane, _In_ bool wholeGroup, _In_opt_ winrt::Microsoft::UI::Xaml::UIElement const& clicked = nullptr,
            _In_ std::optional<winrt::Windows::Foundation::Point> const& at = std::nullopt);
        void StartKeyboardMove(_In_ PaneId const& pane, _In_ bool wholeGroup);

        // Says something to screen readers, from the focused window.
        void Announce(_In_ std::wstring const& text);

        // Names used in menus and announcements.
        std::wstring WindowName(_In_ WindowId window) const;
        std::wstring GroupName(_In_ NodeId group) const;
        std::wstring PaneTitle(_In_ PaneId const& pane) const;

        // A pane's new title or tooltip, shown at once wherever it appears (its tab, its group's
        // header and names, a floating window's title, the switcher, a collapsed strip, what screen
        // readers hear), with no rebuild. Layouts keep pane ids, so nothing saved changes; history
        // lines name the pane by its new title from now on. PaneTitleChanged handlers (and
        // PanesRegistered ones) run after a title change, so menus that list panes can update.
        bool SetPaneTitle(_In_ PaneId const& pane, _In_ std::wstring const& title);
        bool SetPaneTooltip(_In_ PaneId const& pane, _In_ std::wstring const& tooltip);
        winrt::event_token PaneTitleChanged(_In_ std::function<void(PaneId const&)> handler);
        void PaneTitleChanged(_In_ winrt::event_token token);

        // ---- for the library's own controls

        // The pane's opening now, for a step queued to run later (PaneOpening::Unchanged).
        PaneOpening OpeningOf(_In_ PaneId const& pane) const;
        HostWindow* Host(_In_ WindowId window) const;
        HostWindow* HostForHwnd(_In_ HWND hwnd) const;
        void OnTabPointerPressed(_In_ PaneId const& pane, _In_ winrt::Microsoft::UI::Xaml::UIElement const& tab, _In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnTabPointerMoved(_In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnTabPointerReleased(_In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnEdgeTabPointerPressed(_In_ PaneId const& pane, _In_ winrt::Microsoft::UI::Xaml::UIElement const& tab, _In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnEdgeTabPointerReleased(_In_ PaneId const& pane);
        void OnHeaderPointerPressed(_In_ NodeId group, _In_ winrt::Microsoft::UI::Xaml::UIElement const& header, _In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnSplitterDrag(_In_ NodeId split, _In_ size_t index, _In_ double deltaDips, _In_ double splitSizeDips, _In_ bool starting);
        void OnSplitterReleased(_In_ NodeId split, _In_ size_t index);
        bool OnSplitterKey(_In_ NodeId split, _In_ size_t index, _In_ double deltaFraction);
        void OnGroupFocused(_In_ NodeId group);
        void OnWindowMoveSizeStart(_In_ WindowId window);
        void OnWindowMoving(_In_ WindowId window);
        void OnWindowMoveSizeEnd(_In_ WindowId window);
        void OnWindowClosing(_In_ WindowId window);
        void OnWindowMinimizedChanged(_In_ WindowId window, _In_ bool minimized);
        bool OnPreviewKey(_In_ WindowId window, _In_ winrt::Windows::System::VirtualKey key, _In_ bool down);
        void OnSlideOutResized(_In_ NodeId group, _In_ double dips, _In_ bool fromPointer);
        void OnDockAreaPressed();
        void NotePressInSlideOut() { m_pressInSlide = true; }

        // True once after an Alt shortcut was handled: the window then drops the WM_SYSCHAR that
        // follows, which Windows would otherwise answer with the error sound (no menu has that key).
        bool TakeSysCharSwallow() { bool v = m_swallowSysChar; m_swallowSysChar = false; return v; }

        // ---- appearance (DockAppearance.cpp)

        // Applies at once to every window and pane: the appearance dictionary in the app's
        // resources (AppearanceKeys.h and WinUI's own keys), title bars, tabs, corners, the gap and
        // its backdrop, and each pane's overrides. Then raises AppearanceChanged.
        void SetAppearance(_In_ Appearance appearance);
        Appearance const& GetAppearance() const { return m_appearance; }

        // One pane's overrides (an empty look removes them); re-resolves that pane alone.
        void SetPaneLook(_In_ PaneId const& pane, _In_ PaneLook const& look);

        // Every registered pane's id and title, for a settings table, and a call when more register
        // or a title changes (SetPaneTitle).
        std::vector<std::pair<PaneId, std::wstring>> RegisteredPanes() const;
        winrt::event_token PanesRegistered(_In_ std::function<void()> handler);
        void PanesRegistered(_In_ winrt::event_token token);

        // The handler gets the appearance as shown (ShownAppearance), also when only the posture changed.
        winrt::event_token AppearanceChanged(_In_ std::function<void(Appearance const&)> handler);
        void AppearanceChanged(_In_ winrt::event_token token);

        // The window chrome's sizes at the density shown, and one pane's resolved look as shown.
        DensitySizes const& Sizes() const { return m_sizes; }
        ResolvedPane PaneLookFor(_In_ PaneId const& pane) const { return m_shown.ResolvePane(pane); }

        // Tablet posture (DockManagerPosture.cpp): GetAppearance is the user's own settings, what
        // is saved; ShownAppearance is what's on screen, Touch while the PC is in tablet posture
        // and Appearance::touchInTabletPosture is on. Windows announce posture changes with
        // WM_SETTINGCHANGE; DOCKING_FORCE_TABLET=1 or 0 overrides the detection for testing.
        Appearance const& ShownAppearance() const { return m_shown; }
        bool InTabletPosture() const { return m_tabletPosture; }
        void OnSettingChange(_In_ std::wstring_view area);
        void RecheckPosture();

        // A change from the appearance.* commands (DockAppearanceCommands.cpp): applied through the
        // applier when one is set (AppearanceFile sets one, so the change is also saved), otherwise
        // with SetAppearance, and recorded with DockOptions::recordUndo so Undo puts the appearance
        // before it back. False when it changes nothing.
        bool ChangeAppearance(_In_ Appearance after, _In_ std::wstring const& undoName);
        void SetAppearanceApplier(_In_ std::function<void(Appearance const&)> apply) { m_applyAppearance = std::move(apply); }

        // Touch and pen (DockManagerTouch.cpp): while the last input in any window was a finger or
        // a pen, splitters are at least 16 epx wide to the pointer; a mouse moving puts them back.
        bool TouchInput() const { return m_touchInput; }
        void NoteInputDevice(_In_ winrt::Microsoft::UI::Input::PointerDeviceType device);
        void TrackSplitter(_In_ winrt::Microsoft::UI::Xaml::UIElement const& splitter, _In_ std::function<void(bool touch)> apply);

    private:
        bool m_touchInput = false;
        std::vector<std::pair<winrt::weak_ref<winrt::Microsoft::UI::Xaml::UIElement>, std::function<void(bool)>>> m_splitterHits;
    private:
        Appearance m_appearance;
        Appearance m_shown;
        bool m_tabletPosture = false;
        bool m_postureChecked = false;
        bool DetectTabletPosture() const;
        void UpdateShownAppearance();
        std::function<void(Appearance const&)> m_applyAppearance;
        void ApplyAppearanceChange(_In_ Appearance const& appearance);
        void RegisterAppearanceCommands();
        DensitySizes m_sizes = SizesFor(Density::Compact);
        std::map<int64_t, std::function<void(Appearance const&)>> m_appearanceHandlers;
        std::map<int64_t, std::function<void()>> m_registeredHandlers;
        int64_t m_nextToken = 1;
        void ApplyPaneLook(_In_ PaneId const& pane, _In_ winrt::Microsoft::UI::Xaml::UIElement const& root);
        void ApplyAppearanceToWindows();
        void RefreshThemeResources();

        // Pane looks naming no registered pane (a typo, or an id with a prefix the app doesn't use)
        // go to the app's error log once each.
        std::set<std::wstring> m_reportedPaneKeys;
        void ReportUnmatchedPanes();

    public:
        // Wraps a pane's content in the root the library owns (DockAppearance.cpp), which carries the
        // pane's own font and resources.
        winrt::Microsoft::UI::Xaml::UIElement WrapPaneContent(_In_ PaneId const& pane, _In_ winrt::Microsoft::UI::Xaml::UIElement const& content);

    private:
        DockOptions m_options;
        ShortcutRouting m_shortcutRouting;
        Layout m_layout;
        std::wstring m_mainTitle;
        std::wstring m_mainSpoken;
        bool m_closeMain = false;
        LayoutHistory m_history;
        std::map<PaneId, PaneSpec> m_panes;
        std::vector<PaneId> m_paneOrder;
        std::map<PaneId, winrt::Microsoft::UI::Xaml::UIElement> m_content;

        // Retiring panes (DockManagerRetire.cpp). m_alive goes false first when the manager is
        // destroyed, for queued steps. m_inFlight: the openings the commit running now makes.
        PaneRegistrations m_registrations;
        std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
        StagedOpenings m_inFlight;
        size_t m_pendingWork = 0;
        std::vector<std::pair<PaneId, std::function<void()>>> m_readyWaiters;
        bool m_idleCheckPosted = false;
        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_queue{ nullptr };

        // Held while the manager is in an app callback, a drag, a keyboard move, the switcher, or a
        // close question, and by their queued steps: RetirePane is Busy until the last one goes.
        std::shared_ptr<WorkToken> HoldWork();
        bool RetirementBusy() const;

        // Counts the manager's calls into the app: callbacks, handlers, pane factories, commands.
        // Separate from HoldWork so RetirePane's Busy answers don't change; ReleaseWhenIdle waits for
        // both. Held to the end of the frame where the manager goes on using itself after the call.
        class AppCall
        {
        public:
            AppCall(_In_ DockManager* manager, _In_ std::weak_ptr<bool> alive) noexcept;
            ~AppCall();
            AppCall(AppCall const&) = delete;
            AppCall& operator=(AppCall const&) = delete;

        private:
            DockManager* m_manager;
            std::weak_ptr<bool> m_alive;
        };

        [[nodiscard]] AppCall CallingApp() noexcept { return AppCall{ this, m_alive }; }

        template <typename F, typename... Args>
        decltype(auto) CallApp(_In_ F const& call, _In_ Args&&... args)
        {
            auto calling = CallingApp();
            return call(std::forward<Args>(args)...);
        }

        size_t m_appCalls = 0;
        std::vector<std::function<void()>> m_releaseWaiters;

        // Posts one check: content-minimum problems for reportError once nothing is busy, else a
        // waiting content-minimum reading once nothing is rebuilding, else the first ready callback
        // whose retirement isn't Busy now, or when none is waiting, the first done callback once the
        // manager is idle.
        void NoteMaybeIdle() noexcept;
        void CallWaiter();
        void CallReadyWaiter();
        void CallReleaseWaiter();

        // Throw only before the pane is forgotten; from then on errors are reported, not thrown.
        PaneRetirement RetireUnplaced(_In_ PaneRegistration const& registration);
        PaneRetirement RetirePlaced(_In_ PaneRegistration const& registration);
        void ForgetPane(_In_ PaneId const& pane) noexcept;
        void NotePanesChanged() noexcept;
        void ReportError(_In_ std::wstring const& text) noexcept;

        using HostWindows = std::map<WindowId, std::unique_ptr<HostWindow>>;
        HostWindows m_hosts;
        std::unique_ptr<GuideOverlay> m_overlay;
        std::unique_ptr<DragState> m_drag;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_dragTimer{ nullptr };
        std::unique_ptr<KeyboardMoveState> m_keyMove;
        std::unique_ptr<SwitcherState> m_switcher;
        PaneId m_focusedPane;
        std::vector<PaneId> m_recentPanes;
        bool m_syncing = false;
        bool m_started = false;
        bool m_locked = false;
        bool m_swallowSysChar = false;

        // Asking panes whether they may close (DockManagerClose.cpp), and the title refresh (DockManagerTitle.cpp).
        CloseAsker m_closeAsker;
        std::map<int64_t, std::function<void(PaneId const&)>> m_titleHandlers;
        void RefreshPaneTitle(_In_ PaneId const& pane);
        void ShowWindowTitle(_In_ DockWindow const& w);
        std::vector<std::pair<PaneId, CloseQuestion>> CloseQuestions(_In_ std::vector<PaneId> const& panes) const;

    public:
        // Asks the panes (AskPanesMayClose), then runs close if they all said yes. The library's
        // own close buttons use it; a second press while asking does nothing.
        void CloseAfterAsking(_In_ std::vector<PaneId> const& panes, _In_ std::function<void()> close);

    private:
        // The collapsed pane slid out now (empty when none), where focus goes back to when it
        // slides away, and whether the pointer press now going up the tree started inside it.
        PaneId m_slidOut;
        PaneId m_slideReturn;
        bool m_pressInSlide = false;

        // Applies a change made by `op` as one undoable step, then updates the windows. False when
        // `op` changed nothing or the app refused the transition. hideSlide: the slid-out pane
        // slides away with it.
        bool Change(_In_ std::function<bool(Layout&)> const& op, _In_ std::wstring const& announce, _In_ PaneId const& focusAfter = {}, _In_ bool hideSlide = false);

        // A close the user asked for: Change(close, closed, focusAfter), then in that same change each
        // pane of `closing` that closed is offered to its PaneSpec::returnOnClose. When one goes back,
        // the announcement says where it went.
        bool CloseChange(_In_ std::vector<PaneId> const& closing, _In_ std::function<bool(Layout&)> const& close, _In_ std::wstring const& closed, _In_ PaneId const& focusAfter = {});
        // OpenPaneBeside's change itself, which window.dock makes.
        bool OpenBesideNow(_In_ PaneId const& pane, _In_ PaneId const& target, _In_ Side side, _In_ double share);

        // Commits a whole layout and rebuilds the hosts through the transition hooks. False when the
        // app refused; throws when called while a commit or a transition hook runs.
        bool CommitLayout(_In_ Layout layout, _In_ LayoutHistory history, _In_ bool placeExisting, _In_ DockTransitionKind kind, _In_ bool hideSlide = false);

        // A change to m_layout or m_slidOut made by `commit`, then a rebuild. With hooks set,
        // `proposed` gives the layout and slid-out pane after (empty: m_layout and the slid-out
        // pane if it stays collapsed), and false means refused or another change is running.
        bool SyncChange(_In_ DockTransitionKind kind, _In_ std::function<std::pair<Layout, PaneId>()> const& proposed, _In_ std::function<void()> const& commit);
        void Sync(_In_ bool placeExisting = false);
        void PrepareMoveUnits(_Inout_ Layout& layout) const;
        Rect MovingBounds(_In_ std::vector<PaneId> const& selection) const;

        // What a new floating window for pane can start from: where the pane last floated, and the
        // size its PaneSpec recommends (FloatPlacement): its content's size, its floatWidth and
        // floatHeight, or its docked size. May call the pane's floatContentSize.
        FloatSources FloatSourcesFor(_In_ PaneId const& pane);

        // The size pane's PaneSpec recommends for a floating window, in effective pixels
        // (RecommendedFloatSize), or 0 by 0. allowDocked false leaves out floatAtDockedSize. May call
        // the pane's floatContentSize.
        std::pair<int32_t, int32_t> RecommendedSizeFor(_In_ PaneId const& pane, _In_ bool allowDocked);

        // The main window's size, in effective pixels, the first time it opens and after Reset window
        // positions and sizes.
        static constexpr int32_t MainWindowWidth = 1440;
        static constexpr int32_t MainWindowHeight = 900;
        HostWindows PrepareWindows();
        void SyncWindows(_In_ HostWindows added, _In_ bool placeExisting);
        void Build(_Inout_ HostWindow& host);

        // Transition hooks (DockTransition.h).
        DockTransitionGate m_transitions;
        bool Hooked() const noexcept { return m_options.mayTransition || m_options.transitionFinished; }
        void DescribeHosts(_Inout_ DockTransition& transition, _In_ bool placeExisting) const;

        // A host's placement as the layout keeps it: the app's normal placement when it gives one.
        Placement NormalPlacement(_In_ WindowId window, _In_ HostWindow const& host);

        // FitSplit again for one split, or every split, without a rebuild (DockManagerBars.cpp).
        void RefitSplit(_In_ NodeId split);
        void RefitAllSplits();

        // The least room a node needs along a direction (NodeMinimum), with each docked group's
        // from its density and its panes' content minimums. Build and the content-minimum
        // refit both use it, so a split's minimums are the same whichever set them.
        double MinAlong(_In_ Node const& node, _In_ bool vertical);
        double GroupMinAlong(_In_ Node const& group, _In_ bool vertical);
        std::vector<double> SplitMinimums(_In_ Node const& split);
        std::optional<double> ContentMinimum(_In_ PaneId const& pane);
        std::set<PaneId> m_badContentMinimums;

        // The reading ContentMinimumChanged asks for, taken by the idle check (CallWaiter) once
        // nothing is rebuilding. Panes that called ContentMinimumChanged from their own
        // contentMinHeight: reported after that reading, once each.
        ContentRefitRequest m_contentRefit;
        std::set<PaneId> m_contentReentriesReported;

        // What reading content minimums found wrong, kept for DockOptions::reportError until the
        // idle check finds nothing busy: while the minimums are read, the manager holds its
        // layout's nodes, and reportError may change the layout or run a nested message loop.
        // Traced when found; dropped with the manager.
        std::vector<std::wstring> m_contentProblems;
        void KeepContentProblem(_In_ std::wstring text) noexcept;
        void ReportContentProblems();
        void RefitContentMinimums();
        winrt::Microsoft::UI::Xaml::UIElement ContentFor(_In_ PaneId const& pane);
        void DetachAllContent() noexcept;
        Placement NewFloatPlacement(_In_ POINT cursor, _In_ int width, _In_ int height, _In_ POINT grabOffset) const;
        void RegisterCommands();

        // Runs a command through the app's registry (so it's in the history), or allback when
        // there's no registry.
        void RunCommand(_In_ wchar_t const* commandId, _In_ std::vector<std::pair<std::wstring, std::wstring>> const& args, _In_ std::function<void()> const& fallback, _In_ bool fromKeyboard = false);
        void NotePaneUsed(_In_ PaneId const& pane);
        void RefreshFocusLook();

        // Drag (DockManagerDrag.cpp)
        void BeginTearOff(_In_ bool wholeGroup);
        void UpdateDragTargets(_In_ POINT cursor);
        void EndDrag(_In_ WindowId window, _In_ std::optional<bool> canceled = std::nullopt);
        // A dragged window staying where it is: records its placement and, for a tear-off, reports it.
        void KeepFloating(_In_ WindowId window, _In_ bool tornOff, _In_ bool wholeGroup, _In_ PaneId const& pane);
        void DragTick();
        void MeasureDragTargets(_In_ WindowId window);
        void CancelDrag();

        // Ends a press, or a reorder, that hasn't torn anything off: its insert marks go, its
        // capture is released, and its work token is let go.
        void EndPress();

        // Keyboard move and switcher (DockManagerKeys.cpp)
        void UpdateKeyboardMove();
        void FinishKeyboardMove(_In_ bool commit);
        void UpdateSwitcher();
        void FinishSwitcher(_In_ bool commit);

        // Esc leaves Fill window (DockManagerEscape.cpp). m_keyWindow is the window whose key press
        // the registry is handling now, or NoWindow.
        static constexpr wchar_t FillScope[] = L"window:filled";
        bool AutoFillSingleTab(_In_ DockWindow const& window) const;
        PaneId const& FilledPane(_In_ DockWindow const& window) const;
        WindowId m_keyWindow = NoWindow;
        EscapeState EscapeStateFor(_In_ WindowId window);
        void RegisterEscapeCommand();
        void LeaveFillFromKey();

        friend struct GroupView;
    };
}
