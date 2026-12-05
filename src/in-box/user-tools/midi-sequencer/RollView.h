// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What part of a notes clip the piano roll shows, and the arithmetic its scroll bars, zoom
// buttons, zoom slider and keys do on it: fitting, a readable zoom for a long clip, zooming about
// a point that stays still, turning the page after the playhead, and the note rows' height. No
// WinRT here, so the tests take it as it is.

#include <cstdint>
#include <optional>

namespace midisequencer
{
    inline constexpr double RollMinimumPixelsPerTick = 0.002;
    inline constexpr double RollMaximumPixelsPerTick = 2.0;
    inline constexpr double RollMinimumRowHeight = 4.0;
    inline constexpr double RollMaximumRowHeight = 30.0;

    // Room after the clip's end that the view can scroll into, to draw past it.
    inline constexpr double RollRoomAfterClip = 3840.0;

    // A long clip opens with about this many bars across. A clip up to twice as long opens fitted.
    inline constexpr double RollReadableBars = 4.0;

    // Across: the tick at the roll's left edge and how wide a tick is.
    struct RollSpan
    {
        double ScrollTick{ 0 };
        double PixelsPerTick{ 0.1 };
    };

    // Down: how tall a note row is and the note at the top edge. Note 127 is the top row.
    struct RollRows
    {
        double RowHeight{ 8 };
        double TopNote{ 72 };
    };

    double ClampRollZoom(_In_ double pixelsPerTick) noexcept;

    // How many ticks the scroll bar covers: the clip, the room after it, and the view.
    double RollExtent(_In_ int64_t clipLength, _In_ double rollWidth, _In_ double pixelsPerTick) noexcept;

    // The zoom first, then the scroll, so the view never starts past the room after the clip.
    RollSpan ClampRollSpan(_In_ RollSpan span, _In_ int64_t clipLength, _In_ double rollWidth) noexcept;

    // The whole clip across the roll, from its start.
    RollSpan FitRollSpan(_In_ int64_t clipLength, _In_ double rollWidth) noexcept;

    // What a clip opens at. Up to twice the readable bars, the whole clip. Longer, about the
    // readable bars across, from the start of the bar with the playhead when it's in the clip,
    // otherwise the bar with the first note.
    RollSpan OpeningRollSpan(_In_ int64_t clipLength, _In_ double rollWidth, _In_ int64_t ticksPerBar,
        _In_ std::optional<int64_t> playhead, _In_ std::optional<int64_t> firstNote) noexcept;

    // Zoomed by the factor (above 1 zooms in) with the tick at the anchor, in pixels from the
    // roll's left edge, where it was.
    RollSpan ZoomRollAbout(_In_ RollSpan span, _In_ double factor, _In_ double anchorX, _In_ int64_t clipLength, _In_ double rollWidth) noexcept;

    // The anchor for a zoom from the keys or the buttons: the playhead while it's in view,
    // otherwise the view's middle. In pixels from the roll's left edge.
    double RollZoomAnchor(_In_ RollSpan span, _In_ double rollWidth, _In_ int64_t playhead) noexcept;

    // Where the view goes to keep the playhead in sight while it plays: a new page with the
    // playhead near its left edge when it has gone past either edge. Nothing when it's in view.
    std::optional<double> FollowRollPlayhead(_In_ RollSpan span, _In_ double rollWidth, _In_ int64_t playhead, _In_ int64_t clipLength) noexcept;

    // The zoom slider: 0 is zoomed all the way out and 100 all the way in, evenly by ratio.
    double RollZoomToSlider(_In_ double pixelsPerTick) noexcept;
    double RollSliderToZoom(_In_ double value) noexcept;

    // Rows within their height limits, with no row above 127 or space below 0 in view.
    RollRows ClampRollRows(_In_ RollRows rows, _In_ double rollHeight) noexcept;

    // Rows made taller (factor above 1) or shorter with the note at the anchor, in pixels from
    // the roll's top edge, where it was.
    RollRows ZoomRollRowsAbout(_In_ RollRows rows, _In_ double factor, _In_ double anchorY, _In_ double rollHeight) noexcept;

    // How many rows fit, and the vertical scroll bar's value for a top note (0 shows note 127).
    double RollVisibleRows(_In_ RollRows rows, _In_ double rollHeight) noexcept;
    double RollRowsScrollMaximum(_In_ RollRows rows, _In_ double rollHeight) noexcept;
    inline double RollRowsScrollValue(_In_ RollRows rows) noexcept { return 127.0 - rows.TopNote; }

    // Which edge of a note a point is over, for resizing it (#1378). Each edge has a zone of up
    // to 6 pixels inside the note, never more than a third of it, so the zones never meet and the
    // middle still moves the note. A note narrower than 10 pixels has no edge zones.
    enum class RollNoteEdge : uint8_t
    {
        None = 0,
        Start = 1,
        End = 2,
    };

    RollNoteEdge NoteEdgeAt(_In_ double left, _In_ double right, _In_ double x) noexcept;
}
