// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LaneShapesTests.h"

#include "LaneShapes.h"
#include "SequenceEdits.h"
#include "SequenceRender.h"
#include "SequenceUndo.h"

#include <algorithm>
#include <cmath>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;
    constexpr uint32_t Top = 0xFFFFFFFFu;

    AutomationLane MakeLaneWith(LaneTarget target, std::vector<LanePoint> points)
    {
        auto lane = MakeLane(target, target == LaneTarget::Controller ? 74 : 0, 0);
        lane.Points = std::move(points);
        return lane;
    }

    LaneFillSettings Fill(LaneFillShape shape, int64_t cycleTicks, uint32_t low = 0, uint32_t high = 1000)
    {
        LaneFillSettings settings{};
        settings.Shape = shape;
        settings.CycleTicks = cycleTicks;
        settings.Low = low;
        settings.High = high;
        return settings;
    }

    bool Sorted(std::vector<LanePoint> const& points)
    {
        return std::is_sorted(points.begin(), points.end(), [](LanePoint const& a, LanePoint const& b) { return a.Tick < b.Tick; });
    }

    bool IsStepped(uint32_t value)
    {
        return LaneSteppedValue(value) == value;
    }
}

void LaneShapesTests::ALineReplacesOnlyItsSpan()
{
    auto lane = MakeLaneWith(LaneTarget::Controller, {
        LanePoint{ 0, 0, false }, LanePoint{ 960, 100, false }, LanePoint{ 1920, 200, true }, LanePoint{ 3840, 300, false } });

    auto backward = lane;

    ApplyLaneLine(lane, LaneLineShape::Straight, 900, 1000, 2000, 2000, LaneShapeGridTicks);

    std::vector<LanePoint> const expected{
        LanePoint{ 0, 0, false }, LanePoint{ 900, 1000, false }, LanePoint{ 2000, 2000, false }, LanePoint{ 3840, 300, false } };
    VERIFY_IS_TRUE(lane.Points == expected);

    // Dragged right to left, it's the same line.
    ApplyLaneLine(backward, LaneLineShape::Straight, 2000, 2000, 900, 1000, LaneShapeGridTicks);
    VERIFY_IS_TRUE(backward.Points == expected);
}

void LaneShapesTests::ACurveIsBoundedAndEndsExactly()
{
    for (auto const shape : LaneLineShapeOrder)
    {
        VERIFY_ARE_EQUAL(0.0, LaneLineShapeAt(shape, 0.0));
        VERIFY_ARE_EQUAL(1.0, LaneLineShapeAt(shape, 1.0));

        // A hundred bars still takes no more than the limit, and starts and ends on the values.
        auto const span = Bar * 100;
        auto const points = LaneLinePoints(LaneTarget::Controller, shape, 0, 7, span, Top, LaneShapeSpacingTicks(span, 0));

        VERIFY_IS_TRUE(points.size() >= 2);
        VERIFY_IS_TRUE(points.size() <= LaneShapeMaximumPoints);
        VERIFY_IS_TRUE(points.front() == (LanePoint{ 0, 7, false }));
        VERIFY_IS_TRUE(points.back() == (LanePoint{ span, Top, false }));
        VERIFY_IS_TRUE(std::is_sorted(points.begin(), points.end(), [](LanePoint const& a, LanePoint const& b) { return a.Value < b.Value; }));

        // Even a caller asking for a point every tick gets no more than the limit.
        VERIFY_IS_TRUE(LaneLinePoints(LaneTarget::Controller, shape, 0, 0, span, Top, 1).size() <= LaneShapeMaximumPoints);
    }

    VERIFY_ARE_EQUAL(0.5, LaneLineShapeAt(LaneLineShape::SCurve, 0.5));
    VERIFY_ARE_EQUAL(0.25, LaneLineShapeAt(LaneLineShape::EaseIn, 0.5));
    VERIFY_ARE_EQUAL(0.75, LaneLineShapeAt(LaneLineShape::EaseOut, 0.5));

    // A bar on the 1/32 grid: 32 steps and the end.
    auto const curve = LaneLinePoints(LaneTarget::Controller, LaneLineShape::EaseIn, 0, 0, Bar, 4000, LaneShapeGridTicks);
    VERIFY_ARE_EQUAL(size_t{ 33 }, curve.size());
    VERIFY_ARE_EQUAL(int64_t{ Bar / 2 }, curve[16].Tick);
    VERIFY_ARE_EQUAL(uint32_t{ 1000 }, curve[16].Value);

    // A straight line is just its two ends.
    VERIFY_ARE_EQUAL(size_t{ 2 }, LaneLinePoints(LaneTarget::PitchBend, LaneLineShape::Straight, 0, 0, Bar * 100, Top, 1).size());
}

