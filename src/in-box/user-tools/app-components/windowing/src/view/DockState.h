// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// State for the manager's interactive modes: a drag, a keyboard move, and the switcher.
// Internal to the view library.

#pragma once

#include "DockControls.h"
#include "Geometry.h"

namespace docking::ui
{
    class DockManager;

    // Work the manager hasn't finished: an app callback it's in, a drag, a keyboard move, the
    // switcher, a close that's asking, or a queued step of one of them. RetirePane is Busy while
    // any is held (DockManager::HoldWork); letting the last one go lets the ready callbacks run.
    class WorkToken
    {
    public:
        explicit WorkToken(_In_ std::function<void()> release) : m_release(std::move(release))
        {
        }

        ~WorkToken()
        {
            Release();
        }

        WorkToken(WorkToken const&) = delete;
        WorkToken& operator=(WorkToken const&) = delete;

        void Release() noexcept
        {
            try
            {
                if (auto release = std::exchange(m_release, nullptr))
                {
                    release();
                }
            }
            CATCH_LOG();
        }

    private:
        std::function<void()> m_release;
    };

    // A pane's opening when a queued step was made (DockManager::OpeningOf), so the step acts only
    // on that opening of that pane: not after the pane was retired (even if its id was registered
    // again), or closed and opened again, and not after the manager is gone. The opening and the
    // id's lineage (PaneRegistrations::Lineage) are compared, so a pane no layout commit has placed
    // since it registered (opening 0) is still told apart from a later registration of its id. A
    // legacy RegisterPane spec update of a live pane keeps both, so it doesn't stop the step.
    struct PaneOpening
    {
        std::weak_ptr<bool> alive;
        DockManager const* manager = nullptr;
        PaneId pane;
        uint64_t opening = 0;
        uint64_t lineage = 0; // 0: the id wasn't registered

        bool Unchanged() const;
    };

    // A window the pointer could drop on, measured once when a drag starts.
    struct DragTarget
    {
        WindowId window = NoWindow;
        HWND hwnd = nullptr;
        Rect windowRect;
        Rect dockArea;
        std::vector<std::pair<NodeId, Rect>> groups;
        double scale = 1.0;
        bool empty = false;
    };

    struct DragState
    {
        enum class Phase
        {
            Pressed,
            Reordering,
            Moving,
        };

        Phase phase = Phase::Pressed;
        PaneId pane;
        PaneOpening opening; // the pane's opening at the press: every later step checks it
        NodeId group = NoNode;
        bool wholeGroup = false;
        bool edge = false;
        bool captured = false; // only a captured press reorders or tears off
        POINT start{};
        double scale = 1.0;
        xaml::UIElement source{ nullptr };
        Rect headerRect;
        std::vector<Rect> tabRects;
        std::vector<PaneId> panes; // the group's tabs at a tab press: a reorder needs them unchanged
        int insertIndex = -1;

        WindowId window = NoWindow;
        bool tornOff = false;

        // A torn-off window the manager moves itself (DragTick), and where the pointer holds it.
        bool polled = false;
        bool escapePressed = false; // Esc came as a key event; a quick tap can fall between two polls
        POINT grab{};
        std::optional<Rect> putBack; // a floating window it moves whole: where it was, for Esc
        int ticks = 0;
        std::vector<DragTarget> targets;
        std::optional<Guide> hot;
        WindowId hotWindow = NoWindow;
        NodeId hotGroup = NoNode;

        // Held from a captured press until its release or lost capture, and from a tear-off or a
        // window move until the window is dropped. An uncaptured press holds none: it can activate
        // its tab (and an edge tab's click can slide its pane out), but it doesn't drag.
        std::shared_ptr<WorkToken> busy;
    };

    // One place a keyboard move can go: a group (any side or as a tab), or a window's edges.
    struct MoveTarget
    {
        WindowId window = NoWindow;
        NodeId group = NoNode;
    };

    struct KeyboardMoveState
    {
        PaneId pane;
        NodeId group = NoNode;
        bool wholeGroup = false;
        WindowId sourceWindow = NoWindow;
        std::vector<MoveTarget> targets;
        size_t index = 0;
        Side side = Side::Bottom;
        controls::Border banner{ nullptr };
        controls::TextBlock bannerMain{ nullptr };
        std::shared_ptr<WorkToken> busy;
    };

    struct SwitcherItem
    {
        int column = 0;
        bool heading = false;
        std::wstring text;
        std::wstring detail;
        PaneId pane;
        WindowId window = NoWindow;
        std::wstring outside;
        controls::Border border{ nullptr };
        controls::TextBlock label{ nullptr };
    };

    struct SwitcherState
    {
        WindowId window = NoWindow;
        std::vector<SwitcherItem> items;
        int index = -1;
        controls::Border panel{ nullptr };
        controls::TextBlock footer{ nullptr };
        std::shared_ptr<WorkToken> busy;
    };
}
