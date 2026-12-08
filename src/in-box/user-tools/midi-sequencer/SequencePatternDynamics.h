// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Dynamics, variation and editing for patterns (design section 40): steps played as a ghost
// (soft) or an accent (loud), an accent row that makes every drum lane louder on the steps it
// marks, Fill and Not fill conditions, and tools for a lane: shift, reverse, random fill, clear,
// and copy and paste. Velocities are worked out as the pattern plays, from its settings and the
// pass, so playback, Make notes and export play the same hits.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr uint8_t MinimumGhostVelocity = 5;
    inline constexpr uint8_t MaximumGhostVelocity = 90;
    inline constexpr uint8_t DefaultGhostVelocity = 25;
    inline constexpr uint8_t DefaultAccentAmount = 100;
    inline constexpr uint8_t DefaultAccentRowAmount = 50;
    inline constexpr uint8_t MinimumFillEvery = 2;
    inline constexpr uint8_t MaximumFillEvery = 16;
    inline constexpr uint8_t DefaultFillEvery = 4;

    // How loud a step plays, apart from its velocity.
    enum class StepLevel : uint8_t
    {
        Normal = 0,
        Accent = 1,     // louder, by the pattern's accent amount
        Ghost = 2,      // softer, at the pattern's ghost velocity
    };

    StepLevel LevelOf(_In_ PatternStep const& step) noexcept;
    void SetLevel(_Inout_ PatternStep& step, _In_ StepLevel level) noexcept;

    // Normal, then Accent, then Ghost, then Normal again.
    StepLevel NextLevel(_In_ StepLevel level) noexcept;

    // Shift+click and Shift+Space: a step that's off goes on as an accent, and one that's on
    // goes to its next level. False when the lane or the step isn't there.
    bool CycleStepLevel(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ uint16_t index, _In_ uint8_t note);

    // The velocity a step plays at before swing, grooves and ratchet shapes: its own, made softer
    // for a ghost or louder for an accent, then louder again when the accent row marks the
    // pattern step that into (how far into the pass the step is written) falls in.
    uint16_t StepPlayVelocity(_In_ PatternSettings const& pattern, _In_ PatternStep const& step, _In_ int64_t into) noexcept;

    // Whether the accent row marks a step of the pattern, and turns a mark on or off.
    bool AccentRowHas(_In_ PatternSettings const& pattern, _In_ uint16_t step) noexcept;
    bool ToggleAccentRow(_Inout_ PatternSettings& pattern, _In_ uint16_t step);

    // Fill plays on the last pass of every fillEvery passes of the clip, Not fill on the others.
    // True for every other condition: those are checked elsewhere.
    bool FillConditionHolds(_In_ StepCondition condition, _In_ uint64_t pass, _In_ uint8_t fillEvery) noexcept;

    // The fill pass of the cycle a pass is in, so Fill and Not fill read it as a fill. The Fill
    // performance effect (design section 74) plays every pass this way while it's held.
    uint64_t FillPassOf(_In_ uint64_t pass, _In_ uint8_t fillEvery) noexcept;

    // Whether any step of the pattern has a Fill or a Not fill condition.
    bool PatternHasFills(_In_ PatternSettings const& pattern) noexcept;

    // Keeps the dynamics settings in range. NormalizePattern calls it.
    void NormalizePatternDynamics(_Inout_ PatternSettings& pattern);

    bool SamePatternDynamics(_In_ PatternSettings const& a, _In_ PatternSettings const& b) noexcept;

    // Copies the pattern-wide amounts and Fill every, so picking a starter pattern keeps them. The
    // accent row is part of the pattern, so it isn't kept.
    void KeepPatternDynamics(_In_ PatternSettings const& from, _Inout_ PatternSettings& to);

    // A number that changes whenever a dynamics setting, the accent row or a step's level does.
    uint64_t PatternDynamicsPrint(_In_ PatternSettings const& pattern) noexcept;

    // ---- tools for a lane. Each returns false when nothing changed. ----

    // Every step of the lane one or more steps later (positive) or earlier, wrapping around the
    // lane's length.
    bool ShiftLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ int32_t steps);

    // The lane's steps back to front, inside its length.
    bool ReverseLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane);

    // Replaces the lane's steps with about density percent of its steps turned on, picked from
    // seed, so the same seed always fills the same steps. Steps get the note given.
    bool RandomFillLane(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ uint8_t density, _In_ uint32_t seed, _In_ uint8_t note);

    bool ClearLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane);

    // Sets the velocity of each step that's on, by index. Indexes that aren't on are skipped.
    bool SetLaneVelocities(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ std::vector<std::pair<uint16_t, uint16_t>> const& velocities);

    // ---- copy and paste, inside the app ----

    // A lane's steps as copied: the lane itself (its name, note, length and timing), and how many
    // steps it ran in the pattern it came from.
    struct PatternLaneCopy
    {
        PatternLane Lane{};
        PatternMode Mode{ PatternMode::Drums };
        uint16_t StepCount{ 16 };
    };

    std::optional<PatternLaneCopy> CopyPatternLane(_In_ PatternSettings const& pattern, _In_ size_t lane);

    // The copied steps in place of the lane's own. In a drum lane they play the lane's note; in a
    // melodic pattern, notes copied from a drum lane keep the drum's note.
    bool PasteLaneSteps(_Inout_ PatternSettings& pattern, _In_ size_t lane, _In_ PatternLaneCopy const& copy);

    // The copied lane added after the others, with a new id. Drum patterns only, and only while
    // there's room for another lane.
    bool PasteAsNewLane(_Inout_ PatternSettings& pattern, _In_ PatternLaneCopy const& copy);

    // The lane as plain text for people to read, after its name: "x" a step, "X" an accent, "g" a
    // ghost, "." off, with a space every four steps. Not read back.
    std::wstring PatternLaneText(_In_ PatternLaneCopy const& copy, _In_ std::wstring const& name);
}
