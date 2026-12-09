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
        NodeId group = NoNode;
        bool wholeGroup = false;
        bool edge = false;
        POINT start{};
        double scale = 1.0;
        xaml::UIElement source{ nullptr };
        Rect headerRect;
        std::vector<Rect> tabRects;
        int insertIndex = -1;

        WindowId window = NoWindow;
        bool tornOff = false;

        // A torn-off window the manager moves itself (DragTick), and where the pointer holds it.
        bool polled = false;
        bool escapePressed = false; // Esc came as a key event; a quick tap can fall between two polls
        POINT grab{};
        int ticks = 0;
        std::vector<DragTarget> targets;
        std::optional<Guide> hot;
        WindowId hotWindow = NoWindow;
        NodeId hotGroup = NoNode;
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
    };
}
