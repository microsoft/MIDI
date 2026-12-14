// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveTempo.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    namespace
    {
        double ClampTempo(_In_ double beatsPerMinute) noexcept
        {
            return std::isfinite(beatsPerMinute) ? std::clamp(beatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute) : 120.0;
        }

        // The last point at or before a place, or -1.
        ptrdiff_t PointIndexAt(_In_ LiveTempo const& live, _In_ int64_t unwrapped) noexcept
        {
            auto const found = std::upper_bound(live.Points.begin(), live.Points.end(), unwrapped,
                [](int64_t value, LiveTempoPoint const& point) { return value < point.AtUnwrapped; });

            return std::distance(live.Points.begin(), found) - 1;
        }

        // The song's point a tick is in, counting the first as starting at 0, or -1 when there's none.
        ptrdiff_t SongIndexAt(_In_ std::vector<TempoPoint> const& song, _In_ int64_t tick) noexcept
        {
            if (song.empty())
            {
                return -1;
            }

            auto const found = std::upper_bound(song.begin() + 1, song.end(), tick,
                [](int64_t value, TempoPoint const& point) { return value < point.Tick; });

            return std::distance(song.begin(), found) - 1;
        }
    }

    _Use_decl_annotations_
    TempoScale MakeTempoScale(int32_t percent) noexcept
    {
        return TempoScale{ std::clamp(percent, MinimumTempoScalePercent, MaximumTempoScalePercent) };
    }

    _Use_decl_annotations_
    TempoScale SteppedTempoScale(TempoScale from, int32_t steps) noexcept
    {
        auto const step = TempoScaleStepPercent;
        auto const percent = MakeTempoScale(from.Percent).Percent;

        if (steps == 0)
        {
            return TempoScale{ percent };
        }

        // Off the steps, the first step lands on the next one in that direction.
        auto const below = percent / step * step;
        auto const on = below == percent;
        auto const first = steps > 0 ? below + step : (on ? below - step : below);

        // Far past the ends is the end, and the arithmetic can't overflow.
        auto const taken = static_cast<int64_t>(steps > 0 ? steps : -static_cast<int64_t>(steps)) - 1;
        auto const moved = static_cast<int32_t>(std::min<int64_t>(taken, MaximumTempoScalePercent)) * step;

        return MakeTempoScale(steps > 0 ? first + moved : first - moved);
    }

    _Use_decl_annotations_
    double TempoScaleFactor(TempoScale scale) noexcept
    {
        return static_cast<double>(MakeTempoScale(scale.Percent).Percent) / static_cast<double>(NormalTempoScalePercent);
    }

    _Use_decl_annotations_
    TempoScale LiveTempoScaleAt(LiveTempo const& live, int64_t unwrapped) noexcept
    {
        auto scale = live.BaseScale;

        for (auto const& change : live.ScaleChanges)
        {
            if (change.AtUnwrapped > unwrapped)
            {
                break;
            }

            scale = change.Scale;
        }

        return scale;
    }

    _Use_decl_annotations_
    TempoScale LiveTempoScaleWanted(LiveTempo const& live) noexcept
    {
        return live.ScaleChanges.empty() ? live.BaseScale : live.ScaleChanges.back().Scale;
    }

    _Use_decl_annotations_
    std::optional<double> LiveBaseTempoAt(LiveTempo const& live, int64_t unwrapped) noexcept
    {
        auto const index = PointIndexAt(live, unwrapped);

        if (index < 0)
        {
            return std::nullopt;
        }

        auto const& point = live.Points[static_cast<size_t>(index)];

        if (point.FollowSong)
        {
            return std::nullopt;
        }

        auto const next = static_cast<size_t>(index) + 1;

        if (point.RampToNext && next < live.Points.size() && !live.Points[next].FollowSong)
        {
            auto const& end = live.Points[next];
            auto const length = static_cast<double>(end.AtUnwrapped - point.AtUnwrapped);

            if (length > 0)
            {
                auto const fraction = static_cast<double>(unwrapped - point.AtUnwrapped) / length;
                return point.BeatsPerMinute + (end.BeatsPerMinute - point.BeatsPerMinute) * fraction;
            }
        }

        return point.BeatsPerMinute;
    }

    _Use_decl_annotations_
    bool HasLiveTempoFrom(LiveTempo const& live, int64_t unwrapped) noexcept
    {
        if (LiveBaseTempoAt(live, unwrapped).has_value())
        {
            return true;
        }

        return std::any_of(live.Points.begin(), live.Points.end(), [unwrapped](LiveTempoPoint const& point)
        {
            return point.AtUnwrapped > unwrapped && !point.FollowSong;
        });
    }

    _Use_decl_annotations_
    std::optional<LiveTempoPoint> LastLiveTempoTarget(LiveTempo const& live) noexcept
    {
        if (live.Points.empty() || live.Points.back().FollowSong)
        {
            return std::nullopt;
        }

        return live.Points.back();
    }

    _Use_decl_annotations_
    void SetLiveTempoScale(LiveTempo& live, int64_t atUnwrapped, TempoScale scale)
    {
        std::erase_if(live.ScaleChanges, [atUnwrapped](TempoScaleChange const& change) { return change.AtUnwrapped >= atUnwrapped; });

        if (LiveTempoScaleAt(live, atUnwrapped) != scale)
        {
            live.ScaleChanges.push_back(TempoScaleChange{ atUnwrapped, scale });
        }
    }

    _Use_decl_annotations_
    void AddLiveTempoRamp(LiveTempo& live, int64_t startUnwrapped, int64_t endUnwrapped, double fromBeatsPerMinute, double toBeatsPerMinute)
    {
        std::erase_if(live.Points, [startUnwrapped](LiveTempoPoint const& point) { return point.AtUnwrapped >= startUnwrapped; });

        auto const from = ClampTempo(fromBeatsPerMinute);
        auto const to = ClampTempo(toBeatsPerMinute);

        if (endUnwrapped > startUnwrapped && std::abs(from - to) > 1e-9)
        {
            live.Points.push_back(LiveTempoPoint{ startUnwrapped, from, true, false });
            live.Points.push_back(LiveTempoPoint{ endUnwrapped, to, false, false });
        }
        else
        {
            live.Points.push_back(LiveTempoPoint{ startUnwrapped, to, false, false });
        }
    }

    _Use_decl_annotations_
    void ReturnToSongTempo(LiveTempo& live, int64_t atUnwrapped)
    {
        // A ramp under way there stops where it has got to, rather than jumping back to its start.
        auto const reached = LiveBaseTempoAt(live, atUnwrapped);

        std::erase_if(live.Points, [atUnwrapped](LiveTempoPoint const& point) { return point.AtUnwrapped >= atUnwrapped; });

        if (!live.Points.empty() && live.Points.back().RampToNext && reached.has_value())
        {
            live.Points.push_back(LiveTempoPoint{ atUnwrapped, *reached, false, false });
        }

        if (!live.Points.empty() && !live.Points.back().FollowSong)
        {
            live.Points.push_back(LiveTempoPoint{ atUnwrapped, 0.0, false, true });
        }
    }

    _Use_decl_annotations_
    void ShiftLiveTempo(LiveTempo& live, int64_t fromUnwrapped, int64_t toUnwrapped)
    {
        auto const distance = toUnwrapped - fromUnwrapped;

        LiveTempo shifted{};
        shifted.BaseScale = LiveTempoScaleAt(live, fromUnwrapped);

        for (auto const& change : live.ScaleChanges)
        {
            if (change.AtUnwrapped > fromUnwrapped)
            {
                shifted.ScaleChanges.push_back(TempoScaleChange{ change.AtUnwrapped + distance, change.Scale });
            }
        }

        if (auto const value = LiveBaseTempoAt(live, fromUnwrapped); value.has_value())
        {
            auto const index = static_cast<size_t>(PointIndexAt(live, fromUnwrapped));
            auto const ramping = live.Points[index].RampToNext && index + 1 < live.Points.size() && !live.Points[index + 1].FollowSong;
            shifted.Points.push_back(LiveTempoPoint{ toUnwrapped, *value, ramping, false });
        }

        for (auto const& point : live.Points)
        {
            if (point.AtUnwrapped > fromUnwrapped && !(shifted.Points.empty() && point.FollowSong))
            {
                auto moved = point;
                moved.AtUnwrapped += distance;
                shifted.Points.push_back(moved);
            }
        }

        live = std::move(shifted);
    }

    _Use_decl_annotations_
    void ClearLiveTempo(LiveTempo& live)
    {
        live.BaseScale = LiveTempoScaleWanted(live);
        live.ScaleChanges.clear();
        live.Points.clear();
    }

    _Use_decl_annotations_
    std::vector<TempoPoint> LiveTempoMap(std::vector<TempoPoint> const& song, LiveTempo const& live, int64_t startTick, int64_t startUnwrapped)
    {
        TempoMap const songMap{ song };
        auto const toTick = [startTick, startUnwrapped](int64_t unwrapped) { return unwrapped - startUnwrapped + startTick; };
        auto const toUnwrapped = [startTick, startUnwrapped](int64_t tick) { return tick - startTick + startUnwrapped; };

        // Where the tempo can change course: the song's points, the live ones and each change of scale.
        std::vector<int64_t> breaks{ 0 };

        for (size_t i = 1; i < song.size(); ++i)
        {
            breaks.push_back(song[i].Tick);
        }

        for (auto const& point : live.Points)
        {
            breaks.push_back(toTick(point.AtUnwrapped));
        }

        for (auto const& change : live.ScaleChanges)
        {
            breaks.push_back(toTick(change.AtUnwrapped));
        }

        std::erase_if(breaks, [](int64_t tick) { return tick < 0; });
        std::sort(breaks.begin(), breaks.end());
        breaks.erase(std::unique(breaks.begin(), breaks.end()), breaks.end());

        // The tempo heard at a tick, and whether it ramps from there to the next break.
        struct Value
        {
            double BeatsPerMinute{ 120.0 };
            bool Ramps{ false };
        };

        auto const valueAt = [&](int64_t tick)
        {
            auto const unwrapped = toUnwrapped(tick);
            auto const factor = TempoScaleFactor(LiveTempoScaleAt(live, unwrapped));

            Value value{};

            if (auto const base = LiveBaseTempoAt(live, unwrapped); base.has_value())
            {
                auto const index = static_cast<size_t>(PointIndexAt(live, unwrapped));
                value.BeatsPerMinute = *base;
                value.Ramps = live.Points[index].RampToNext && index + 1 < live.Points.size() && !live.Points[index + 1].FollowSong;
            }
            else
            {
                auto const index = SongIndexAt(song, tick);
                value.BeatsPerMinute = songMap.BeatsPerMinuteAtTick(tick);
                value.Ramps = index >= 0 && song[static_cast<size_t>(index)].RampToNext && static_cast<size_t>(index) + 1 < song.size();
            }

            value.BeatsPerMinute = ClampTempo(value.BeatsPerMinute * factor);
            return value;
        };

        std::vector<TempoPoint> map{};
        map.reserve(breaks.size() + 4);

        for (size_t i = 0; i < breaks.size(); ++i)
        {
            auto const tick = breaks[i];
            auto const value = valueAt(tick);

            if (i + 1 == breaks.size() || !value.Ramps)
            {
                map.push_back(TempoPoint{ tick, value.BeatsPerMinute, false });
                continue;
            }

            // A ramp ends at the next point's tempo. When the next break starts somewhere else,
            // such as a change of scale part way through, it ends a tick early at the ramp's own.
            auto const next = breaks[i + 1];

            if (next - 1 <= tick)
            {
                map.push_back(TempoPoint{ tick, value.BeatsPerMinute, false });
                continue;
            }

            auto const last = valueAt(next - 1).BeatsPerMinute;
            auto const reaches = value.BeatsPerMinute + (last - value.BeatsPerMinute) * static_cast<double>(next - tick) / static_cast<double>(next - 1 - tick);

            map.push_back(TempoPoint{ tick, value.BeatsPerMinute, true });

            if (std::abs(reaches - valueAt(next).BeatsPerMinute) > 1e-6)
            {
                map.push_back(TempoPoint{ next - 1, last, false });
            }
        }

        return map;
    }

    _Use_decl_annotations_
    int64_t TempoRampLength(std::vector<MeterChange> const& meter, int64_t startTick, int32_t bars) noexcept
    {
        auto const count = std::clamp(bars, MinimumTempoRampBars, MaximumTempoRampBars);

        if (meter.empty())
        {
            return std::max<int64_t>(1, TicksPerBar(MeterChange{}) * count);
        }

        auto const bar = BarPositionAtTick(meter, std::max<int64_t>(0, startTick)).Bar;
        return std::max<int64_t>(1, TickAtBar(meter, bar + count) - startTick);
    }

    _Use_decl_annotations_
    void WriteTempoRamp(std::vector<TempoPoint>& tempo, int64_t startTick, int64_t endTick, double fromBeatsPerMinute, double toBeatsPerMinute)
    {
        startTick = std::max<int64_t>(0, startTick);
        auto const from = ClampTempo(fromBeatsPerMinute);
        auto const to = ClampTempo(toBeatsPerMinute);

        if (endTick <= startTick)
        {
            std::erase_if(tempo, [startTick](TempoPoint const& point) { return point.Tick == startTick; });
            tempo.push_back(TempoPoint{ startTick, to, false });
        }
        else
        {
            std::erase_if(tempo, [startTick, endTick](TempoPoint const& point) { return point.Tick >= startTick && point.Tick <= endTick; });
            tempo.push_back(TempoPoint{ startTick, from, std::abs(from - to) > 1e-9 });
            tempo.push_back(TempoPoint{ endTick, to, false });
        }

        std::sort(tempo.begin(), tempo.end(), [](TempoPoint const& x, TempoPoint const& y) { return x.Tick < y.Tick; });
    }
}
