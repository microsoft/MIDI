// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>

#include <algorithm>
#include <cstdint>

#include "midi_file_sequence.h"

namespace midiplayer
{
    // Where the bar buttons go. A MIDI file has no bars of its own: they come from its time
    // signatures, with 4/4 assumed until the file says otherwise. A new time signature always
    // starts a new bar, even when it is written part way through one, because that is how the bar
    // numbers are counted everywhere else in the player.
    //
    // Header only, so the unit tests step through bars exactly as the player does.

    // False for a file timed in frames rather than beats, where a bar means nothing.
    inline bool SequenceHasBars(_In_ midifile::MidiSequence const& sequence) noexcept
    {
        return sequence.Timing == midifile::TimingMode::Musical && !sequence.Division.IsSmpte;
    }

    // The last tick that starts at or before this time. Converting a tick to microseconds and back
    // can land one tick early, which would leave the bar buttons stuck on the bar they just went to.
    inline uint32_t TickHeardAt(_In_ midifile::MidiSequence const& sequence, _In_ uint64_t microseconds) noexcept
    {
        auto tick = sequence.TickAtMicroseconds(microseconds);

        if (tick < UINT32_MAX && sequence.MicrosecondsAtTick(tick + 1) <= microseconds)
        {
            ++tick;
        }

        return tick;
    }

    inline uint32_t BarStartAtOrBefore(_In_ midifile::MidiSequence const& sequence, _In_ uint32_t tick) noexcept
    {
        auto const& signature = sequence.TimeSignatureAtTick(tick);

        if (tick < signature.Tick)
        {
            return 0;
        }

        if (signature.TicksPerBar == 0)
        {
            return signature.Tick;
        }

        return signature.Tick + ((tick - signature.Tick) / signature.TicksPerBar) * signature.TicksPerBar;
    }

    // 64 bits, because the bar after the last one can be past the last tick a file can hold.
    inline uint64_t NextBarStart(_In_ midifile::MidiSequence const& sequence, _In_ uint32_t tick) noexcept
    {
        auto const& signature = sequence.TimeSignatureAtTick(tick);

        auto next = signature.TicksPerBar == 0
            ? UINT64_MAX
            : static_cast<uint64_t>(BarStartAtOrBefore(sequence, tick)) + signature.TicksPerBar;

        auto const change = std::upper_bound(
            sequence.TimeSignatureMap.begin(),
            sequence.TimeSignatureMap.end(),
            tick,
            [](uint32_t value, midifile::TimeSignatureChange const& entry) noexcept { return value < entry.Tick; });

        if (change != sequence.TimeSignatureMap.end() && change->Tick < next)
        {
            next = change->Tick;
        }

        return next;
    }

    // Back a bar goes to the start of the bar being played. Pressed within graceMicroseconds of
    // that start, it goes to the bar before instead, the way a CD player's back button does, or
    // pressing it twice while the music plays would only ever restart the same bar.
    inline uint64_t BarBackTarget(
        _In_ midifile::MidiSequence const& sequence,
        _In_ uint64_t positionMicroseconds,
        _In_ uint64_t graceMicroseconds) noexcept
    {
        auto target = BarStartAtOrBefore(sequence, TickHeardAt(sequence, positionMicroseconds));
        auto const targetMicroseconds = sequence.MicrosecondsAtTick(target);

        auto const intoBar = positionMicroseconds > targetMicroseconds ? positionMicroseconds - targetMicroseconds : 0;

        if (intoBar <= graceMicroseconds && target > 0)
        {
            target = BarStartAtOrBefore(sequence, target - 1);
        }

        return sequence.MicrosecondsAtTick(target);
    }

    // Forward a bar goes to the start of the next bar, or to the end from the last one.
    inline uint64_t BarForwardTarget(_In_ midifile::MidiSequence const& sequence, _In_ uint64_t positionMicroseconds) noexcept
    {
        auto const next = NextBarStart(sequence, TickHeardAt(sequence, positionMicroseconds));

        if (next > sequence.LastTick)
        {
            return sequence.DurationMicroseconds;
        }

        return (std::min)(sequence.MicrosecondsAtTick(static_cast<uint32_t>(next)), sequence.DurationMicroseconds);
    }
}
