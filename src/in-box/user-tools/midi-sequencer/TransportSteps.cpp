// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "TransportSteps.h"

#include <algorithm>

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
}