void LaneShapesTests::TheSpacingFollowsTheGridAndTheDestination()
{
    VERIFY_ARE_EQUAL(int64_t{ 120 }, LaneShapeSpacingTicks(Bar, 0));

    // A destination that takes values often still gets the grid; one that takes them seldom
    // gets no more than it can use.
    VERIFY_ARE_EQUAL(int64_t{ 120 }, LaneShapeSpacingTicks(Bar, LaneStepTicks(120.0, 10)));
    VERIFY_ARE_EQUAL(int64_t{ 480 }, LaneShapeSpacingTicks(Bar, LaneStepTicks(120.0, 250)));

    auto const longSpan = Bar * 1000;
    VERIFY_IS_TRUE(longSpan / LaneShapeSpacingTicks(longSpan, 0) + 1 <= static_cast<int64_t>(LaneShapeMaximumPoints));
}

void LaneShapesTests::EachWaveHasItsValuesAtKnownPhases()
{
    VERIFY_ARE_EQUAL(0.5, LaneFillWaveAt(LaneFillShape::Sine, 0.0));
    VERIFY_ARE_EQUAL(1.0, LaneFillWaveAt(LaneFillShape::Sine, 0.25));
    VERIFY_IS_TRUE(std::abs(LaneFillWaveAt(LaneFillShape::Sine, 0.75)) < 1e-12);
    VERIFY_ARE_EQUAL(1.0, LaneFillWaveAt(LaneFillShape::Triangle, 0.25));
    VERIFY_ARE_EQUAL(0.0, LaneFillWaveAt(LaneFillShape::Triangle, 0.75));
    VERIFY_ARE_EQUAL(0.25, LaneFillWaveAt(LaneFillShape::SawUp, 0.25));
    VERIFY_ARE_EQUAL(0.75, LaneFillWaveAt(LaneFillShape::SawDown, 0.25));
    VERIFY_ARE_EQUAL(1.0, LaneFillWaveAt(LaneFillShape::Square, 0.25));
    VERIFY_ARE_EQUAL(0.0, LaneFillWaveAt(LaneFillShape::Square, 0.75));

    // A sine a bar long: the middle, the top a beat in, the bottom three beats in, the middle.
    auto const sine = LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::Sine, Bar), 0, Bar);
    auto const valueAt = [&sine](int64_t tick)
    {
        auto const found = std::find_if(sine.begin(), sine.end(), [tick](LanePoint const& point) { return point.Tick == tick; });
        VERIFY_IS_TRUE(found != sine.end());
        return found->Value;
    };

    VERIFY_ARE_EQUAL(uint32_t{ 500 }, valueAt(0));
    VERIFY_ARE_EQUAL(uint32_t{ 1000 }, valueAt(960));
    VERIFY_ARE_EQUAL(uint32_t{ 500 }, valueAt(1920));
    VERIFY_ARE_EQUAL(uint32_t{ 0 }, valueAt(2880));
    VERIFY_ARE_EQUAL(uint32_t{ 500 }, valueAt(Bar));
    VERIFY_IS_TRUE(std::none_of(sine.begin(), sine.end(), [](LanePoint const& point) { return point.Hold; }));

    // A triangle is its corners.
    auto const triangle = LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::Triangle, Bar), 0, Bar);
    std::vector<LanePoint> const corners{
        LanePoint{ 0, 500, false }, LanePoint{ 960, 1000, false }, LanePoint{ 2880, 0, false }, LanePoint{ Bar, 500, false } };
    VERIFY_IS_TRUE(triangle == corners);

    // A saw climbs and jumps back at the start of each cycle.
    auto const saw = LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::SawUp, Bar / 2), 0, Bar);
    std::vector<LanePoint> const sawPoints{
        LanePoint{ 0, 0, false }, LanePoint{ Bar / 2, 1000, false }, LanePoint{ Bar / 2, 0, false }, LanePoint{ Bar, 1000, false } };
    VERIFY_IS_TRUE(saw == sawPoints);

    auto const down = LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::SawDown, Bar), 0, Bar);
    VERIFY_IS_TRUE(down.front() == (LanePoint{ 0, 1000, false }));
    VERIFY_IS_TRUE(down.back() == (LanePoint{ Bar, 0, false }));

    // Phase moves where the cycle starts: a quarter turn starts the sine at its top.
    auto shifted = Fill(LaneFillShape::Sine, Bar);
    shifted.Phase = 0.25;
    VERIFY_ARE_EQUAL(uint32_t{ 1000 }, LaneFillPoints(LaneTarget::Controller, shifted, 0, Bar).front().Value);

    // Low above high turns it upside down.
    VERIFY_ARE_EQUAL(uint32_t{ 0 }, LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::Triangle, Bar, 1000, 0), 0, Bar)[1].Value);
}

