// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LaneShapes.h"
#include "LfoWave.h"
#include "SequenceEdits.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace midisequencer
{
    namespace
    {
        // A wave read this far before a jump gives the value it reached, not the one it jumps to.
        constexpr double JustBefore = 1e-9;

        uint32_t ToValue(double value) noexcept
        {
            if (!std::isfinite(value))
            {
                return 0;
            }

            return static_cast<uint32_t>(std::clamp<long long>(std::llround(value), 0, 0xFFFFFFFFLL));
        }

        uint32_t Between(uint32_t low, uint32_t high, double fraction) noexcept
        {
            return ToValue(static_cast<double>(low) + (static_cast<double>(high) - static_cast<double>(low)) * fraction);
        }

        // A held step, unless it repeats the value before it. A step at the same tick as the one
        // before takes its place.
        void AppendStep(std::vector<LanePoint>& points, int64_t tick, uint32_t value)
        {
            if (!points.empty() && points.back().Tick == tick)
            {
                points.pop_back();
            }

            if (!points.empty() && points.back().Value == value)
            {
                return;
            }

            points.push_back(LanePoint{ tick, value, true });
        }

        // No more than LaneShapeMaximumPoints across the span, whatever the caller asked for.
        int64_t BoundedSpacing(int64_t spanTicks, int64_t spacingTicks) noexcept
        {
            constexpr auto intervals = static_cast<int64_t>(LaneShapeMaximumPoints - 1);
            auto spacing = std::max<int64_t>(spacingTicks, 1);

            if (spanTicks > spacing * intervals)
            {
                spacing = (spanTicks + intervals - 1) / intervals;
            }

            return spacing;
        }

        midiapp::LfoWave WaveOf(LaneFillShape shape) noexcept
        {
            switch (shape)
            {
            case LaneFillShape::Triangle: return midiapp::LfoWave::Triangle;
            case LaneFillShape::SawUp: return midiapp::LfoWave::RampUp;
            case LaneFillShape::SawDown: return midiapp::LfoWave::RampDown;
            case LaneFillShape::Square: return midiapp::LfoWave::Square;
            default: return midiapp::LfoWave::Sine;
            }
        }

        // A tick inside the span where the wave reaches a phase, and that phase exactly.
        struct PhaseTick
        {
            int64_t Tick{ 0 };
            double Phase{ 0.0 };
        };

        // Every tick strictly inside the span where the phase is offset + k * step, in order.
        // Stops one past the limit, so the caller can tell the fill is too dense.
        std::vector<PhaseTick> PhaseTicks(int64_t fromTick, int64_t toTick, double cycleTicks, double startPhase, double step, double offset)
        {
            std::vector<PhaseTick> found{};

            for (auto k = std::floor((startPhase - offset) / step); found.size() <= LaneFillMaximumPoints; k += 1.0)
            {
                auto const phase = offset + k * step;

                if (phase <= startPhase)
                {
                    continue;
                }

                auto const tick = static_cast<int64_t>(std::llround(static_cast<double>(fromTick) + (phase - startPhase) * cycleTicks));

                if (tick >= toTick)
                {
                    break;
                }

                if (tick > fromTick && (found.empty() || tick > found.back().Tick))
                {
                    found.push_back(PhaseTick{ tick, phase });
                }
            }

            return found;
        }
    }

    _Use_decl_annotations_
    double LaneLineShapeAt(LaneLineShape shape, double fraction) noexcept
    {
        auto const t = std::isfinite(fraction) ? std::clamp(fraction, 0.0, 1.0) : 0.0;

        // The ends are exact, whatever the rounding in between.
        if (t <= 0.0)
        {
            return 0.0;
        }

        if (t >= 1.0)
        {
            return 1.0;
        }

        switch (shape)
        {
        case LaneLineShape::EaseIn: return t * t;
        case LaneLineShape::EaseOut: return 1.0 - (1.0 - t) * (1.0 - t);
        case LaneLineShape::SCurve: return t * t * (3.0 - 2.0 * t);
        case LaneLineShape::Exponential: return (std::exp2(10.0 * t) - 1.0) / 1023.0;
        default: return t;
        }
    }

    _Use_decl_annotations_
    int64_t LaneShapeSpacingTicks(int64_t spanTicks, int64_t destinationStepTicks) noexcept
    {
        return BoundedSpacing(std::max<int64_t>(spanTicks, 0), std::max(LaneShapeGridTicks, destinationStepTicks));
    }

    _Use_decl_annotations_
    uint32_t LaneSteppedValue(uint32_t value) noexcept
    {
        return ScaleUp(ScaleDown(value, 32, 7), 7, 32);
    }

    _Use_decl_annotations_
    std::vector<LanePoint> LaneLinePoints(
        LaneTarget target,
        LaneLineShape shape,
        int64_t fromTick,
        uint32_t fromValue,
        int64_t toTick,
        uint32_t toValue,
        int64_t spacingTicks)
    {
        if (toTick < fromTick)
        {
            std::swap(fromTick, toTick);
            std::swap(fromValue, toValue);
        }

        auto const stepped = target == LaneTarget::Program;

        if (fromTick == toTick)
        {
            return { LanePoint{ toTick, stepped ? LaneSteppedValue(toValue) : toValue, stepped } };
        }

        if (!stepped && shape == LaneLineShape::Straight)
        {
            return { LanePoint{ fromTick, fromValue, false }, LanePoint{ toTick, toValue, false } };
        }

        auto const span = toTick - fromTick;
        auto const spacing = BoundedSpacing(span, spacingTicks);

        std::vector<LanePoint> points{};
        points.reserve(static_cast<size_t>(span / spacing) + 2);

        for (auto tick = fromTick; tick < toTick; tick += spacing)
        {
            auto const fraction = static_cast<double>(tick - fromTick) / static_cast<double>(span);
            auto const value = Between(fromValue, toValue, LaneLineShapeAt(shape, fraction));

            if (stepped)
            {
                AppendStep(points, tick, LaneSteppedValue(value));
            }
            else
            {
                points.push_back(LanePoint{ tick, value, false });
            }
        }

        if (stepped)
        {
            AppendStep(points, toTick, LaneSteppedValue(toValue));
        }
        else
        {
            points.push_back(LanePoint{ toTick, toValue, false });
        }

        return points;
    }

    _Use_decl_annotations_
    void ApplyLaneLine(
        AutomationLane& lane,
        LaneLineShape shape,
        int64_t fromTick,
        uint32_t fromValue,
        int64_t toTick,
        uint32_t toValue,
        int64_t spacingTicks)
    {
        auto const points = LaneLinePoints(lane.Target, shape, fromTick, fromValue, toTick, toValue, spacingTicks);
        ReplaceLanePoints(lane, std::min(fromTick, toTick), std::max(fromTick, toTick), points);
    }

    _Use_decl_annotations_
    int64_t LaneFillCycleTicks(std::vector<MeterChange> const& meter, int64_t atTick, LaneFillRate rate) noexcept
    {
        auto const bar = std::max<int64_t>(TicksPerBar(MeterAtTick(meter, atTick)), 1);

        switch (rate)
        {
        case LaneFillRate::FourBars: return bar * 4;
        case LaneFillRate::TwoBars: return bar * 2;
        case LaneFillRate::OneBar: return bar;
        case LaneFillRate::Half: return TicksPerQuarterNote * 2;
        case LaneFillRate::Quarter: return TicksPerQuarterNote;
        case LaneFillRate::Eighth: return TicksPerQuarterNote / 2;
        case LaneFillRate::Sixteenth: return TicksPerQuarterNote / 4;
        default: return bar;
        }
    }

    _Use_decl_annotations_
    double LaneFillWaveAt(LaneFillShape shape, double phase) noexcept
    {
        if (shape == LaneFillShape::RandomSteps)
        {
            return 0.5;
        }

        return midiapp::LfoWaveAt(WaveOf(shape), phase);
    }

    _Use_decl_annotations_
    std::vector<LanePoint> LaneFillPoints(LaneTarget target, LaneFillSettings const& settings, int64_t fromTick, int64_t toTick)
    {
        if (toTick <= fromTick)
        {
            return {};
        }

        auto const cycle = static_cast<double>(std::max<int64_t>(settings.CycleTicks, 1));
        auto const startPhase = std::isfinite(settings.Phase) ? settings.Phase - std::floor(settings.Phase) : 0.0;
        auto const stepped = target == LaneTarget::Program;
        auto const shape = settings.Shape;

        auto const phaseAt = [&](int64_t tick) { return startPhase + static_cast<double>(tick - fromTick) / cycle; };
        auto const valueAt = [&](double phase) { return Between(settings.Low, settings.High, LaneFillWaveAt(shape, phase)); };

        std::vector<LanePoint> points{};

        auto const tooMany = [&points]() { return points.size() > LaneFillMaximumPoints; };

        // Square and random steps hold from one change to the next.
        if (shape == LaneFillShape::Square || shape == LaneFillShape::RandomSteps)
        {
            auto const random = shape == LaneFillShape::RandomSteps;
            auto const changes = PhaseTicks(fromTick, toTick, cycle, startPhase, random ? 1.0 : 0.5, 0.0);

            if (changes.size() + 1 > LaneFillMaximumPoints)
            {
                return {};
            }

            midiapp::LfoNoise noise{ settings.Seed };

            auto const add = [&](int64_t tick, double phase)
            {
                auto const value = random ? Between(settings.Low, settings.High, noise.Next(midiapp::LfoWave::WhiteNoise)) : valueAt(phase);

                if (stepped)
                {
                    AppendStep(points, tick, LaneSteppedValue(value));
                }
                else
                {
                    points.push_back(LanePoint{ tick, value, true });
                }
            };

            add(fromTick, startPhase);

            for (auto const& change : changes)
            {
                add(change.Tick, change.Phase);
            }

            return points;
        }

        // A program can only step, so every other shape is read every spacing and held.
        if (stepped)
        {
            auto const step = std::clamp<int64_t>(settings.SpacingTicks, 1, std::max<int64_t>(static_cast<int64_t>(cycle) / 16, 1));

            if ((toTick - fromTick) / step + 1 > static_cast<int64_t>(LaneFillMaximumPoints))
            {
                return {};
            }

            for (auto tick = fromTick; tick < toTick; tick += step)
            {
                AppendStep(points, tick, LaneSteppedValue(valueAt(phaseAt(tick))));
            }

            return points;
        }

        auto const endValue = valueAt(phaseAt(toTick) - JustBefore);

        if (shape == LaneFillShape::Sine)
        {
            auto const step = std::clamp<int64_t>(settings.SpacingTicks, 1, std::max<int64_t>(static_cast<int64_t>(cycle) / 16, 1));

            if ((toTick - fromTick) / step + 2 > static_cast<int64_t>(LaneFillMaximumPoints))
            {
                return {};
            }

            for (auto tick = fromTick; tick < toTick; tick += step)
            {
                points.push_back(LanePoint{ tick, valueAt(phaseAt(tick)), false });
            }
        }
        else if (shape == LaneFillShape::Triangle)
        {
            // Straight lines between the top and bottom corners.
            points.push_back(LanePoint{ fromTick, valueAt(startPhase), false });

            for (auto const& corner : PhaseTicks(fromTick, toTick, cycle, startPhase, 0.5, 0.25))
            {
                points.push_back(LanePoint{ corner.Tick, valueAt(corner.Phase), false });

                if (tooMany())
                {
                    return {};
                }
            }
        }
        else
        {
            // A saw ramps across each cycle and jumps back at the start of the next.
            points.push_back(LanePoint{ fromTick, valueAt(startPhase), false });

            for (auto const& start : PhaseTicks(fromTick, toTick, cycle, startPhase, 1.0, 0.0))
            {
                points.push_back(LanePoint{ start.Tick, valueAt(start.Phase - JustBefore), false });
                points.push_back(LanePoint{ start.Tick, valueAt(start.Phase), false });

                if (tooMany())
                {
                    return {};
                }
            }
        }

        points.push_back(LanePoint{ toTick, endValue, false });

        if (tooMany())
        {
            return {};
        }

        return points;
    }

    _Use_decl_annotations_
    bool ApplyLaneFill(AutomationLane& lane, LaneFillSettings const& settings, int64_t fromTick, int64_t toTick)
    {
        auto shape = LaneFillPoints(lane.Target, settings, fromTick, toTick);

        if (shape.empty())
        {
            return false;
        }

        auto const& old = lane.Points;
        auto const byTick = [](LanePoint const& point, int64_t tick) { return point.Tick < tick; };
        auto const firstInside = std::lower_bound(old.begin(), old.end(), fromTick, byTick);
        auto const firstAfter = std::lower_bound(firstInside, old.end(), toTick, byTick);

        std::vector<LanePoint> points{};
        points.reserve(old.size() + shape.size() + 2);
        points.insert(points.end(), old.begin(), firstInside);

        // A ramp running into the span still reaches the value it had at the start of it.
        if (firstInside != old.begin())
        {
            auto const index = static_cast<size_t>(firstInside - old.begin()) - 1;

            if (LaneRampsAfter(lane, index))
            {
                auto const& point = old[index];
                auto const& next = old[index + 1];
                auto const fraction = static_cast<double>(fromTick - point.Tick) / static_cast<double>(next.Tick - point.Tick);
                points.push_back(LanePoint{ fromTick, Between(point.Value, next.Value, std::min(fraction, 1.0)), false });
            }
        }

        // After the span, the lane goes back to what it was: from the value it had there, ramping
        // on or holding as it did.
        std::optional<LanePoint> restore{};

        if (!old.empty() && (firstAfter == old.end() || firstAfter->Tick != toTick))
        {
            auto const value = LaneValueAt(lane, toTick);
            auto ramps = false;

            if (firstAfter != old.begin())
            {
                ramps = LaneRampsAfter(lane, static_cast<size_t>(firstAfter - old.begin()) - 1);
            }

            if (value.has_value())
            {
                restore = LanePoint{ toTick, *value, !ramps };
            }
        }

        points.insert(points.end(), shape.begin(), shape.end());

        if (restore.has_value())
        {
            points.push_back(*restore);
        }

        points.insert(points.end(), firstAfter, old.end());
        lane.Points = std::move(points);

        return true;
    }
}
