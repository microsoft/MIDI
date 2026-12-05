// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Where the transport keys move to (#1354): End goes to the end of the song, Page Up and Page
// Down to the previous and next bar line, following the meter. Ctrl+Left and Ctrl+Right step by
// the snap grid, and a typed position is read back into a tick (#1376). No XAML here, so the
// tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // The start of the bar the tick is in, or the bar before when the tick is already on a bar
    // line. Never before the start.
    int64_t PreviousBarTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;

    // The start of the next bar.
    int64_t NextBarTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;

    // One step of the snap grid from the tick: the next grid line, or the one before. With the
    // grid off (0), one beat of the meter there. Never before the start.
    int64_t StepTick(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick, _In_ int64_t grid, _In_ bool forward) noexcept;

    // The tick a typed position names: bar.beat.tick, bar.beat or a bar alone, counted the way
    // the position display shows them, bars and beats from 1. Dots or colons separate the
    // parts. Nothing when it isn't a place in the song: a beat past the bar's last beat in the
    // meter there, a tick past the beat's last tick, or a part that isn't a whole number.
    std::optional<int64_t> ParsePosition(_In_ std::vector<MeterChange> const& meter, _In_ std::wstring_view text) noexcept;
}