void LaneShapesTests::SquareAndRandomStepsHold()
{
    // A quarter-note square across a bar: a change every eighth, top first.
    auto const square = LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::Square, TicksPerQuarterNote), 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 8 }, square.size());

    for (size_t i = 0; i < square.size(); ++i)
    {
        VERIFY_IS_TRUE(square[i].Hold);
        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * (TicksPerQuarterNote / 2), square[i].Tick);
        VERIFY_ARE_EQUAL(i % 2 == 0 ? uint32_t{ 1000 } : uint32_t{ 0 }, square[i].Value);
    }

    // Random steps: one held value a cycle, inside the range.
    auto const random = LaneFillPoints(LaneTarget::Controller, Fill(LaneFillShape::RandomSteps, TicksPerQuarterNote, 200, 800), 0, Bar);
    VERIFY_ARE_EQUAL(size_t{ 4 }, random.size());

    for (size_t i = 0; i < random.size(); ++i)
    {
        VERIFY_IS_TRUE(random[i].Hold);
        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * TicksPerQuarterNote, random[i].Tick);
        VERIFY_IS_TRUE(random[i].Value >= 200 && random[i].Value <= 800);
    }
}

void LaneShapesTests::RandomStepsRepeatForASeed()
{
    auto settings = Fill(LaneFillShape::RandomSteps, TicksPerQuarterNote / 4, 0, Top);
    settings.Seed = 1234;

    auto const first = LaneFillPoints(LaneTarget::Controller, settings, 0, Bar * 2);
    auto const again = LaneFillPoints(LaneTarget::Controller, settings, 0, Bar * 2);
    VERIFY_IS_TRUE(first == again);
    VERIFY_ARE_EQUAL(size_t{ 32 }, first.size());

    settings.Seed = 4321;
    VERIFY_IS_FALSE(first == LaneFillPoints(LaneTarget::Controller, settings, 0, Bar * 2));
}

void LaneShapesTests::AFillAcrossATempoChangeFollowsTheBeats()
{
    // Half the speed from the second bar. The cycles stay on the beats; only the time they
    // take changes.
    std::vector<TempoPoint> const tempo{ TempoPoint{ 0, 120.0, false }, TempoPoint{ Bar, 60.0, false } };
    std::vector<MeterChange> const meter{ MeterChange{ 0, 4, 4 } };

    auto settings = Fill(LaneFillShape::Square, LaneFillCycleTicks(meter, 0, LaneFillRate::Quarter));
    settings.SpacingTicks = LaneShapeSpacingTicks(Bar * 2, LaneStepTicks(FastestTempo(tempo), 10));

    auto const points = LaneFillPoints(LaneTarget::Controller, settings, 0, Bar * 2);
    VERIFY_ARE_EQUAL(size_t{ 16 }, points.size());

    for (size_t i = 0; i < points.size(); ++i)
    {
        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * (TicksPerQuarterNote / 2), points[i].Tick);
    }

    // A bar is the meter's bar where the span starts.
    std::vector<MeterChange> const waltz{ MeterChange{ 0, 4, 4 }, MeterChange{ Bar, 3, 4 } };
    VERIFY_ARE_EQUAL(int64_t{ Bar }, LaneFillCycleTicks(waltz, 0, LaneFillRate::OneBar));
    VERIFY_ARE_EQUAL(int64_t{ TicksPerQuarterNote * 3 * 2 }, LaneFillCycleTicks(waltz, Bar, LaneFillRate::TwoBars));
    VERIFY_ARE_EQUAL(int64_t{ TicksPerQuarterNote / 4 }, LaneFillCycleTicks(waltz, Bar, LaneFillRate::Sixteenth));
}

