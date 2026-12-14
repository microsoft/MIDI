// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Lines, curves and LFO shapes drawn into an automation lane (design section 7). Free of pch.h,
// WinRT and XAML, so the unit tests compile it unchanged.
//
// A lane's points ramp in a straight line or hold, and that's all the file can say. So a curve or
// a sine is written as enough points to follow it, spaced by LaneShapeSpacingTicks, and a square
// or random steps are written as hold points. Nothing new goes in the file.
//
// The shapes are placed in ticks, which are musical time. A cycle that's a bar long is a bar long
// whatever the tempo does, so a tempo change in the span speeds the wave up or slows it down with
// the music rather than letting it drift off the beat.

#include <sal.h>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // The shape of a line drawn from one value to another.
    enum class LaneLineShape : uint8_t
    {
        Straight = 0,
        EaseIn = 1,                             // starts slowly and speeds up
        EaseOut = 2,                            // starts quickly and slows down
        SCurve = 3,                             // slow at both ends, quick in the middle
        Exponential = 4,                        // almost flat, then climbs steeply at the end
    };

    inline constexpr LaneLineShape LaneLineShapeOrder[]
    {
        LaneLineShape::Straight, LaneLineShape::EaseIn, LaneLineShape::EaseOut, LaneLineShape::SCurve, LaneLineShape::Exponential,
    };

    // A shape filled into a span.
    enum class LaneFillShape : uint8_t
    {
        Sine = 0,
        Triangle = 1,
        SawUp = 2,
        SawDown = 3,
        Square = 4,
        RandomSteps = 5,
    };

    inline constexpr LaneFillShape LaneFillShapeOrder[]
    {
        LaneFillShape::Sine, LaneFillShape::Triangle, LaneFillShape::SawUp, LaneFillShape::SawDown,
        LaneFillShape::Square, LaneFillShape::RandomSteps,
    };

    // How long one cycle of a filled shape is, as a note value.
    enum class LaneFillRate : uint8_t
    {
        FourBars = 0,
        TwoBars = 1,
        OneBar = 2,
        Half = 3,
        Quarter = 4,
        Eighth = 5,
        Sixteenth = 6,
    };

    inline constexpr LaneFillRate LaneFillRateOrder[]
    {
        LaneFillRate::FourBars, LaneFillRate::TwoBars, LaneFillRate::OneBar, LaneFillRate::Half,
        LaneFillRate::Quarter, LaneFillRate::Eighth, LaneFillRate::Sixteenth,
    };

    // Curves and smooth shapes take a point at least every 1/32 note.
    inline constexpr int64_t LaneShapeGridTicks = TicksPerQuarterNote / 8;

    // A line or a curve never writes more points than this, however long the span.
    inline constexpr size_t LaneShapeMaximumPoints = 1024;

    // A fill never writes more points than this. A faster rate over a longer span is refused
    // rather than quietly thinned out.
    inline constexpr size_t LaneFillMaximumPoints = 8192;

    // Where a line shape is at a fraction of the way along, 0 to 1 in and out. Every shape starts
    // at 0 and ends at exactly 1.
    double LaneLineShapeAt(_In_ LaneLineShape shape, _In_ double fraction) noexcept;

    // The distance between the points of a curve or a smooth shape: the 1/32 grid, or the step
    // the destination sends at when it's coarser (0 when that isn't known), widened so a span of
    // this many ticks takes no more than LaneShapeMaximumPoints.
    int64_t LaneShapeSpacingTicks(_In_ int64_t spanTicks, _In_ int64_t destinationStepTicks) noexcept;

    // A program lane can only step, so its values are whole programs held until the next.
    uint32_t LaneSteppedValue(_In_ uint32_t value) noexcept;

    // The points of a line from one value to another. The first and last are exact. A straight
    // line is two ramping points; a curve is sampled every spacingTicks. A program lane gets
    // held steps, one for each program the line passes through.
    std::vector<LanePoint> LaneLinePoints(
        _In_ LaneTarget target,
        _In_ LaneLineShape shape,
        _In_ int64_t fromTick,
        _In_ uint32_t fromValue,
        _In_ int64_t toTick,
        _In_ uint32_t toValue,
        _In_ int64_t spacingTicks);

    // Replaces the points from one tick to the other, both included, with a line, the way the
    // pencil replaces what it's drawn over. The line joins the next point after it.
    void ApplyLaneLine(
        _Inout_ AutomationLane& lane,
        _In_ LaneLineShape shape,
        _In_ int64_t fromTick,
        _In_ uint32_t fromValue,
        _In_ int64_t toTick,
        _In_ uint32_t toValue,
        _In_ int64_t spacingTicks);

    // The length of one cycle at this rate. Bars are the bars of the meter where the span starts.
    int64_t LaneFillCycleTicks(_In_ std::vector<MeterChange> const& meter, _In_ int64_t atTick, _In_ LaneFillRate rate) noexcept;

    struct LaneFillSettings
    {
        LaneFillShape Shape{ LaneFillShape::Sine };
        int64_t CycleTicks{ TicksPerQuarterNote * 4 };

        // The values at the bottom and the top of the wave. Low above high turns it upside down.
        uint32_t Low{ 0 };
        uint32_t High{ 0xFFFFFFFFu };

        // Where in its cycle the wave starts, 0 to 1.
        double Phase{ 0.0 };

        // The same seed gives the same random steps.
        uint32_t Seed{ 1 };

        int64_t SpacingTicks{ LaneShapeGridTicks };
    };

    // The value a fill shape has at a point in its cycle, 0 to 1, from the LFO waves MIDI Glass
    // and MIDI Patchbay share. Random steps have no shape of their own and give the middle.
    double LaneFillWaveAt(_In_ LaneFillShape shape, _In_ double phase) noexcept;

    // The points of a shape filled from one tick to another. A sine is sampled; a triangle and the
    // saws are written as their corners; a square and random steps are hold points. A program
    // lane gets held steps for every shape. Empty when the span is empty or it would take more
    // than LaneFillMaximumPoints.
    std::vector<LanePoint> LaneFillPoints(
        _In_ LaneTarget target,
        _In_ LaneFillSettings const& settings,
        _In_ int64_t fromTick,
        _In_ int64_t toTick);

    // Replaces the points from fromTick up to toTick with the shape. Before and after the span
    // the lane is left as it was: the value it had at fromTick and at toTick is kept with a jump
    // at each end when it needs one. False, with the lane untouched, when there's nothing to fill.
    bool ApplyLaneFill(
        _Inout_ AutomationLane& lane,
        _In_ LaneFillSettings const& settings,
        _In_ int64_t fromTick,
        _In_ int64_t toTick);
}
