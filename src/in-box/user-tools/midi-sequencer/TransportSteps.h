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

    // What decides where Play starts (#1390).
    struct PlayStartContext
    {
        // Where the last clip ends (SequenceEndTick). Nothing, or 0, for a song with no clips.
        int64_t SongEnd{ 0 };

        // Stop at the end of the song is on.
        bool StopAtEnd{ false };

        // A clip started from the launcher is playing. It plays on, on its own clock, so the end
        // of the song doesn't stop it.
        bool ClipsLaunched{ false };

        // The loop is on and has a length, from LoopStart to LoopEnd.
        bool LoopOn{ false };
        int64_t LoopStart{ 0 };
        int64_t LoopEnd{ 0 };

        // Another device's clock is followed. That device starts playback, so Play is refused and
        // the playhead stays where it is.
        bool Following{ false };
    };

    // Where Play starts from a playhead at the tick. Always at the playhead, unless Stop at the
    // end of the song is on and the playhead is at or past the end: then it starts again from the
    // beginning, so playback doesn't run on past the end. It starts at the playhead where the
    // song's end doesn't stop it: with a launched clip playing, or with the loop on and the
    // playhead before its end, where playback goes round the loop. Following another clock, Play
    // is refused, so the playhead is left alone.
    int64_t PlayStartTick(_In_ int64_t position, _In_ PlayStartContext const& context) noexcept;
}