void LaneShapesTests::AFillKeepsTheLaneAroundIt()
{
    auto lane = MakeLaneWith(LaneTarget::Controller, { LanePoint{ 0, 0, false }, LanePoint{ Bar * 2, 2000, false } });
    auto const old = lane;

    VERIFY_IS_TRUE(ApplyLaneFill(lane, Fill(LaneFillShape::Square, TicksPerQuarterNote, 5000, 6000), Bar / 2, Bar));
    VERIFY_IS_TRUE(Sorted(lane.Points));

    for (auto const tick : { int64_t{ 0 }, int64_t{ 600 }, Bar / 2 - 1, Bar, Bar + 960, Bar * 2, Bar * 3 })
    {
        VERIFY_ARE_EQUAL(LaneValueAt(old, tick).value(), LaneValueAt(lane, tick).value());
    }

    VERIFY_ARE_EQUAL(uint32_t{ 6000 }, LaneValueAt(lane, Bar / 2).value());
    VERIFY_ARE_EQUAL(uint32_t{ 5000 }, LaneValueAt(lane, Bar / 2 + 600).value());

    // Nothing to fill leaves the lane alone.
    auto const filled = lane;
    VERIFY_IS_FALSE(ApplyLaneFill(lane, Fill(LaneFillShape::Sine, Bar), Bar, Bar));
    VERIFY_IS_TRUE(lane.Points == filled.Points);

    // Too many points is refused rather than thinned out.
    VERIFY_IS_FALSE(ApplyLaneFill(lane, Fill(LaneFillShape::Square, 1), 0, Bar * 100));
    VERIFY_IS_TRUE(lane.Points == filled.Points);
}

void LaneShapesTests::ProgramLanesStep()
{
    auto const first = ScaleUp(0, 7, 32);
    auto const last = ScaleUp(10, 7, 32);

    auto const line = LaneLinePoints(LaneTarget::Program, LaneLineShape::Straight, 0, first, Bar, last, LaneShapeGridTicks);
    VERIFY_ARE_EQUAL(size_t{ 11 }, line.size());
    VERIFY_IS_TRUE(line.front() == (LanePoint{ 0, first, true }));
    VERIFY_ARE_EQUAL(last, line.back().Value);

    for (size_t i = 0; i < line.size(); ++i)
    {
        VERIFY_IS_TRUE(line[i].Hold);
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(i), ScaleDown(line[i].Value, 32, 7));
    }

    for (auto const shape : LaneFillShapeOrder)
    {
        auto settings = Fill(shape, Bar, first, last);
        auto const points = LaneFillPoints(LaneTarget::Program, settings, 0, Bar * 2);
        VERIFY_IS_FALSE(points.empty());
        VERIFY_IS_TRUE(Sorted(points));

        for (size_t i = 0; i < points.size(); ++i)
        {
            VERIFY_IS_TRUE(points[i].Hold);
            VERIFY_IS_TRUE(IsStepped(points[i].Value));
            VERIFY_IS_TRUE(i == 0 || points[i].Value != points[i - 1].Value);
        }
    }
}

void LaneShapesTests::ShapesUndoInOneStep()
{
    Sequence sequence{};
    Track track{};
    track.Id = L"t-1";
    track.Lanes = { MakeLaneWith(LaneTarget::PitchBend, { LanePoint{ 0, 100, false }, LanePoint{ Bar * 4, 900, true } }) };
    sequence.Tracks = { track };

    Clip clip{};
    clip.Id = L"c-1";
    clip.Length = Bar;
    clip.Lanes = { MakeLaneWith(LaneTarget::ChannelPressure, { LanePoint{ 0, 50, false } }) };
    sequence.Clips = { clip };

    auto const trackBefore = sequence.Tracks[0].Lanes;
    auto const clipBefore = sequence.Clips[0].Lanes;

    UndoStack undo{};

    VERIFY_IS_TRUE(ApplyLaneFill(sequence.Tracks[0].Lanes[0], Fill(LaneFillShape::Sine, Bar), 0, Bar * 2));
    ChangeList fill{};
    fill.push_back(MakeTrackLanesChange(L"t-1", trackBefore, sequence.Tracks[0].Lanes));
    undo.Commit(L"Fill", std::move(fill));

    ApplyLaneLine(sequence.Clips[0].Lanes[0], LaneLineShape::SCurve, 0, 0, Bar, Top, LaneShapeGridTicks);
    ChangeList line{};
    line.push_back(MakeClipLanesChange(L"c-1", clipBefore, sequence.Clips[0].Lanes));
    undo.Commit(L"Line", std::move(line));

    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_IS_TRUE(sequence.Clips[0].Lanes[0].Points == clipBefore[0].Points);
    VERIFY_IS_FALSE(sequence.Tracks[0].Lanes[0].Points == trackBefore[0].Points);

    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_IS_TRUE(sequence.Tracks[0].Lanes[0].Points == trackBefore[0].Points);
}
