// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ResponseCurve.h"

#include <algorithm>
#include <cmath>

namespace midiapp
{
    namespace
    {
        constexpr double Third = 1.0 / 3.0;
        constexpr double SevenBitFull = 127.0;

        double Clamp(_In_ double value, _In_ double low, _In_ double high) noexcept
        {
            // A NaN fails both comparisons and falls through to low.
            if (!(value >= low))
            {
                return low;
            }

            return value > high ? high : value;
        }

        double Unit(_In_ double value) noexcept
        {
            return Clamp(value, 0.0, 1.0);
        }

        // The slope of the line across each gap.
        void GapSlopes(
            _In_reads_(count) CurvePoint const* points,
            _In_ size_t count,
            _Out_writes_(MaximumCurvePoints) double* widths,
            _Out_writes_(MaximumCurvePoints) double* slopes) noexcept
        {
            for (size_t i = 0; i + 1 < count; ++i)
            {
                widths[i] = points[i + 1].In - points[i].In;
                slopes[i] = widths[i] > 1.0e-12 ? (points[i + 1].Out - points[i].Out) / widths[i] : 0.0;
            }
        }

        // The tangent at each smooth point is Fritsch and Butland's weighted harmonic mean of the two
        // slopes beside it, and zero at a peak or a valley. That is what keeps a smooth curve from
        // going past its own points. The ends take the slope of their only neighbor.
        void SmoothTangents(
            _In_reads_(count) CurvePoint const* points,
            _In_ size_t count,
            _Out_writes_(MaximumCurvePoints) double* tangents) noexcept
        {
            double widths[MaximumCurvePoints]{};
            double slopes[MaximumCurvePoints]{};

            std::fill(tangents, tangents + MaximumCurvePoints, 0.0);

            if (count < 2)
            {
                return;
            }

            GapSlopes(points, count, widths, slopes);

            tangents[0] = slopes[0];
            tangents[count - 1] = slopes[count - 2];

            for (size_t i = 1; i + 1 < count; ++i)
            {
                if (slopes[i - 1] * slopes[i] <= 0.0)
                {
                    tangents[i] = 0.0;
                    continue;
                }

                double const w1 = 2.0 * widths[i] + widths[i - 1];
                double const w2 = widths[i] + 2.0 * widths[i - 1];

                tangents[i] = (w1 + w2) / (w1 / slopes[i - 1] + w2 / slopes[i]);
            }
        }

        double BezierX(_In_ CurveBezier const& b, _In_ double t) noexcept
        {
            double const u = 1.0 - t;

            return u * u * u * b.X0 + 3.0 * u * u * t * b.X1 + 3.0 * u * t * t * b.X2 + t * t * t * b.X3;
        }

        double BezierY(_In_ CurveBezier const& b, _In_ double t) noexcept
        {
            double const u = 1.0 - t;

            return u * u * u * b.Y0 + 3.0 * u * u * t * b.Y1 + 3.0 * u * t * t * b.Y2 + t * t * t * b.Y3;
        }

        // The x of a piece only ever goes forward, so bisecting on t finds where it is at an input.
        double EvaluateSegments(
            _In_reads_(count) CurveBezier const* segments,
            _In_ size_t count,
            _In_ double input) noexcept
        {
            if (std::isnan(input))
            {
                return 0.0;
            }

            input = Unit(input);

            for (size_t i = 0; i < count; ++i)
            {
                CurveBezier const& b = segments[i];

                if (input >= b.X0 - 1.0e-9 && input <= b.X3 + 1.0e-9)
                {
                    double low = 0.0;
                    double high = 1.0;

                    for (int step = 0; step < 40; ++step)
                    {
                        double const middle = (low + high) / 2.0;

                        if (BezierX(b, middle) < input)
                        {
                            low = middle;
                        }
                        else
                        {
                            high = middle;
                        }
                    }

                    return Unit(BezierY(b, (low + high) / 2.0));
                }
            }

            return input;
        }
    }

    // ----------------------------------------------------------------- the points

    std::vector<CurvePoint> StraightCurve()
    {
        CurvePoint first{};
        first.In = 0.0;
        first.Out = 0.0;

        CurvePoint last{};
        last.In = 1.0;
        last.Out = 1.0;

        return { first, last };
    }

