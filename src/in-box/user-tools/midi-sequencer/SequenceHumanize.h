// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Humanize for patterns and generators (design section 38): each note moves a little early or late
// and plays a little louder or softer. Like everything else a pattern or a generator plays, the
// amounts come from the clip's seed, the pass and the note, so playback, jumping back, Make notes
// and export all play the same notes. The piano roll's Humanize tool (NoteTools.h) uses the same
// math, with a random run of its own.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // Notes on a beat move this much of the amount when Tighter on the beat is on.
    inline constexpr double OnBeatTightness = 0.35;

    // A note never moves further than this either way, whatever the tempo, so playback only has to
    // look this far past its window for notes moved into it. 50 ms is a sixteenth at 300 BPM.
    inline constexpr int64_t MaximumHumanizeTicks = TicksPerQuarterNote / 4;

    // How far a note moves, in milliseconds, for a wobble from -1 to 1.
    double HumanizeMs(_In_ double wobble, _In_ double timingMs, _In_ bool onBeat) noexcept;

    // A velocity made louder or softer by up to percent of itself, for a wobble from -1 to 1. Never
    // quieter than 1 in MIDI 1.0's 7 bits.
    uint16_t HumanizeVelocity(_In_ uint16_t velocity, _In_ double wobble, _In_ double percent) noexcept;

    // Where a clip's notes play, for the tempo and the beats. Everything is optional.
    struct HumanizeContext
    {
        Sequence const* Song{ nullptr };                                // tempo and meter; 120 BPM in 4/4 without
        std::function<int64_t(int64_t)> const* SongTick{ nullptr };     // a pass's tick to the song's
        std::function<Note(Note const&)> const* Prepare{ nullptr };     // each note as it plays, before it moves
    };

    // Moves one pass's notes. Made for a pass, then asked about each of its notes.
    class Humanizer
    {
    public:
        // rollPass is the pass the dice are rolled for: a generator that plays the same each pass
        // gives 0, so every pass moves the same way.
        Humanizer(
            _In_ HumanizeAmount const& amount,
            _In_ uint32_t seed,
            _In_ uint64_t rollPass,
            _In_ int64_t passStart,
            _In_ int64_t passEnd,
            _In_opt_ HumanizeContext const* context);

        // Whether notes move at all.
        bool Moves() const noexcept { return m_amount.TimingMs > 0; }

        // How far past a window to look for notes that move into it, in ticks.
        int64_t Reach() const noexcept { return Moves() ? MaximumHumanizeTicks : 0; }

        // How far the note with this key, written at tick, moves. The key tells the notes apart, so
        // the same note always moves the same way.
        int64_t Offset(_In_ int64_t tick, _In_ uint64_t key) const noexcept;

        // Where it lands: moved, but never out of the pass.
        int64_t Place(_In_ int64_t tick, _In_ uint64_t key) const noexcept;

        uint16_t Velocity(_In_ uint16_t velocity, _In_ uint64_t key) const noexcept;

        // The note as it plays: prepared, moved and made louder or softer.
        Note Apply(_In_ Note const& note, _In_ uint64_t key) const;

    private:
        bool OnBeat(_In_ int64_t tick) const noexcept;
        int64_t TicksForMs(_In_ int64_t tick, _In_ double ms) const noexcept;
        int64_t ToSong(_In_ int64_t tick) const noexcept;

        HumanizeAmount m_amount{};
        uint32_t m_seed{ 0 };
        uint64_t m_pass{ 0 };
        int64_t m_passStart{ 0 };
        int64_t m_passEnd{ 0 };
        HumanizeContext m_context{};
        std::optional<TempoMap> m_tempo{};
    };
}
