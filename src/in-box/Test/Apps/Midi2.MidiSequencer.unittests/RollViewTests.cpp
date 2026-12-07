// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "RollViewTests.h"

#include "RollView.h"

#include <cmath>
#include <limits>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = 3840;

    bool Near(double a, double b, double within = 1.0e-6)
    {
        return std::abs(a - b) <= within;
    }
}

void RollViewTests::FittingShowsTheWholeClip()
{
    auto span = FitRollSpan(16 * Bar, 1000.0);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, 1000.0 / (16.0 * Bar)));
    VERIFY_IS_TRUE(Near(span.ScrollTick, 0.0));

    // A clip shorter than a quarter note is shown a quarter note wide.
    span = FitRollSpan(100, 1000.0);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, 1000.0 / 960.0));
}

void RollViewTests::ALongClipOpensReadableAtThePlayheadOrFirstNote()
{
    constexpr int64_t length = 32 * Bar;
    auto const readable = 1200.0 / (RollReadableBars * Bar);

    // Four bars across, from the start of the first note's bar.
    auto span = OpeningRollSpan(length, 1200.0, Bar, std::nullopt, 4 * Bar + 100);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, readable));
    VERIFY_IS_TRUE(Near(span.ScrollTick, 4.0 * Bar));

    // The playhead's bar, when it's in the clip.
    span = OpeningRollSpan(length, 1200.0, Bar, 10 * Bar + 500, 4 * Bar + 100);
    VERIFY_IS_TRUE(Near(span.ScrollTick, 10.0 * Bar));

    // A playhead past the clip's end doesn't count.
    span = OpeningRollSpan(length, 1200.0, Bar, length + 10, 4 * Bar + 100);
    VERIFY_IS_TRUE(Near(span.ScrollTick, 4.0 * Bar));

    // Near the end, the view stops where the room after the clip ends.
    span = OpeningRollSpan(length, 1200.0, Bar, 31 * Bar + 100, std::nullopt);
    VERIFY_IS_TRUE(Near(span.ScrollTick, static_cast<double>(length) + RollRoomAfterClip - 1200.0 / readable));

    // Up to twice the readable bars, the whole clip, from its start.
    span = OpeningRollSpan(8 * Bar, 1200.0, Bar, 6 * Bar, 5 * Bar);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, 1200.0 / (8.0 * Bar)));
    VERIFY_IS_TRUE(Near(span.ScrollTick, 0.0));

    // Just longer, readable, which is never further out than fitting.
    span = OpeningRollSpan(9 * Bar, 1200.0, Bar, std::nullopt, std::nullopt);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, readable));
    VERIFY_IS_TRUE(span.PixelsPerTick > FitRollSpan(9 * Bar, 1200.0).PixelsPerTick);
    VERIFY_IS_TRUE(Near(span.ScrollTick, 0.0));

    // A bar of 3/4 is shorter, so four of them are wider.
    span = OpeningRollSpan(length, 1200.0, 2880, std::nullopt, std::nullopt);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, 1200.0 / (RollReadableBars * 2880.0)));
}

void RollViewTests::TheViewStaysInsideItsLimits()
{
    constexpr int64_t length = 16 * Bar;

    auto span = ClampRollSpan(RollSpan{ -5.0, 5.0 }, length, 1000.0);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, RollMaximumPixelsPerTick));
    VERIFY_IS_TRUE(Near(span.ScrollTick, 0.0));

    // Zoomed out past the whole clip and its room, there's nowhere to scroll.
    span = ClampRollSpan(RollSpan{ 1.0e9, 0.0001 }, length, 1000.0);
    VERIFY_IS_TRUE(Near(span.PixelsPerTick, RollMinimumPixelsPerTick));
    VERIFY_IS_TRUE(Near(span.ScrollTick, 0.0));

    // The view ends where the room after the clip does.
    span = ClampRollSpan(RollSpan{ 1.0e9, 0.1 }, length, 1000.0);
    VERIFY_IS_TRUE(Near(span.ScrollTick, static_cast<double>(length) + RollRoomAfterClip - 10000.0));
    VERIFY_IS_TRUE(Near(RollExtent(length, 1000.0, 0.1), static_cast<double>(length) + RollRoomAfterClip));

    auto const nan = std::numeric_limits<double>::quiet_NaN();
    span = ClampRollSpan(RollSpan{ nan, nan }, length, nan);
    VERIFY_IS_TRUE(std::isfinite(span.PixelsPerTick) && span.PixelsPerTick > 0.0);
    VERIFY_IS_TRUE(Near(span.ScrollTick, 0.0));
}

