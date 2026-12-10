// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "TransportSteps.h"

#include <algorithm>
#include <string>

namespace midisequencer
{
    _Use_decl_annotations_
    int64_t PreviousBarTick(std::vector<MeterChange> const& meter, int64_t tick) noexcept
    {
        tick = std::max<int64_t>(0, tick);

        auto const bar = BarPositionAtTick(meter, tick).Bar;
        auto const start = TickAtBar(meter, bar);

        if (tick > start)
        {
            return start;
        }

        return bar > 1 ? TickAtBar(meter, bar - 1) : 0;
    }

    _Use_decl_annotations_
    int64_t NextBarTick(std::vector<MeterChange> const& meter, int64_t tick) noexcept
    {
        tick = std::max<int64_t>(0, tick);
        return TickAtBar(meter, BarPositionAtTick(meter, tick).Bar + 1);
    }

    _Use_decl_annotations_
    int64_t StepTick(std::vector<MeterChange> const& meter, int64_t tick, int64_t grid, bool forward) noexcept
    {
        tick = std::max<int64_t>(0, tick);

        if (!forward && tick == 0)
        {
            return 0;
        }

        // Going back, the step that ends at the tick, which may be in the meter before.
        auto const from = forward ? tick : tick - 1;
        auto const& here = MeterAtTick(meter, from);

        // With the grid off, beats count from where the meter there starts, so they keep to its
        // bars even after a bar of an odd length.
        auto const step = grid > 0 ? grid : TicksPerBeat(here);
        auto const origin = grid > 0 ? int64_t{ 0 } : std::min(here.Tick, from);
        auto const line = origin + (from - origin) / step * step;

        if (!forward)
        {
            return line;
        }

        auto next = line + step;

        if (grid <= 0)
        {
            for (auto const& change : meter)
            {
                if (change.Tick > tick)
                {
                    next = std::min(next, change.Tick);
                    break;
                }
            }
        }

        return next;
    }

    _Use_decl_annotations_
    std::optional<int64_t> ParsePosition(std::vector<MeterChange> const& meter, std::wstring_view text) noexcept
    {
        try
        {
            // Far past any song, and small enough that nothing below overflows.
            constexpr int64_t MostBars = 100000;
            constexpr size_t MostDigits = 6;

            auto const trim = [](std::wstring_view part)
            {
                while (!part.empty() && (part.front() == L' ' || part.front() == L'\t')) { part.remove_prefix(1); }
                while (!part.empty() && (part.back() == L' ' || part.back() == L'\t')) { part.remove_suffix(1); }
                return part;
            };

            text = trim(text);

            if (text.empty() || text.size() > 64)
            {
                return std::nullopt;
            }

            int64_t parts[3]{ 0, 1, 0 };
            size_t count{ 0 };

            while (true)
            {
                auto const end = text.find_first_of(L".:");
                auto const part = trim(text.substr(0, end));

                if (count == 3 || part.empty() || part.size() > MostDigits)
                {
                    return std::nullopt;
                }

                int64_t value{ 0 };

                for (auto const ch : part)
                {
                    if (ch < L'0' || ch > L'9')
                    {
                        return std::nullopt;
                    }

                    value = value * 10 + (ch - L'0');
                }

                parts[count++] = value;

                if (end == std::wstring_view::npos)
                {
                    break;
                }

                text.remove_prefix(end + 1);
            }

            auto const bar = parts[0];
            auto const beat = parts[1];
            auto const ticks = parts[2];

            if (bar < 1 || bar > MostBars || beat < 1)
            {
                return std::nullopt;
            }

            auto const barTick = TickAtBar(meter, bar);
            auto const& here = MeterAtTick(meter, barTick);
            auto const beatTicks = TicksPerBeat(here);

            if (beat > std::max<int64_t>(1, here.Numerator) || ticks >= beatTicks)
            {
                return std::nullopt;
            }

            return barTick + (beat - 1) * beatTicks + ticks;
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    int64_t PlayStartTick(int64_t position, PlayStartContext const& context) noexcept
    {
        // Play is refused: nothing starts, so nothing moves.
        if (context.Following)
        {
            return position;
        }

        position = std::max<int64_t>(0, position);

        if (!context.StopAtEnd || context.ClipsLaunched || context.SongEnd <= 0 || position < context.SongEnd)
        {
            return position;
        }

        // The same loop test as stopping at the end: a loop the playhead is before the end of goes round.
        if (context.LoopOn && context.LoopEnd > context.LoopStart && position < context.LoopEnd)
        {
            return position;
        }

        return 0;
    }
}
