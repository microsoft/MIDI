// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Geometry for drags and monitors: where the dock guides go, which guide the pointer is on,
// the preview of a drop, and fitting a saved window onto the monitors a PC has now.
//
// All rectangles are physical pixels in virtual-screen coordinates. `scale` is the monitor's
// scale (1.0 at 96 DPI, 1.5 at 144 DPI), so guides are the same size to the eye everywhere.

#pragma once

#include "DockLayout.h"

#include <optional>
#include <string>
#include <vector>

namespace docking
{
    struct MonitorInfo
    {
        std::wstring name;
        Rect rect;
        Rect work;
        uint32_t dpi = 96;
        bool primary = false;
    };

    enum class GuideKind : uint8_t
    {
        Group,
        Edge,
    };

    struct Guide
    {
        GuideKind kind = GuideKind::Group;
        Side side = Side::Center;
        Rect rect;
    };

    // Sizes in device-independent pixels.
    constexpr int GuideButtonSize = 36;
    constexpr int GuideButtonSpacing = 40;
    constexpr int EdgeGuideInset = 26;

    // The five guides of the diamond in the middle of a group: center, left, top, right, bottom.
    std::vector<Guide> GroupGuides(_In_ Rect group, _In_ double scale);

    // The four guides near the edges of a window's dock area.
    std::vector<Guide> EdgeGuides(_In_ Rect dockArea, _In_ double scale);

    // The square the diamond is drawn in.
    Rect DiamondBounds(_In_ Rect group, _In_ double scale);

    std::optional<Guide> HitGuide(_In_ std::vector<Guide> const& guides, _In_ int32_t x, _In_ int32_t y);

    // Where a drop would land: half of a group for its sides, a quarter of the window for an
    // edge, and the whole group for Center.
    Rect PreviewRect(_In_ Rect target, _In_ Side side, _In_ double fraction);
    double PreviewFraction(_In_ GuideKind kind);

    // The monitor holding most of `bounds`, or -1 when it's on none of them.
    int MonitorFor(_In_ Rect bounds, _In_ std::vector<MonitorInfo> const& monitors);

    // Puts a saved window on a monitor that's here now, fully on screen. Same monitor (by device
    // name) when it's still there; otherwise the nearest one, keeping the window's place on the
    // monitor in proportion and its size to the eye. `moved` says whether it changed monitor.
    Placement FitToMonitors(_In_ Placement const& saved, _In_ std::vector<MonitorInfo> const& monitors, _Out_opt_ bool* moved = nullptr);

    // What a pane's new floating window can be made from, best first: the window the pane last
    // floated in (Layout::lastFloating), then the size its app recommends for it, in effective
    // pixels (0 means none).
    struct FloatSources
    {
        std::optional<Placement> remembered;
        int32_t recommendedWidth = 0;
        int32_t recommendedHeight = 0;
    };

    // Where a pane's new floating window goes. `start` is where it would go with nothing to go on
    // (near the pane, at the app's size or the pane's docked shape), and is returned unchanged when
    // there's nothing remembered or recommended. A remembered window that's still on one of these
    // monitors comes back where it was, at the same size. When its monitor is gone, or when the
    // window follows the pointer (a tear-off), only its size comes back, the same to the eye, at
    // `start`'s place. Otherwise the recommended size goes at `start`'s place. The window isn't
    // maximized, and it fits on the screen: a window that follows the pointer only gets smaller,
    // so it doesn't jump away from the pointer.
    Placement FloatPlacement(_In_ FloatSources const& sources, _In_ Placement const& start, _In_ std::vector<MonitorInfo> const& monitors, _In_ bool followsPointer = false);
}