    _Use_decl_annotations_
    std::vector<CurvePoint> NormalizeCurve(std::vector<CurvePoint> points)
    {
        for (auto& point : points)
        {
            point.In = Unit(point.In);
            point.Out = Unit(point.Out);
        }

        if (points.empty())
        {
            return StraightCurve();
        }

        if (points.size() == 1)
        {
            // One point is a curve that gives one value.
            CurvePoint second = points[0];

            points[0].In = 0.0;
            second.In = 1.0;
            points.push_back(second);
        }

        std::stable_sort(points.begin(), points.end(), [](CurvePoint const& a, CurvePoint const& b)
            {
                return a.In < b.In;
            });

        points.front().In = 0.0;
        points.back().In = 1.0;

        // A point that is nearly on top of the one before it, or the last one, is dropped. The first
        // and last always stay.
        std::vector<CurvePoint> kept;
        kept.reserve(points.size());
        kept.push_back(points.front());

        for (size_t i = 1; i + 1 < points.size(); ++i)
        {
            if (kept.size() + 1 >= MaximumCurvePoints)
            {
                break;
            }

            if (points[i].In - kept.back().In >= MinimumCurveGap && 1.0 - points[i].In >= MinimumCurveGap)
            {
                kept.push_back(points[i]);
            }
        }

        kept.push_back(points.back());

        for (size_t i = 0; i < kept.size(); ++i)
        {
            CurvePoint& point = kept[i];

            if (point.Line != CurveLine::Handles)
            {
                point.LeftIn = point.LeftOut = point.RightIn = point.RightOut = 0.0;

                if (point.Line != CurveLine::Smooth)
                {
                    point.Line = CurveLine::Corner;
                }

                continue;
            }

            double const previousGap = i > 0 ? point.In - kept[i - 1].In : 0.0;
            double const nextGap = i + 1 < kept.size() ? kept[i + 1].In - point.In : 0.0;

            point.LeftIn = i > 0 ? Clamp(point.LeftIn, -previousGap, 0.0) : 0.0;
            point.RightIn = i + 1 < kept.size() ? Clamp(point.RightIn, 0.0, nextGap) : 0.0;

            point.LeftOut = i > 0 ? Clamp(point.LeftOut, -point.Out, 1.0 - point.Out) : 0.0;
            point.RightOut = i + 1 < kept.size() ? Clamp(point.RightOut, -point.Out, 1.0 - point.Out) : 0.0;
        }

        return kept;
    }

    _Use_decl_annotations_
    bool IsStraightCurve(std::vector<CurvePoint> const& points) noexcept
    {
        for (auto const& point : points)
        {
            if (point.Line == CurveLine::Handles || std::abs(point.In - point.Out) > 1.0e-9)
            {
                return false;
            }
        }

        return points.size() >= MinimumCurvePoints;
    }

    // ----------------------------------------------------------------- the shape

    _Use_decl_annotations_
    size_t BuildCurveSegments(
        CurvePoint const* points,
        size_t count,
        CurveSegment* segments) noexcept
    {
        if (count < MinimumCurvePoints)
        {
            return 0;
        }

        if (count > MaximumCurvePoints)
        {
            count = MaximumCurvePoints;
        }

        double tangents[MaximumCurvePoints]{};
        SmoothTangents(points, count, tangents);

        for (size_t i = 0; i + 1 < count; ++i)
        {
            CurvePoint const& a = points[i];
            CurvePoint const& b = points[i + 1];
            double const dx = b.In - a.In;

            double leaveIn = 0.0;
            double leaveOut = 0.0;
            double arriveIn = 0.0;
            double arriveOut = 0.0;

            if (a.Line == CurveLine::Smooth)
            {
                leaveIn = dx * Third;
                leaveOut = tangents[i] * dx * Third;
            }
            else if (a.Line == CurveLine::Handles)
            {
                leaveIn = Clamp(a.RightIn, 0.0, dx);
                leaveOut = a.RightOut;
            }

            if (b.Line == CurveLine::Smooth)
            {
                arriveIn = -dx * Third;
                arriveOut = -tangents[i + 1] * dx * Third;
            }
            else if (b.Line == CurveLine::Handles)
            {
                arriveIn = Clamp(b.LeftIn, -dx, 0.0);
                arriveOut = b.LeftOut;
            }

            // The two handles may not cross, or the curve could double back on itself.
            if (leaveIn > dx + arriveIn)
            {
                double const middle = (leaveIn + dx + arriveIn) / 2.0;

                leaveIn = middle;
                arriveIn = middle - dx;
            }

            CurveSegment& segment = segments[i];

            segment.Bezier.X0 = a.In;
            segment.Bezier.Y0 = a.Out;
            segment.Bezier.X1 = a.In + leaveIn;
            segment.Bezier.Y1 = Unit(a.Out + leaveOut);
            segment.Bezier.X2 = b.In + arriveIn;
            segment.Bezier.Y2 = Unit(b.Out + arriveOut);
            segment.Bezier.X3 = b.In;
            segment.Bezier.Y3 = b.Out;

            segment.LeaveIn = segment.Bezier.X1 - segment.Bezier.X0;
            segment.LeaveOut = segment.Bezier.Y1 - segment.Bezier.Y0;
            segment.ArriveIn = segment.Bezier.X2 - segment.Bezier.X3;
            segment.ArriveOut = segment.Bezier.Y2 - segment.Bezier.Y3;
        }

        return count - 1;
    }