void RollViewTests::ZoomKeepsTheAnchorWhereItWas()
{
    constexpr int64_t length = 16 * Bar;
    RollSpan const span{ 2.0 * Bar, 0.05 };
    auto const anchorTick = span.ScrollTick + 300.0 / span.PixelsPerTick;

    auto const zoomed = ZoomRollAbout(span, 2.0, 300.0, length, 1000.0);
    VERIFY_IS_TRUE(Near(zoomed.PixelsPerTick, 0.1));
    VERIFY_IS_TRUE(Near((anchorTick - zoomed.ScrollTick) * zoomed.PixelsPerTick, 300.0));

    auto const back = ZoomRollAbout(zoomed, 0.5, 300.0, length, 1000.0);
    VERIFY_IS_TRUE(Near(back.PixelsPerTick, span.PixelsPerTick));
    VERIFY_IS_TRUE(Near(back.ScrollTick, span.ScrollTick, 1.0e-6));

    // At the limit, the zoom stops and the anchor still stays put.
    RollSpan const close{ 2.0 * Bar, 1.9 };
    auto const closeTick = close.ScrollTick + 300.0 / close.PixelsPerTick;
    auto const limited = ZoomRollAbout(close, 2.0, 300.0, length, 1000.0);
    VERIFY_IS_TRUE(Near(limited.PixelsPerTick, RollMaximumPixelsPerTick));
    VERIFY_IS_TRUE(Near((closeTick - limited.ScrollTick) * limited.PixelsPerTick, 300.0, 1.0e-6));
}

void RollViewTests::KeysZoomAboutThePlayheadOrTheMiddle()
{
    RollSpan const span{ static_cast<double>(Bar), 0.1 };

    VERIFY_IS_TRUE(Near(RollZoomAnchor(span, 1000.0, Bar + 2000), 200.0));
    VERIFY_IS_TRUE(Near(RollZoomAnchor(span, 1000.0, 20000), 500.0));
    VERIFY_IS_TRUE(Near(RollZoomAnchor(span, 1000.0, -1), 500.0));
}

void RollViewTests::FollowTurnsThePageOnlyWhenThePlayheadLeaves()
{
    constexpr int64_t length = 16 * Bar;
    RollSpan const start{ 0.0, 0.1 };   // 10,000 ticks across

    VERIFY_IS_FALSE(FollowRollPlayhead(start, 1000.0, 5000, length).has_value());
    VERIFY_IS_FALSE(FollowRollPlayhead(start, 1000.0, -1, length).has_value());

    // Close to the right edge, a new page with the playhead near its left.
    auto page = FollowRollPlayhead(start, 1000.0, 9900, length);
    VERIFY_IS_TRUE(page.has_value());
    VERIFY_IS_TRUE(Near(*page, 9700.0));

    // A clip that went round starts again at the left.
    page = FollowRollPlayhead(RollSpan{ 40000.0, 0.1 }, 1000.0, 100, length);
    VERIFY_IS_TRUE(page.has_value());
    VERIFY_IS_TRUE(Near(*page, 0.0));

    // Near the end, the page stops at the room after the clip, and then stays.
    auto const last = static_cast<double>(length) + RollRoomAfterClip - 10000.0;
    page = FollowRollPlayhead(RollSpan{ 50000.0, 0.1 }, 1000.0, 61000, length);
    VERIFY_IS_TRUE(page.has_value());
    VERIFY_IS_TRUE(Near(*page, last));
    VERIFY_IS_FALSE(FollowRollPlayhead(RollSpan{ last, 0.1 }, 1000.0, 61400, length).has_value());
}

