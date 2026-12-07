// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <sal.h>

#include "RollView.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    namespace
    {
        constexpr double QuarterNote = 960.0;

        // The page turns a little before the playhead reaches the right edge, and puts it a
        // little in from the left.
        constexpr double FollowRightEdge = 0.98;
        constexpr double FollowLeftRoom = 0.02;

        double Finite(double value, double fallback) noexcept
        {
            return std::isfinite(value) ? value : fallback;
        }

        double Width(double rollWidth) noexcept
        {
            return std::max(1.0, Finite(rollWidth, 1.0));
        }
    }

    _Use_decl_annotations_
    double ClampRollZoom(double pixelsPerTick) noexcept
    {
        return std::clamp(Finite(pixelsPerTick, 0.1), RollMinimumPixelsPerTick, RollMaximumPixelsPerTick);
    }

    _Use_decl_annotations_
    double RollExtent(int64_t clipLength, double rollWidth, double pixelsPerTick) noexcept
    {
        auto const visible = Width(rollWidth) / ClampRollZoom(pixelsPerTick);
        return std::max(static_cast<double>(std::max<int64_t>(0, clipLength)) + RollRoomAfterClip, visible);
    }

    _Use_decl_annotations_
    RollSpan ClampRollSpan(RollSpan span, int64_t clipLength, double rollWidth) noexcept
    {
        span.PixelsPerTick = ClampRollZoom(span.PixelsPerTick);

        auto const visible = Width(rollWidth) / span.PixelsPerTick;
        auto const maximum = std::max(0.0, RollExtent(clipLength, rollWidth, span.PixelsPerTick) - visible);
        span.ScrollTick = std::clamp(Finite(span.ScrollTick, 0.0), 0.0, maximum);
        return span;
    }

    _Use_decl_annotations_
    RollSpan FitRollSpan(int64_t clipLength, double rollWidth) noexcept
    {
        auto const length = std::max(static_cast<double>(clipLength), QuarterNote);
        return ClampRollSpan(RollSpan{ 0.0, Width(rollWidth) / length }, clipLength, rollWidth);
    }

    _Use_decl_annotations_
    RollSpan OpeningRollSpan(int64_t clipLength, double rollWidth, int64_t ticksPerBar, std::optional<int64_t> playhead, std::optional<int64_t> firstNote) noexcept
    {
        auto const bar = static_cast<double>(std::max<int64_t>(1, ticksPerBar));

        if (static_cast<double>(clipLength) <= bar * RollReadableBars * 2.0)
        {
            return FitRollSpan(clipLength, rollWidth);
        }

        int64_t anchor{ 0 };

        if (playhead.has_value() && *playhead >= 0 && *playhead < clipLength)
        {
            anchor = *playhead;
        }
        else if (firstNote.has_value() && *firstNote >= 0)
        {
            anchor = *firstNote;
        }

        auto const barStart = std::floor(static_cast<double>(anchor) / bar) * bar;
        return ClampRollSpan(RollSpan{ barStart, Width(rollWidth) / (bar * RollReadableBars) }, clipLength, rollWidth);
    }

    _Use_decl_annotations_
    RollSpan ZoomRollAbout(RollSpan span, double factor, double anchorX, int64_t clipLength, double rollWidth) noexcept
    {
        if (!std::isfinite(factor) || factor <= 0.0)
        {
            return ClampRollSpan(span, clipLength, rollWidth);
        }

        span.PixelsPerTick = ClampRollZoom(span.PixelsPerTick);

        auto const x = std::clamp(Finite(anchorX, 0.0), 0.0, Width(rollWidth));
        auto const anchorTick = span.ScrollTick + x / span.PixelsPerTick;

        RollSpan zoomed{};
        zoomed.PixelsPerTick = ClampRollZoom(span.PixelsPerTick * factor);
        zoomed.ScrollTick = anchorTick - x / zoomed.PixelsPerTick;
        return ClampRollSpan(zoomed, clipLength, rollWidth);
    }

    _Use_decl_annotations_
    double RollZoomAnchor(RollSpan span, double rollWidth, int64_t playhead) noexcept
    {
        auto const width = Width(rollWidth);

        if (playhead >= 0)
        {
            auto const x = (static_cast<double>(playhead) - span.ScrollTick) * ClampRollZoom(span.PixelsPerTick);

            if (x >= 0.0 && x <= width)
            {
                return x;
            }
        }

        return width / 2.0;
    }

    _Use_decl_annotations_
    std::optional<double> FollowRollPlayhead(RollSpan span, double rollWidth, int64_t playhead, int64_t clipLength) noexcept
    {
        if (playhead < 0)
        {
            return std::nullopt;
        }

        span = ClampRollSpan(span, clipLength, rollWidth);

        auto const visible = Width(rollWidth) / span.PixelsPerTick;
        auto const tick = static_cast<double>(playhead);

        if (tick >= span.ScrollTick && tick < span.ScrollTick + visible * FollowRightEdge)
        {
            return std::nullopt;
        }

        auto const page = ClampRollSpan(RollSpan{ tick - visible * FollowLeftRoom, span.PixelsPerTick }, clipLength, rollWidth);

        if (std::abs(page.ScrollTick - span.ScrollTick) < 0.5)
        {
            return std::nullopt;
        }

        return page.ScrollTick;
    }

    _Use_decl_annotations_
    double RollZoomToSlider(double pixelsPerTick) noexcept
    {
        auto const range = std::log(RollMaximumPixelsPerTick / RollMinimumPixelsPerTick);
        return std::clamp(std::log(ClampRollZoom(pixelsPerTick) / RollMinimumPixelsPerTick) / range * 100.0, 0.0, 100.0);
    }

    _Use_decl_annotations_
    double RollSliderToZoom(double value) noexcept
    {
        auto const range = std::log(RollMaximumPixelsPerTick / RollMinimumPixelsPerTick);
        auto const share = std::clamp(Finite(value, 0.0), 0.0, 100.0) / 100.0;
        return ClampRollZoom(RollMinimumPixelsPerTick * std::exp(range * share));
    }

    _Use_decl_annotations_
    double RollVisibleRows(RollRows rows, double rollHeight) noexcept
    {
        auto const height = std::clamp(Finite(rows.RowHeight, 8.0), RollMinimumRowHeight, RollMaximumRowHeight);
        return std::max(1.0, Finite(rollHeight, 1.0) / height);
    }

    _Use_decl_annotations_
    RollRows ClampRollRows(RollRows rows, double rollHeight) noexcept
    {
        rows.RowHeight = std::clamp(Finite(rows.RowHeight, 8.0), RollMinimumRowHeight, RollMaximumRowHeight);

        auto const visible = RollVisibleRows(rows, rollHeight);
        rows.TopNote = std::clamp(Finite(rows.TopNote, 72.0), std::min(127.0, visible - 1.0), 127.0);
        return rows;
    }

    _Use_decl_annotations_
    RollRows ZoomRollRowsAbout(RollRows rows, double factor, double anchorY, double rollHeight) noexcept
    {
        rows = ClampRollRows(rows, rollHeight);

        if (!std::isfinite(factor) || factor <= 0.0)
        {
            return rows;
        }

        auto const y = std::clamp(Finite(anchorY, 0.0), 0.0, std::max(0.0, Finite(rollHeight, 0.0)));
        auto const anchorNote = rows.TopNote - y / rows.RowHeight;

        RollRows zoomed{};
        zoomed.RowHeight = std::clamp(rows.RowHeight * factor, RollMinimumRowHeight, RollMaximumRowHeight);
        zoomed.TopNote = anchorNote + y / zoomed.RowHeight;
        return ClampRollRows(zoomed, rollHeight);
    }

    _Use_decl_annotations_
    double RollRowsScrollMaximum(RollRows rows, double rollHeight) noexcept
    {
        auto const visible = RollVisibleRows(rows, rollHeight);
        return std::max(0.0, 127.0 - std::min(127.0, visible - 1.0));
    }

    _Use_decl_annotations_
    RollNoteEdge NoteEdgeAt(double left, double right, double x) noexcept
    {
        auto const width = right - left;

        if (!(width >= 10.0) || x < left || x > right)
        {
            return RollNoteEdge::None;
        }

        auto const zone = std::min(6.0, width / 3.0);

        if (x >= right - zone)
        {
            return RollNoteEdge::End;
        }

        return x < left + zone ? RollNoteEdge::Start : RollNoteEdge::None;
    }
}