    _Use_decl_annotations_
    CompiledCurve CompileCurve(CurvePoint const* points, size_t count, bool withSevenBitTable) noexcept
    {
        CompiledCurve compiled{};
        CurveSegment segments[MaximumCurveSegments]{};

        compiled.SegmentCount = BuildCurveSegments(points, count, segments);

        for (size_t i = 0; i < compiled.SegmentCount; ++i)
        {
            compiled.Segments[i] = segments[i].Bezier;
        }

        if (withSevenBitTable)
        {
            for (size_t step = 0; step < CurveSevenBitSteps; ++step)
            {
                double const out = compiled.Evaluate(static_cast<double>(step) / SevenBitFull);

                compiled.SevenBit[step] = static_cast<uint8_t>(std::lround(out * SevenBitFull));
            }

            compiled.HasSevenBitTable = true;
        }

        return compiled;
    }

    _Use_decl_annotations_
    CompiledCurve CompileCurve(std::vector<CurvePoint> const& points, bool withSevenBitTable) noexcept
    {
        return CompileCurve(points.data(), points.size(), withSevenBitTable);
    }

    _Use_decl_annotations_
    double CompiledCurve::Evaluate(double input) const noexcept
    {
        return EvaluateSegments(Segments.data(), SegmentCount, input);
    }

    _Use_decl_annotations_
    uint8_t CompiledCurve::MapSevenBit(uint8_t value) const noexcept
    {
        value &= 0x7F;

        if (HasSevenBitTable)
        {
            return SevenBit[value];
        }

        return static_cast<uint8_t>(std::lround(Evaluate(static_cast<double>(value) / SevenBitFull) * SevenBitFull));
    }

    _Use_decl_annotations_
    double EvaluateCurve(std::vector<CurvePoint> const& points, double input) noexcept
    {
        CurveSegment segments[MaximumCurveSegments]{};
        CurveBezier beziers[MaximumCurveSegments]{};

        size_t const count = BuildCurveSegments(points.data(), points.size(), segments);

        for (size_t i = 0; i < count; ++i)
        {
            beziers[i] = segments[i].Bezier;
        }

        return EvaluateSegments(beziers, count, input);
    }

    _Use_decl_annotations_
    double SnapToSevenBitStep(double fraction) noexcept
    {
        return std::round(Unit(fraction) * SevenBitFull) / SevenBitFull;
    }

    // ----------------------------------------------------------------- the starting shapes

    _Use_decl_annotations_
    std::vector<CurvePoint> CurvePresetPoints(CurvePreset preset)
    {
        auto corner = [](double in, double out)
            {
                CurvePoint point{};
                point.In = in;
                point.Out = out;
                return point;
            };

        auto handled = [](double in, double out, double leftIn, double leftOut, double rightIn, double rightOut)
            {
                CurvePoint point{};
                point.In = in;
                point.Out = out;
                point.Line = CurveLine::Handles;
                point.LeftIn = leftIn;
                point.LeftOut = leftOut;
                point.RightIn = rightIn;
                point.RightOut = rightOut;
                return point;
            };

        constexpr double step = 1.0 / SevenBitFull;

        switch (preset)
        {
        case CurvePreset::HeavierTouch:
            // The two inner handles make a cubic that is exactly out = in squared.
            return NormalizeCurve({ handled(0, 0, 0, 0, Third, 0), handled(1, 1, -Third, -2 * Third, 0, 0) });

        case CurvePreset::LighterTouch:
            // And this pair makes out the square root of in.
            return NormalizeCurve({ handled(0, 0, 0, 0, 0, Third), handled(1, 1, -2 * Third, -Third, 0, 0) });

        case CurvePreset::SCurve:
            return NormalizeCurve({ handled(0, 0, 0, 0, 40 * step, 0), handled(1, 1, -40 * step, 0, 0, 0) });

        case CurvePreset::Invert:
            return NormalizeCurve({ corner(0, 1), corner(1, 0) });

        case CurvePreset::NarrowRange:
            return NormalizeCurve({ corner(0, 40 * step), corner(1, 100 * step) });

        case CurvePreset::WiderRange:
            return NormalizeCurve({ corner(0, 0), corner(32 * step, 10 * step), corner(96 * step, 117 * step), corner(1, 1) });

        case CurvePreset::Fixed:
            return NormalizeCurve({ corner(0, 100 * step), corner(1, 100 * step) });

        case CurvePreset::TrimTheEnds:
            return NormalizeCurve({ corner(0, 0), corner(10 * step, 0), corner(117 * step, 1), corner(1, 1) });

        case CurvePreset::SwitchAtHalfway:
            return NormalizeCurve({ corner(0, 0), corner(63 * step, 0), corner(64 * step, 1), corner(1, 1) });

        case CurvePreset::Straight:
        default:
            return StraightCurve();
        }
    }

