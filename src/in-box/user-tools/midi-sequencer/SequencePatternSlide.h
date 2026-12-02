// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Slide styles for melodic patterns (design section 52), the way a 303-style bassline slides from
// one note into the next. A step with Slide on slides into the step after it:
// - Overlap: the sliding note runs on into the next one, and a synth set to glide on overlapping
//   notes slides. Nothing else is sent.
// - Portamento: the overlap as well, and before every note on, Portamento On/Off (CC 65): on for a
//   note slid into, off for the rest. A note slid into also gets Portamento Time (CC 5) first.
//   Sending CC 65 on every note keeps playback right wherever it starts.
// - PerNoteBend: no overlap. A note slid into starts bent to the note before's pitch and comes back
//   to its own over the slide time, with MIDI 2.0 Per-Note Pitch Bend on its own note number, the
//   way the piano roll's Glide does (NoteExpression.h). Only a MIDI 2.0 instrument hears it.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    struct HumanizeContext;

    inline constexpr uint16_t MinimumSlideMs = 10;
    inline constexpr uint16_t MaximumSlideMs = 500;
    inline constexpr uint16_t DefaultSlideMs = 60;
    inline constexpr uint8_t MinimumSlideBendRange = 1;
    inline constexpr uint8_t MaximumSlideBendRange = 96;
    inline constexpr uint8_t DefaultSlideBendRange = 12;

    inline constexpr uint8_t PortamentoTimeController = 5;
    inline constexpr uint8_t PortamentoController = 65;

    // Keeps the slide settings in range. NormalizePattern calls it.
    void NormalizePatternSlide(_Inout_ PatternSettings& pattern) noexcept;

    bool SamePatternSlide(_In_ PatternSettings const& a, _In_ PatternSettings const& b) noexcept;

    // Copies the slide settings, so picking a template keeps them.
    void KeepPatternSlide(_In_ PatternSettings const& from, _Inout_ PatternSettings& to) noexcept;

    // How long a sliding step's note lasts: past the next step's start to overlap it, or exactly
    // to it for PerNoteBend.
    int64_t SlidingNoteLength(_In_ PatternSettings const& pattern, _In_ int64_t stepTicks) noexcept;

    // Portamento Time (CC 5) for a slide time. Synths read CC 5 their own way, so this is a
    // straight line from 0 ms (0) to 500 ms (127).
    uint8_t PortamentoTimeValue(_In_ uint16_t slideMs) noexcept;

    // A MIDI 2.0 Control Change with a 7-bit value scaled up to 32 bits. Group 0: the destination
    // decides the group.
    ClipEvent ControlChange(_In_ int64_t tick, _In_ uint8_t channel, _In_ uint8_t controller, _In_ uint8_t value) noexcept;

    // Milliseconds to ticks where a pattern plays, by the song's tempo (120 BPM without one).
    class SlideClock
    {
    public:
        explicit SlideClock(_In_opt_ HumanizeContext const* context);

        // The tick ms after tick.
        int64_t After(_In_ int64_t tick, _In_ double ms) const noexcept;

    private:
        int64_t ToSong(_In_ int64_t tick) const noexcept;

        std::function<int64_t(int64_t)> const* m_songTick{ nullptr };
        std::optional<TempoMap> m_tempo{};
    };

    // The messages that go with one melodic note as it plays: slidFrom is the note number it slides
    // from, or nothing when the step before doesn't slide into it. slideEnd is where the slide is
    // done, and lastTick the last tick a bend may go out on. Added in time order; a message at the
    // note's own tick must go out before its note on. Overlap adds nothing.
    void AddSlideEvents(
        _In_ PatternSettings const& pattern,
        _In_ Note const& note,
        _In_ std::optional<uint8_t> slidFrom,
        _In_ int64_t slideEnd,
        _In_ int64_t lastTick,
        _Inout_ std::vector<ClipEvent>& events);
}
