// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Timing for drum patterns (design section 39; Pete, November 28 2026: "Some drum sequencers let you
// indicate that a specific step is going to slightly lead or slightly trail the beat."): a lane
// pushed early or pulled late, swing for each lane and on a grid of eighths or sixteenths, flams
// and drags, ratchets that speed up or slow down, a groove played over the steps, and lanes with a
// step size of their own. All of it is worked out as the pattern plays, from its settings and the
// pass, so playback, jumping back, Make notes and export all play the same hits.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    struct HumanizeContext;

    inline constexpr int16_t MaximumLanePushMs = 50;
    inline constexpr int16_t MaximumLanePushTicks = static_cast<int16_t>(TicksPerQuarterNote / 4);
    inline constexpr uint8_t MinimumGraceMs = 5;
    inline constexpr uint8_t MaximumGraceMs = 60;
    inline constexpr uint8_t MinimumGraceVelocity = 10;
    inline constexpr uint8_t MaximumGraceVelocity = 100;

    // However fast the tempo, a lane moves at most a sixteenth, a grace hit plays at most a
    // sixteenth before the one after it, and a groove moves a hit at most an eighth, so playback
    // only has to look this far past its window.
    inline constexpr int64_t MaximumPushTicks = TicksPerQuarterNote / 4;
    inline constexpr int64_t MaximumGraceTicks = TicksPerQuarterNote / 4;
    inline constexpr int64_t MaximumGrooveTicks = TicksPerQuarterNote / 2;

    // The built-in grooves are written on this grid: sixteenths, 16 to a 4/4 bar.
    inline constexpr int64_t GrooveGridTicks = TicksPerQuarterNote / 4;
    inline constexpr size_t GrooveSteps = 16;

    // How long a lane's steps are, in ticks: its own, or the pattern's.
    int64_t LaneStepTicks(_In_ PatternSettings const& pattern, _In_ PatternLane const& lane) noexcept;

    // Whether a lane's steps are a different length from the pattern's.
    bool LaneHasOwnStepSize(_In_ PatternSettings const& pattern, _In_ PatternLane const& lane) noexcept;

    // How many of the lane's steps start inside one pass of the pattern. A lane that runs the
    // pattern's step size has the pattern's number of steps.
    uint64_t LaneStepsPerPass(_In_ PatternSettings const& pattern, _In_ PatternLane const& lane) noexcept;

    // The number of steps of stepTicks that fill one pass of the pattern, at most 64.
    uint16_t StepsFillingPass(_In_ PatternSettings const& pattern, _In_ int64_t stepTicks) noexcept;

    // Gives a lane its own step size, or the pattern's with 0. A lane whose steps filled the pass
    // before still does after.
    void SetLaneStepTicks(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ int64_t stepTicks) noexcept;

    // A new step size for the pattern. Lanes with their own step size that filled the pass still do.
    void SetPatternStepTicks(_Inout_ PatternSettings& pattern, _In_ int64_t stepTicks) noexcept;

    // The swing a lane plays: its own, or the pattern's.
    uint8_t LaneSwing(_In_ PatternSettings const& pattern, _In_ PatternLane const& lane) noexcept;

    // Where a ratchet's repeat starts, from 0 (the start of the step) to under 1.
    double RatchetPosition(_In_ RatchetTiming timing, _In_ uint8_t repeat, _In_ uint8_t count) noexcept;

    // A built-in groove's offsets, in ticks, for each sixteenth of a 4/4 bar. All 0 for None and
    // FromClip.
    std::array<int16_t, GrooveSteps> BuiltInGroove(_In_ GrooveKind kind) noexcept;

    // Keeps the timing settings in range. NormalizePattern calls it.
    void NormalizePatternTiming(_Inout_ PatternSettings& pattern) noexcept;

    // Whether the timing settings of two patterns, or two lanes, are the same.
    bool SamePatternTiming(_In_ PatternSettings const& a, _In_ PatternSettings const& b) noexcept;
    bool SameLaneTiming(_In_ PatternLane const& a, _In_ PatternLane const& b) noexcept;

    // Copies the pattern-wide timing settings, so picking a starter pattern keeps them.
    void KeepPatternTiming(_In_ PatternSettings const& from, _Inout_ PatternSettings& to);

    // A number that changes whenever any timing setting of the pattern, its lanes or its steps
    // does, for the caches of what a pattern plays.
    uint64_t PatternTimingPrint(_In_ PatternSettings const& pattern) noexcept;

    // Works out one pass's timing. Made for a pass, then asked about each hit.
    class PatternTimer
    {
    public:
        PatternTimer(
            _In_ Clip const& clip,
            _In_ int64_t passStart,
            _In_ int64_t passEnd,
            _In_opt_ HumanizeContext const* context);

        // How far past a window to look for hits that move into it, in ticks, on top of a step's
        // own nudge, swing and ratchets.
        int64_t Reach() const noexcept { return m_reach; }

        // How far a lane is pushed or pulled at tick (in the pass), in ticks.
        int64_t Push(_In_ PatternLane const& lane, _In_ int64_t tick) const noexcept;
        int64_t Push(_In_ int16_t push, _In_ bool inTicks, _In_ int64_t tick) const noexcept;

        // How much later swing plays a step. into is how far into the pass the step is written,
        // and global counts the lane's steps from the clip's start.
        int64_t Swing(_In_ uint8_t swing, _In_ int64_t laneStepTicks, _In_ uint64_t global, _In_ int64_t into) const noexcept;

        // How far the groove moves a hit written into the pass, and how much louder it makes it
        // (1 is the same).
        int64_t GrooveOffset(_In_ int64_t into) const noexcept;
        double GrooveAccent(_In_ int64_t into) const noexcept;

        // How far apart a flam's or a drag's hits are, near tick, in ticks.
        int64_t GraceSpacing(_In_ int64_t tick) const noexcept;
        uint16_t GraceVelocity(_In_ uint16_t velocity) const noexcept;

    private:
        int64_t TicksForMs(_In_ int64_t tick, _In_ double ms) const noexcept;
        std::optional<size_t> GrooveIndex(_In_ int64_t into) const noexcept;

        PatternSettings const* m_pattern{ nullptr };
        Sequence const* m_song{ nullptr };
        std::function<int64_t(int64_t)> const* m_songTick{ nullptr };
        std::optional<TempoMap> m_tempo{};

        // The groove, on its grid, with the amount already applied.
        int64_t m_grooveGrid{ GrooveGridTicks };
        std::vector<double> m_grooveOffsets{};
        std::vector<double> m_grooveAccents{};

        int64_t m_reach{ 0 };
    };
}
