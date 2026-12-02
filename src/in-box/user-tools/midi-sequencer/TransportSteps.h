// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Where the transport keys move to (#1354): End goes to the end of the song, Page Up and Page
// Down to the previous and next bar line, following the meter. No XAML here, so the tests
// compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // The start of the bar the tick is in, or the bar before when the tick is already on a bar
    // line. Never before the start.
    int64_t PreviousBarTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;

    // The start of the next bar.
    int64_t NextBarTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;
}
