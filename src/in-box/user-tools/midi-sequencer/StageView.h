// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The stage view (design section 73): how big the scene pads are for the space they have, which
// scene is playing, starting and next, and where the arrow keys go. No XAML, so the tests use it.
// The window draws it (MainWindowStage.cpp).

#include <sal.h>

#include <cstdint>
#include <vector>

#include "SceneThen.h"

namespace midisequencer
{
    // Small enough to fit several on a laptop, big enough for a fingertip from a few feet away.
    constexpr double MinimumStagePadWidth = 140.0;
    constexpr double MinimumStagePadHeight = 96.0;

    // One scene filling a big screen would be a wall, not a pad.
    constexpr double MaximumStagePadWidth = 520.0;
    constexpr double MaximumStagePadHeight = 340.0;

    constexpr double StagePadGap = 12.0;

    struct StagePadLayout
    {
        size_t Columns{ 0 };
        size_t Rows{ 0 };
        double PadWidth{ 0 };
        double PadHeight{ 0 };

        // The pads don't all fit at their smallest, so the grid scrolls up and down.
        bool Scrolls{ false };
    };

    // The columns, rows and pad size for a number of scenes in a space, with a gap between pads.
    // The pads are as big as they can be, kept near 4 by 3, and never smaller than the minimum or
    // bigger than the maximum. When they can't all fit, as many columns as fit at the minimum
    // width are used and the grid scrolls.
    StagePadLayout StagePadsFor(_In_ size_t count, _In_ double width, _In_ double height, _In_ double gap = StagePadGap) noexcept;

    // Which scene each pad shows as playing, starting (launched, waiting for its quantize point)
    // and next (where the playing scene's Then goes).
    struct StageScenes
    {
        int32_t Now{ -1 };
        int32_t Starting{ -1 };
        int32_t Next{ -1 };

        // The Then stops every track instead of going to a scene.
        bool Stops{ false };

        // Bars left and progress of the Then, when it counts.
        bool Counting{ false };
        int64_t BarsLeft{ 0 };
        double Progress{ 0 };
    };

    // From the engine's view of the scene launched last, whether it's playing, the launcher slots
    // tracks are waiting to switch to, and the scene that was playing before. A scene still
    // waiting to start leaves the one before it as Now. Anything out of range is -1.
    StageScenes StageScenesFrom(
        _In_ SceneThenView const& view,
        _In_ bool playing,
        _In_ std::vector<int32_t> const& pendingSlots,
        _In_ int32_t previousNow,
        _In_ size_t sceneCount) noexcept;

    enum class StageMove : uint8_t
    {
        Left,
        Right,
        Up,
        Down,
        First,
        Last,
    };

    // The pad an arrow key goes to. Left and Right go along the row and on to the next or the
    // one before; Up and Down go a row, and stop at the edge rather than wrap. Down from a row
    // above a short last row goes to the last pad.
    size_t StagePadAfterMove(_In_ size_t current, _In_ size_t count, _In_ size_t columns, _In_ StageMove move) noexcept;

    // The same, past the pads that are off (usable is false, or missing): Left, Right, Up and Down
    // carry on the same way to the next pad that's on, First and Last find the first or last pad
    // that's on, and with none that way the focus stays where it is.
    size_t StagePadAfterMove(
        _In_ size_t current,
        _In_ size_t count,
        _In_ size_t columns,
        _In_ StageMove move,
        _In_ std::vector<bool> const& usable) noexcept;

    // Which scenes have something to launch, one per scene: a clip in any track's slot, a Then, or
    // a performance state to recall. Launching any other scene would only stop every track, so the
    // stage view turns its pad off until one of those is added. A slot naming a clip that's gone,
    // and a state that's gone, don't count.
    std::vector<bool> ScenesWithSomethingToLaunch(_In_ Sequence const& sequence);
}