void RollViewTests::TheZoomSliderRoundTrips()
{
    VERIFY_IS_TRUE(Near(RollZoomToSlider(RollMinimumPixelsPerTick), 0.0));
    VERIFY_IS_TRUE(Near(RollZoomToSlider(RollMaximumPixelsPerTick), 100.0));
    VERIFY_IS_TRUE(Near(RollZoomToSlider(50.0), 100.0));

    VERIFY_IS_TRUE(Near(RollZoomToSlider(RollSliderToZoom(37.0)), 37.0, 1.0e-9));
    VERIFY_IS_TRUE(Near(RollSliderToZoom(RollZoomToSlider(0.05)), 0.05, 1.0e-12));

    // Evenly by ratio: halfway is the middle of the range by ratio.
    VERIFY_IS_TRUE(Near(RollSliderToZoom(50.0), std::sqrt(RollMinimumPixelsPerTick * RollMaximumPixelsPerTick), 1.0e-12));
}

void RollViewTests::RowsZoomAboutTheAnchorAndStayInRange()
{
    RollRows const rows{ 10.0, 100.0 };   // 40 rows in 400 pixels

    auto const taller = ZoomRollRowsAbout(rows, 2.0, 200.0, 400.0);
    VERIFY_IS_TRUE(Near(taller.RowHeight, 20.0));
    VERIFY_IS_TRUE(Near(taller.TopNote - 200.0 / taller.RowHeight, 80.0));

    VERIFY_IS_TRUE(Near(ZoomRollRowsAbout(rows, 100.0, 200.0, 400.0).RowHeight, RollMaximumRowHeight));
    VERIFY_IS_TRUE(Near(ZoomRollRowsAbout(rows, 0.01, 200.0, 400.0).RowHeight, RollMinimumRowHeight));

    // Nothing below note 0 in view.
    VERIFY_IS_TRUE(Near(ClampRollRows(RollRows{ 10.0, 10.0 }, 400.0).TopNote, 39.0));

    // The vertical scroll bar.
    VERIFY_IS_TRUE(Near(RollRowsScrollMaximum(rows, 400.0), 88.0));
    VERIFY_IS_TRUE(Near(RollRowsScrollValue(rows), 27.0));
    VERIFY_IS_TRUE(Near(RollVisibleRows(rows, 400.0), 40.0));

    // Every row in view: nothing to scroll.
    VERIFY_IS_TRUE(Near(RollRowsScrollMaximum(RollRows{ 4.0, 127.0 }, 600.0), 0.0));
}

void RollViewTests::NoteEdgeZonesNeverMeet()
{
    // A wide note: 6 pixels at each end, the middle moves it.
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 101.0) == RollNoteEdge::Start);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 105.9) == RollNoteEdge::Start);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 106.0) == RollNoteEdge::None);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 150.0) == RollNoteEdge::None);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 194.0) == RollNoteEdge::End);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 200.0) == RollNoteEdge::End);

    // Narrower than 10 pixels: no edges at all.
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 109.0, 100.5) == RollNoteEdge::None);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 109.0, 108.5) == RollNoteEdge::None);

    // A short note: each zone is a third, so the middle third still moves it.
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 112.0, 103.0) == RollNoteEdge::Start);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 112.0, 106.0) == RollNoteEdge::None);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 112.0, 108.0) == RollNoteEdge::End);

    // Outside the note.
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 99.0) == RollNoteEdge::None);
    VERIFY_IS_TRUE(NoteEdgeAt(100.0, 200.0, 201.0) == RollNoteEdge::None);
}
