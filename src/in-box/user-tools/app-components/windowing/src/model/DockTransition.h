// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Transitions: every change that takes pane content out of its host or moves it to another host
// (a layout change, a drag, a tab or slide-out change, a rebuild, the main window closing). An app
// can look at each one before anything changes, refuse it, and hear how it ended. Plain C++, so
// the description and the order of ask, work, and finish are testable without WinUI.

#pragma once

#include "DockLayout.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace docking
{
    enum class DockTransitionKind : uint8_t
    {
        Start,      // DockManager::Start
        Change,     // an operation or command (ClosePane, FloatPane, ChangeLayout, CollapseGroup, ...)
        Drag,       // a pointer tear-off, its cancellation, or a dragged window docking where it was dropped
        SlideOut,   // a collapsed pane sliding out or away
        Activate,   // another tab becoming a docked group's visible pane
        Apply,      // DockManager::ApplyLayout
        Undo,
        Redo,
        Rebuild,    // an appearance or pane-look change rebuilding every host
        MainClose,  // the main window closing: every host goes
        Retire,     // DockManager::RetirePane taking a placed pane out for good
    };

    struct PaneTransition
    {
        PaneId pane;
        WindowId from = NoWindow;   // its window before; NoWindow when it wasn't placed
        WindowId to = NoWindow;     // its window after; NoWindow when it closes
        bool shownBefore = false;   // its content is in a host now
        bool shownAfter = false;    // its content will be in a host after

        // Hosts are kept while their window is in the layout, so the same window means the same
        // native window.
        bool HostChanges() const noexcept { return from != to; }
        bool Leaves() const noexcept { return shownBefore && (!shownAfter || from != to); }
    };

    struct DockTransition
    {
        DockTransitionKind kind = DockTransitionKind::Change;

        // False for Start's first build and for MainClose: the answer is ignored.
        bool canRefuse = true;

        // True: every shown pane's content is taken out and put back, also when it stays in the same
        // host. False only for Activate, which takes out one group's visible pane.
        bool rebuild = true;

        Layout before;
        Layout after;
        PaneId slidOutBefore;
        PaneId slidOutAfter;

        // Retire: the pane being taken out for good. The app has already retired its content, so
        // it isn't in panes; every other pane is described as usual.
        PaneId retired;

        // Panes shown before or after, or changing window. With rebuild false, only panes whose
        // content goes in or out.
        std::vector<PaneTransition> panes;

        std::vector<WindowId> hostsAdded;
        std::vector<WindowId> hostsRemoved;

        // Kept hosts moved to their saved placement (ApplyLayout, Undo).
        std::vector<WindowId> hostsPlaced;

        PaneTransition const* Find(_In_ PaneId const& pane) const noexcept;
    };

    enum class DockTransitionOutcome : uint8_t
    {
        Completed,   // the new layout, hosts, and content are in place
        RolledBack,  // preparing a new host failed: layout, history, and content are as before
        Incomplete,  // putting hosts or content in place failed after the layout was committed
    };

    using DockTransitionAsk = std::function<bool(DockTransition const&)>;
    using DockTransitionFinished = std::function<void(DockTransition const&, DockTransitionOutcome)>;

    // Whether `pane`'s content shows in `layout` while `slidOut` is slid out, as the view builds it:
    // each docked group's active pane (only the filled pane's group in a window with a filled pane),
    // and a collapsed group's active pane only while a pane of that group is slid out.
    bool IsPaneShown(_In_ Layout const& layout, _In_ PaneId const& slidOut, _In_ PaneId const& pane);

    // The slid-out pane after a change to `after`: it stays slid out while it's still collapsed.
    PaneId SlidOutAfter(_In_ Layout const& after, _In_ PaneId const& slidOut);

    // Fills panes and hosts from the kind, layouts, and slid-out panes already in `transition`.
    // `hosts` are the windows that have hosts now; `attached` says whether a pane's content is in a
    // host now (empty: worked out from `before`). placeExisting: kept hosts with a saved placement
    // move to it. MainClose removes every host and every pane.
    void DescribeDockTransition(_Inout_ DockTransition& transition, _In_ std::vector<WindowId> const& hosts, _In_ std::function<bool(PaneId const&)> const& attached, _In_ bool placeExisting);

    // Runs transitions through an app's hooks: ask, then prepare and apply, then finish.
    class DockTransitionGate
    {
    public:
        // True from the ask until the finish returns.
        bool Running() const noexcept { return m_running; }

        // Called inside a catch block when a finish callback throws while another error is already
        // on its way out (that error wins), so the caller can log it.
        void OnSuppressedError(_In_ std::function<void()> report) { m_suppressed = std::move(report); }

        // No hooks: prepare and apply run as they are, and describe isn't called. Otherwise a
        // refusal, or a refusable transition while another runs, returns false with nothing run. A
        // transition that can't be refused runs without hooks while another runs. prepare failing
        // finishes RolledBack and apply failing finishes Incomplete, and the error propagates;
        // otherwise it finishes Completed.
        bool Run(_In_ DockTransitionAsk const& ask, _In_ DockTransitionFinished const& finished,
            _In_ std::function<DockTransition()> const& describe, _In_ std::function<void()> const& prepare,
            _In_ std::function<void()> const& apply, _In_ bool canRefuse = true);

    private:
        bool m_running = false;
        std::function<void()> m_suppressed;
    };
}