    // ----------------------------------------------------------------- editing

    _Use_decl_annotations_
    int32_t InsertCurvePoint(std::vector<CurvePoint>& points, double input, double output)
    {
        input = Unit(input);

        if (points.size() >= MaximumCurvePoints)
        {
            return -1;
        }

        size_t at = 0;

        while (at < points.size() && points[at].In < input)
        {
            ++at;
        }

        // Too close to the point on either side.
        if (at < points.size() && points[at].In - input < MinimumCurveGap)
        {
            return -1;
        }

        if (at > 0 && input - points[at - 1].In < MinimumCurveGap)
        {
            return -1;
        }

        // Not before the first or after the last: those two stay at the edges.
        if (at == 0 || at >= points.size())
        {
            return -1;
        }

        CurvePoint added{};
        added.In = input;
        added.Out = Unit(output);

        points.insert(points.begin() + static_cast<std::ptrdiff_t>(at), added);
        points = NormalizeCurve(std::move(points));

        return static_cast<int32_t>(at);
    }

    _Use_decl_annotations_
    int32_t InsertCurvePointOnCurve(std::vector<CurvePoint>& points, double input)
    {
        return InsertCurvePoint(points, input, EvaluateCurve(points, input));
    }

    _Use_decl_annotations_
    bool RemoveCurvePoint(std::vector<CurvePoint>& points, size_t index)
    {
        if (points.size() <= MinimumCurvePoints || index == 0 || index + 1 >= points.size())
        {
            return false;
        }

        points.erase(points.begin() + static_cast<std::ptrdiff_t>(index));
        points = NormalizeCurve(std::move(points));

        return true;
    }

    _Use_decl_annotations_
    bool MoveCurvePoint(
        std::vector<CurvePoint>& points,
        size_t index,
        double input,
        double output,
        bool snapToSevenBitSteps)
    {
        if (index >= points.size())
        {
            return false;
        }

        CurvePoint const before = points[index];
        bool const isEnd = index == 0 || index + 1 == points.size();

        double newIn = before.In;
        double newOut = Unit(output);

        if (snapToSevenBitSteps)
        {
            newOut = SnapToSevenBitStep(newOut);
        }

        if (!isEnd)
        {
            newIn = Unit(input);

            if (snapToSevenBitSteps)
            {
                newIn = SnapToSevenBitStep(newIn);
            }

            // Stay a little way from both neighbors.
            double const low = points[index - 1].In + MinimumCurveGap;
            double const high = points[index + 1].In - MinimumCurveGap;

            if (low > high)
            {
                return false;
            }

            newIn = Clamp(newIn, low, high);
        }

        if (newIn == before.In && newOut == before.Out)
        {
            return false;
        }

        points[index].In = newIn;
        points[index].Out = newOut;
        points = NormalizeCurve(std::move(points));

        return true;
    }

    _Use_decl_annotations_
    void SetCurvePointLine(std::vector<CurvePoint>& points, size_t index, CurveLine line)
    {
        if (index >= points.size() || points[index].Line == line)
        {
            return;
        }

        if (line == CurveLine::Handles)
        {
            // Start the handles where the line already goes, so the shape doesn't change.
            CurveSegment segments[MaximumCurveSegments]{};
            size_t const count = BuildCurveSegments(points.data(), points.size(), segments);

            CurvePoint& point = points[index];

            point.LeftIn = point.LeftOut = point.RightIn = point.RightOut = 0.0;

            if (index > 0 && index - 1 < count)
            {
                point.LeftIn = segments[index - 1].ArriveIn;
                point.LeftOut = segments[index - 1].ArriveOut;
            }

            if (index < count)
            {
                point.RightIn = segments[index].LeaveIn;
                point.RightOut = segments[index].LeaveOut;
            }
        }

        points[index].Line = line;
        points = NormalizeCurve(std::move(points));
    }

    _Use_decl_annotations_
    bool MoveCurveHandle(
        std::vector<CurvePoint>& points,
        size_t index,
        CurveHandleSide side,
        double handleInput,
        double handleOutput)
    {
        if (index >= points.size() || points[index].Line != CurveLine::Handles)
        {
            return false;
        }

        if ((side == CurveHandleSide::Left && index == 0) || (side == CurveHandleSide::Right && index + 1 == points.size()))
        {
            return false;
        }

        CurvePoint const before = points[index];
        CurvePoint& point = points[index];

        if (side == CurveHandleSide::Left)
        {
            point.LeftIn = handleInput - point.In;
            point.LeftOut = handleOutput - point.Out;
        }
        else
        {
            point.RightIn = handleInput - point.In;
            point.RightOut = handleOutput - point.Out;
        }

        points = NormalizeCurve(std::move(points));

        return !(points[index] == before);
    }
}
