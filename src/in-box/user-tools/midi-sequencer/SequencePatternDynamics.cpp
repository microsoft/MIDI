// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencePatternDynamics.h"
#include "SequencePattern.h"
#include "SequencePatternEvents.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    namespace
    {
        uint64_t Mix(_In_ uint64_t value) noexcept
        {
            value += 0x9E3779B97F4A7C15ull;
            value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
            value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
            return value ^ (value >> 31);
        }

        // Part of the way from velocity to full.
        double Lifted(_In_ double velocity, _In_ uint8_t percent) noexcept
        {
            return velocity + (65535.0 - velocity) * static_cast<double>(std::min<uint8_t>(percent, 100)) / 100.0;
        }

        void SortSteps(_Inout_ PatternLane& lane)
        {
            std::stable_sort(lane.Steps.begin(), lane.Steps.end(), [](PatternStep const& a, PatternStep const& b) { return a.Index < b.Index; });
        }
    }

    _Use_decl_annotations_
    StepLevel LevelOf(PatternStep const& step) noexcept
    {
        return step.Accent ? StepLevel::Accent : step.Ghost ? StepLevel::Ghost : StepLevel::Normal;
    }

    _Use_decl_annotations_
    void SetLevel(PatternStep& step, StepLevel level) noexcept
    {
        step.Accent = level == StepLevel::Accent;
        step.Ghost = level == StepLevel::Ghost;
    }

    _Use_decl_annotations_
    StepLevel NextLevel(StepLevel level) noexcept
    {
        switch (level)
        {
        case StepLevel::Normal: return StepLevel::Accent;
        case StepLevel::Accent: return StepLevel::Ghost;
        default: return StepLevel::Normal;
        }
    }

    _Use_decl_annotations_
    bool CycleStepLevel(PatternSettings& pattern, size_t lane, uint16_t index, uint8_t note)
    {
        if (lane >= pattern.Lanes.size() || index >= LaneStepCount(pattern, pattern.Lanes[lane]))
        {
            return false;
        }

        auto& row = pattern.Lanes[lane];

        if (auto const step = FindStep(row, index); step != nullptr)
        {
            SetLevel(*step, NextLevel(LevelOf(*step)));
            return true;
        }

        auto const added = SetStepOn(row, index, true, note);

        if (added == nullptr)
        {
            return false;
        }

        SetLevel(*added, StepLevel::Accent);
        return true;
    }

    _Use_decl_annotations_
    uint16_t StepPlayVelocity(PatternSettings const& pattern, PatternStep const& step, int64_t into) noexcept
    {
        auto velocity = static_cast<double>(step.Velocity);

        switch (LevelOf(step))
        {
        case StepLevel::Ghost:
            velocity = velocity * static_cast<double>(std::clamp(pattern.GhostVelocity, MinimumGhostVelocity, MaximumGhostVelocity)) / 100.0;
            break;

        case StepLevel::Accent:
            velocity = Lifted(velocity, pattern.AccentAmount);
            break;

        default:
            break;
        }

        // The accent row lifts every drum lane on the pattern steps it marks.
        if (pattern.Mode == PatternMode::Drums && pattern.AccentRowAmount > 0 && !pattern.AccentRow.empty() && into >= 0)
        {
            auto const marked = into / std::max<int64_t>(1, pattern.StepTicks);

            if (marked < MaximumPatternSteps && AccentRowHas(pattern, static_cast<uint16_t>(marked)))
            {
                velocity = Lifted(velocity, pattern.AccentRowAmount);
            }
        }

        return static_cast<uint16_t>(std::clamp<long>(std::lround(velocity), 1, 65535));
    }

    _Use_decl_annotations_
    bool AccentRowHas(PatternSettings const& pattern, uint16_t step) noexcept
    {
        return std::binary_search(pattern.AccentRow.begin(), pattern.AccentRow.end(), step);
    }

    _Use_decl_annotations_
    bool ToggleAccentRow(PatternSettings& pattern, uint16_t step)
    {
        if (step >= MaximumPatternSteps)
        {
            return false;
        }

        auto const at = std::lower_bound(pattern.AccentRow.begin(), pattern.AccentRow.end(), step);

        if (at != pattern.AccentRow.end() && *at == step)
        {
            pattern.AccentRow.erase(at);
        }
        else
        {
            pattern.AccentRow.insert(at, step);
        }

        return true;
    }

    _Use_decl_annotations_
    bool FillConditionHolds(StepCondition condition, uint64_t pass, uint8_t fillEvery) noexcept
    {
        auto const every = static_cast<uint64_t>(std::clamp(fillEvery, MinimumFillEvery, MaximumFillEvery));
        auto const last = pass % every == every - 1;

        switch (condition)
        {
        case StepCondition::Fill: return last;
        case StepCondition::NotFill: return !last;
        default: return true;
        }
    }

    _Use_decl_annotations_
    uint64_t FillPassOf(uint64_t pass, uint8_t fillEvery) noexcept
    {
        auto const every = static_cast<uint64_t>(std::clamp(fillEvery, MinimumFillEvery, MaximumFillEvery));
        return pass - pass % every + (every - 1);
    }

    _Use_decl_annotations_
    bool PatternHasFills(PatternSettings const& pattern) noexcept
    {
        return PatternEventsHaveFills(pattern) || std::any_of(pattern.Lanes.begin(), pattern.Lanes.end(), [](PatternLane const& lane)
        {
            return std::any_of(lane.Steps.begin(), lane.Steps.end(), [](PatternStep const& step)
            {
                return step.Condition == StepCondition::Fill || step.Condition == StepCondition::NotFill;
            });
        });
    }

    _Use_decl_annotations_
    void NormalizePatternDynamics(PatternSettings& pattern)
    {
        pattern.GhostVelocity = std::clamp(pattern.GhostVelocity, MinimumGhostVelocity, MaximumGhostVelocity);
        pattern.AccentAmount = std::min<uint8_t>(pattern.AccentAmount, 100);
        pattern.AccentRowAmount = std::min<uint8_t>(pattern.AccentRowAmount, 100);
        pattern.FillEvery = std::clamp(pattern.FillEvery, MinimumFillEvery, MaximumFillEvery);

        // A melodic pattern has an accent for each step instead.
        if (pattern.Mode != PatternMode::Drums)
        {
            pattern.AccentRow.clear();
        }

        std::erase_if(pattern.AccentRow, [](uint16_t step) { return step >= MaximumPatternSteps; });
        std::sort(pattern.AccentRow.begin(), pattern.AccentRow.end());
        pattern.AccentRow.erase(std::unique(pattern.AccentRow.begin(), pattern.AccentRow.end()), pattern.AccentRow.end());

        for (auto& lane : pattern.Lanes)
        {
            for (auto& step : lane.Steps)
            {
                // An accent wins, so turning on a melodic step's accent turns its ghost off.
                if (step.Accent)
                {
                    step.Ghost = false;
                }
            }
        }
    }

    _Use_decl_annotations_
    bool SamePatternDynamics(PatternSettings const& a, PatternSettings const& b) noexcept
    {
        return a.GhostVelocity == b.GhostVelocity && a.AccentAmount == b.AccentAmount && a.AccentRowAmount == b.AccentRowAmount &&
            a.FillEvery == b.FillEvery && a.AccentRow == b.AccentRow;
    }

    _Use_decl_annotations_
    void KeepPatternDynamics(PatternSettings const& from, PatternSettings& to)
    {
        to.GhostVelocity = from.GhostVelocity;
        to.AccentAmount = from.AccentAmount;
        to.AccentRowAmount = from.AccentRowAmount;
        to.FillEvery = from.FillEvery;
    }

    _Use_decl_annotations_
    uint64_t PatternDynamicsPrint(PatternSettings const& pattern) noexcept
    {
        uint64_t print{ 0xCBF29CE484222325ull };

        auto const add = [&print](uint64_t value) noexcept
        {
            print ^= value;
            print *= 0x100000001B3ull;
        };

        add((static_cast<uint64_t>(pattern.GhostVelocity) << 24) | (static_cast<uint64_t>(pattern.AccentAmount) << 16) |
            (static_cast<uint64_t>(pattern.AccentRowAmount) << 8) | pattern.FillEvery);
        add(pattern.AccentRow.size());

        for (auto const step : pattern.AccentRow)
        {
            add(step);
        }

        for (auto const& lane : pattern.Lanes)
        {
            for (auto const& step : lane.Steps)
            {
                add((static_cast<uint64_t>(step.Index) << 8) | (step.Ghost ? 1 : 0));
            }
        }

        return print;
    }

    // ---------------------------------------------------------------- lane tools

    _Use_decl_annotations_
    bool ShiftLaneSteps(PatternSettings& pattern, size_t lane, int32_t steps)
    {
        if (lane >= pattern.Lanes.size())
        {
            return false;
        }

        auto& row = pattern.Lanes[lane];
        auto const count = static_cast<int32_t>(LaneStepCount(pattern, row));
        auto const by = ((steps % count) + count) % count;

        if (by == 0 || row.Steps.empty())
        {
            return false;
        }

        auto const before = row.Steps;

        // Steps stored past the lane's length don't play, so they stay where they are.
        for (auto& step : row.Steps)
        {
            if (step.Index < count)
            {
                step.Index = static_cast<uint16_t>((step.Index + by) % count);
            }
        }

        SortSteps(row);
        return !(row.Steps == before);
    }

    _Use_decl_annotations_
    bool ReverseLaneSteps(PatternSettings& pattern, size_t lane)
    {
        if (lane >= pattern.Lanes.size())
        {
            return false;
        }

        auto& row = pattern.Lanes[lane];
        auto const count = LaneStepCount(pattern, row);
        auto const before = row.Steps;

        for (auto& step : row.Steps)
        {
            if (step.Index < count)
            {
                step.Index = static_cast<uint16_t>(count - 1 - step.Index);
            }
        }

        SortSteps(row);
        return !(row.Steps == before);
    }

    _Use_decl_annotations_
    bool RandomFillLane(PatternSettings& pattern, size_t lane, uint8_t density, uint32_t seed, uint8_t note)
    {
        if (lane >= pattern.Lanes.size())
        {
            return false;
        }

        auto& row = pattern.Lanes[lane];
        auto const count = LaneStepCount(pattern, row);
        auto const percent = std::min<uint8_t>(density, 100);

        std::vector<PatternStep> steps{};

        for (uint16_t index = 0; index < count; ++index)
        {
            auto const roll = Mix((static_cast<uint64_t>(seed) << 32) ^ (static_cast<uint64_t>(index) * 0x9E3779B97F4A7C15ull)) % 100;

            if (roll < percent)
            {
                PatternStep step{};
                step.Index = index;
                step.Note = static_cast<uint8_t>(note & 0x7F);
                steps.push_back(step);
            }
        }

        if (steps == row.Steps)
        {
            return false;
        }

        row.Steps = std::move(steps);
        return true;
    }

    _Use_decl_annotations_
    bool ClearLaneSteps(PatternSettings& pattern, size_t lane)
    {
        if (lane >= pattern.Lanes.size() || pattern.Lanes[lane].Steps.empty())
        {
            return false;
        }

        pattern.Lanes[lane].Steps.clear();
        return true;
    }

    _Use_decl_annotations_
    bool SetLaneVelocities(PatternSettings& pattern, size_t lane, std::vector<std::pair<uint16_t, uint16_t>> const& velocities)
    {
        if (lane >= pattern.Lanes.size())
        {
            return false;
        }

        auto changed = false;

        for (auto const& [index, velocity] : velocities)
        {
            if (auto const step = FindStep(pattern.Lanes[lane], index); step != nullptr && step->Velocity != velocity)
            {
                step->Velocity = std::max<uint16_t>(velocity, 1);
                changed = true;
            }
        }

        return changed;
    }

    // ---------------------------------------------------------------- copy and paste

    _Use_decl_annotations_
    std::optional<PatternLaneCopy> CopyPatternLane(PatternSettings const& pattern, size_t lane)
    {
        if (lane >= pattern.Lanes.size())
        {
            return std::nullopt;
        }

        PatternLaneCopy copy{};
        copy.Lane = pattern.Lanes[lane];
        copy.Lane.Unknown = nullptr;
        copy.Mode = pattern.Mode;
        copy.StepCount = LaneStepCount(pattern, pattern.Lanes[lane]);
        return copy;
    }

    _Use_decl_annotations_
    bool PasteLaneSteps(PatternSettings& pattern, size_t lane, PatternLaneCopy const& copy)
    {
        if (lane >= pattern.Lanes.size())
        {
            return false;
        }

        auto& row = pattern.Lanes[lane];
        std::vector<PatternStep> steps{};
        steps.reserve(std::min<size_t>(copy.Lane.Steps.size(), MaximumPatternSteps));

        for (auto step : copy.Lane.Steps)
        {
            if (step.Index >= MaximumPatternSteps || steps.size() >= MaximumPatternSteps)
            {
                continue;
            }

            if (pattern.Mode == PatternMode::Drums)
            {
                step.Note = row.Note;
            }

            steps.push_back(step);
        }

        if (steps == row.Steps)
        {
            return false;
        }

        row.Steps = std::move(steps);
        SortSteps(row);
        return true;
    }

    _Use_decl_annotations_
    bool PasteAsNewLane(PatternSettings& pattern, PatternLaneCopy const& copy)
    {
        if (pattern.Mode != PatternMode::Drums || pattern.Lanes.size() >= MaximumPatternLanes)
        {
            return false;
        }

        auto lane = MakePatternLane(copy.Lane.Note, std::clamp<uint16_t>(copy.StepCount, 1, MaximumPatternSteps));

        // A melodic lane's notes become one drum: the note of its first step.
        if (copy.Mode == PatternMode::Melodic && !copy.Lane.Steps.empty())
        {
            lane.Note = static_cast<uint8_t>(copy.Lane.Steps.front().Note & 0x7F);
        }

        if (copy.Mode == PatternMode::Drums)
        {
            lane.Name = copy.Lane.Name;
            lane.Push = copy.Lane.Push;
            lane.PushInTicks = copy.Lane.PushInTicks;
            lane.Swing = copy.Lane.Swing;
            lane.StepTicks = copy.Lane.StepTicks;
        }

        pattern.Lanes.push_back(std::move(lane));
        PasteLaneSteps(pattern, pattern.Lanes.size() - 1, copy);
        return true;
    }

    _Use_decl_annotations_
    std::wstring PatternLaneText(PatternLaneCopy const& copy, std::wstring const& name)
    {
        std::wstring text{ name };
        text += L":";

        auto const count = std::clamp<uint16_t>(copy.StepCount, 1, MaximumPatternSteps);

        for (uint16_t index = 0; index < count; ++index)
        {
            if (index % 4 == 0)
            {
                text += L' ';
            }

            auto const step = FindStep(copy.Lane, index);
            text += step == nullptr ? L'.' : LevelOf(*step) == StepLevel::Accent ? L'X' : LevelOf(*step) == StepLevel::Ghost ? L'g' : L'x';
        }

        return text;
    }
}
