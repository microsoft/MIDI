// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A response curve: points, joined by straight lines, smooth bends or Bezier handles, that turn one
// value into another. MIDI Patchbay draws and runs them, and MIDI Sequencer is meant to use the same
// code later. Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.
//
// Every number here is a fraction of full scale, from 0 to 1, so one curve means the same thing for
// a 7-bit, 14-bit, 16-bit or 32-bit value. How a person sees a number (0-100, 0-127 or raw) is the
// job of the app, through the High-resolution values setting.
//
// A curve is a list of at least two points in order from left to right. The first point is always at
// input 0 and the last at input 1: they move up and down but not sideways, so the curve answers
// every input. A handle can't pass its neighboring point's input and no point or handle leaves the
// graph, so a curve is always a function and never needs clamping afterward.

#include <sal.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace midiapp
{
    // What the line does as it goes through a point.
    enum class CurveLine : int32_t
    {
        // Straight lines in and out, so the curve can turn sharply here.
        Corner = 0,

        // Bends gently through the point. The bend is worked out from the neighbors and never goes
        // past them, so a smooth curve can't overshoot its own points.
        Smooth = 1,

        // Two handles, one for each side, which the person drags by hand.
        Handles = 2,
    };

    constexpr size_t MinimumCurvePoints = 2;
    constexpr size_t MaximumCurvePoints = 32;
    constexpr size_t MaximumCurveSegments = MaximumCurvePoints - 1;

    // The closest two points may sit, as a fraction of full scale. One millionth is a hundredth of a
    // percent of a percent, the finest a patch file keeps.
    constexpr double MinimumCurveGap = 1.0e-6;

    // MIDI 1.0 carries 128 steps.
    constexpr size_t CurveSevenBitSteps = 128;

    struct CurvePoint
    {
        double In{ 0.0 };
        double Out{ 0.0 };

        CurveLine Line{ CurveLine::Corner };

        // The two handles, as offsets from the point. Used only when Line is Handles. The left one
        // reaches back toward the point before, the right one forward toward the next.
        double LeftIn{ 0.0 };
        double LeftOut{ 0.0 };
        double RightIn{ 0.0 };
        double RightOut{ 0.0 };

        bool operator==(CurvePoint const&) const noexcept = default;
    };

    // Which side of a point a handle is on.
    enum class CurveHandleSide : int32_t
    {
        Left = 0,
        Right = 1,
    };

    // Makes any list of points into a usable curve. Values are clamped to the graph, the points are
    // put in order, a point too close to the one before it is dropped, the first and last points go to
    // the edges, handles are held to their limits, and a list that is too short or too long is
    // repaired. Offsets of a point that isn't set to Handles are zeroed. Always returns a valid curve.
    std::vector<CurvePoint> NormalizeCurve(_In_ std::vector<CurvePoint> points);

    // Out = in.
    std::vector<CurvePoint> StraightCurve();

    // True when the curve gives back what it is given: every point on the diagonal and no handles.
    bool IsStraightCurve(_In_ std::vector<CurvePoint> const& points) noexcept;

    // One cubic Bezier for each gap between two points.
    struct CurveBezier
    {
        double X0{ 0.0 };
        double Y0{ 0.0 };
        double X1{ 0.0 };
        double Y1{ 0.0 };
        double X2{ 0.0 };
        double Y2{ 0.0 };
        double X3{ 0.0 };
        double Y3{ 0.0 };
    };

    struct CurveSegment
    {
        CurveBezier Bezier{};

        // What the line does leaving the first point and arriving at the second, as offsets.
        double LeaveIn{ 0.0 };
        double LeaveOut{ 0.0 };
        double ArriveIn{ 0.0 };
        double ArriveOut{ 0.0 };
    };

    // Fills segments with one piece for each gap and returns how many. The points must be a curve
    // from NormalizeCurve. No allocation, so it is safe on the service callback thread.
    size_t BuildCurveSegments(
        _In_reads_(count) CurvePoint const* points,
        _In_ size_t count,
        _Out_writes_(MaximumCurveSegments) CurveSegment* segments) noexcept;

    // A curve ready to run. Plain data with no allocation: built when the curve is edited, never on
    // the way of a message, and only read afterward.
    struct CompiledCurve
    {
        size_t SegmentCount{ 0 };
        std::array<CurveBezier, MaximumCurveSegments> Segments{};

        // What each MIDI 1.0 step becomes, so a 7-bit value costs one lookup. Rounded to the nearest
        // step.
        bool HasSevenBitTable{ false };
        std::array<uint8_t, CurveSevenBitSteps> SevenBit{};

        // 0 to 1 in, 0 to 1 out.
        double Evaluate(_In_ double input) const noexcept;

        // Uses the table when there is one.
        uint8_t MapSevenBit(_In_ uint8_t value) const noexcept;
    };

    // withSevenBitTable costs 128 evaluations, which is for a curve that is going to run. Drawing
    // one doesn't need it.
    CompiledCurve CompileCurve(
        _In_reads_(count) CurvePoint const* points,
        _In_ size_t count,
        _In_ bool withSevenBitTable) noexcept;

    CompiledCurve CompileCurve(_In_ std::vector<CurvePoint> const& points, _In_ bool withSevenBitTable) noexcept;

    // What the curve gives for an input, worked out from the points.
    double EvaluateCurve(_In_ std::vector<CurvePoint> const& points, _In_ double input) noexcept;

    // The nearest MIDI 1.0 step, still as a fraction.
    double SnapToSevenBitStep(_In_ double fraction) noexcept;

    // ----------------------------------------------------------------- the starting shapes

    enum class CurvePreset : int32_t
    {
        Straight = 0,

        // in x in: soft playing gets softer.
        HeavierTouch = 1,

        // The square root of in: soft playing gets louder.
        LighterTouch = 2,

        SCurve = 3,

        // 1 - in.
        Invert = 4,

        // A smaller span: from 40 to 100 on the 0 to 127 scale.
        NarrowRange = 5,

        // More spread between soft and loud.
        WiderRange = 6,

        // One value for everything.
        Fixed = 7,

        // The middle is stretched to fill the whole range, for a pedal that doesn't reach the ends.
        TrimTheEnds = 8,

        // Off below the middle and on from the middle.
        SwitchAtHalfway = 9,
    };

    constexpr size_t CurvePresetCount = 10;

    // Every preset is an ordinary set of points. Nothing links back to the preset.
    std::vector<CurvePoint> CurvePresetPoints(_In_ CurvePreset preset);

    // ----------------------------------------------------------------- editing

    // These work on a curve that is already normalized and leave it normalized. The editor is only
    // the pointing, and everything that has to be right is here, where it can be tested.

    // Adds a corner at the input, on the line the curve already draws there unless out is given,
    // and returns its index. Returns -1 when the curve is full or a point is already that close.
    int32_t InsertCurvePoint(_Inout_ std::vector<CurvePoint>& points, _In_ double input, _In_ double output);
    int32_t InsertCurvePointOnCurve(_Inout_ std::vector<CurvePoint>& points, _In_ double input);

    // The first and last points can't be removed, and a curve keeps at least two points.
    bool RemoveCurvePoint(_Inout_ std::vector<CurvePoint>& points, _In_ size_t index);

    // Moves a point and keeps it between its neighbors. The end points only move up and down. With
    // snap, the point lands on a MIDI 1.0 step when it can. Returns false when it didn't move.
    bool MoveCurvePoint(
        _Inout_ std::vector<CurvePoint>& points,
        _In_ size_t index,
        _In_ double input,
        _In_ double output,
        _In_ bool snapToSevenBitSteps);

    // Changing to Handles puts the handles where the line already goes, so nothing jumps.
    void SetCurvePointLine(_Inout_ std::vector<CurvePoint>& points, _In_ size_t index, _In_ CurveLine line);

    // The handle is held between the point and its neighbor, and on the graph. The handle's own
    // position, not an offset: the same numbers a person sees on the graph.
    bool MoveCurveHandle(
        _Inout_ std::vector<CurvePoint>& points,
        _In_ size_t index,
        _In_ CurveHandleSide side,
        _In_ double handleInput,
        _In_ double handleOutput);
}
