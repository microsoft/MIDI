// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencePatternLocks.h"
#include "SequencePattern.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternEvents.h"
#include "SequencePatternTiming.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        constexpr uint32_t ControlChangeStatus = 0xB;
        constexpr uint32_t RegisteredPerNoteStatus = 0x0;
        constexpr uint32_t AssignablePerNoteStatus = 0x1;

        uint32_t SevenBit(_In_ uint32_t value) noexcept
        {
            return ScaleUp(value, 7, 32);
        }

        // The slots past LockCount, back to their defaults.
        void ClearUnusedLocks(_Inout_ PatternStep& step) noexcept
        {
            for (size_t i = step.LockCount; i < step.Locks.size(); ++i)
            {
                step.Locks[i] = StepLock{};
            }
        }
    }

    _Use_decl_annotations_
    bool IsStepLockTarget(LaneTarget target) noexcept
    {
        return target == LaneTarget::Controller || target == LaneTarget::Registered || target == LaneTarget::Assignable;
    }

    _Use_decl_annotations_
    std::optional<uint8_t> Midi1ControllerForRegistered(uint8_t number) noexcept
    {
        switch (number)
        {
        case 1:     // Modulation
        case 2:     // Breath
        case 7:     // Volume
        case 8:     // Balance
        case 10:    // Pan
        case 11:    // Expression
        case 91:    // Effects 1 Depth (reverb)
        case 92:    // Effects 2 Depth
        case 93:    // Effects 3 Depth (chorus)
            return number;

        default:
            // Sound Controllers 1 to 10, 74 being brightness.
            if (number >= 70 && number <= 79)
            {
                return number;
            }

            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    std::optional<uint8_t> LockChannelController(StepLock const& lock, bool midi2) noexcept
    {
        switch (lock.Target)
        {
        case LaneTarget::Controller:
            return static_cast<uint8_t>(lock.Number & 0x7F);

        case LaneTarget::Registered:
            return midi2 ? std::nullopt : Midi1ControllerForRegistered(lock.Number);

        default:
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    uint32_t DefaultLockRestore(uint8_t controller) noexcept
    {
        switch (controller)
        {
        case 7:     // Volume
            return SevenBit(100);

        case 11:    // Expression
            return SevenBit(127);

        case 8:     // Balance
        case 10:    // Pan
            return SevenBit(64);

        case 91:    // Reverb
            return SevenBit(40);

        default:
            // The sound controllers sit in the middle, where a synth's patch is as it was made.
            return controller >= 70 && controller <= 79 ? SevenBit(64) : 0;
        }
    }

    _Use_decl_annotations_
    uint32_t LockRestoreValue(PatternSettings const& pattern, uint8_t controller) noexcept
    {
        for (auto const& restore : pattern.LockRestores)
        {
            if (restore.Controller == controller)
            {
                return restore.Value;
            }
        }

        return DefaultLockRestore(controller);
    }

    _Use_decl_annotations_
    void SetLockRestore(PatternSettings& pattern, uint8_t controller, uint32_t value)
    {
        controller &= 0x7F;

        auto const at = std::find_if(pattern.LockRestores.begin(), pattern.LockRestores.end(), [controller](LockRestore const& restore)
        {
            return restore.Controller >= controller;
        });

        auto const found = at != pattern.LockRestores.end() && at->Controller == controller;

        if (value == DefaultLockRestore(controller))
        {
            if (found)
            {
                pattern.LockRestores.erase(at);
            }

            return;
        }

        if (found)
        {
            at->Value = value;
        }
        else
        {
            pattern.LockRestores.insert(at, LockRestore{ controller, value });
        }
    }

    _Use_decl_annotations_
    StepLock const* FindStepLock(PatternStep const& step, LaneTarget target, uint8_t number) noexcept
    {
        auto const count = std::min<size_t>(step.LockCount, step.Locks.size());

        for (size_t i = 0; i < count; ++i)
        {
            if (step.Locks[i].Target == target && step.Locks[i].Number == number)
            {
                return &step.Locks[i];
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    bool SetStepLock(PatternStep& step, StepLock const& lock) noexcept
    {
        if (!IsStepLockTarget(lock.Target) || (lock.Target == LaneTarget::Controller && lock.Number > 127))
        {
            return false;
        }

        auto const count = std::min<size_t>(step.LockCount, step.Locks.size());

        for (size_t i = 0; i < count; ++i)
        {
            if (step.Locks[i].Target == lock.Target && step.Locks[i].Number == lock.Number)
            {
                step.Locks[i].Value = lock.Value;
                return true;
            }
        }

        if (count >= step.Locks.size())
        {
            return false;
        }

        step.Locks[count] = lock;
        step.LockCount = static_cast<uint8_t>(count + 1);
        return true;
    }

    _Use_decl_annotations_
    bool RemoveStepLock(PatternStep& step, LaneTarget target, uint8_t number) noexcept
    {
        auto const count = std::min<size_t>(step.LockCount, step.Locks.size());

        for (size_t i = 0; i < count; ++i)
        {
            if (step.Locks[i].Target == target && step.Locks[i].Number == number)
            {
                std::move(step.Locks.begin() + i + 1, step.Locks.begin() + count, step.Locks.begin() + i);
                step.LockCount = static_cast<uint8_t>(count - 1);
                ClearUnusedLocks(step);
                return true;
            }
        }

        return false;
    }

    _Use_decl_annotations_
    bool PatternUsesLocks(PatternSettings const& pattern) noexcept
    {
        if (!pattern.LockRestores.empty())
        {
            return true;
        }

        for (auto const& lane : pattern.Lanes)
        {
            for (auto const& step : lane.Steps)
            {
                if (step.LockCount > 0)
                {
                    return true;
                }
            }
        }

        return false;
    }

    _Use_decl_annotations_
    bool PatternLocksController(PatternSettings const& pattern, uint8_t controller) noexcept
    {
        for (auto const& lane : pattern.Lanes)
        {
            for (auto const& step : lane.Steps)
            {
                auto const count = std::min<size_t>(step.LockCount, step.Locks.size());

                for (size_t i = 0; i < count; ++i)
                {
                    if (LockChannelController(step.Locks[i], false) == controller)
                    {
                        return true;
                    }
                }
            }
        }

        return false;
    }

    _Use_decl_annotations_
    void NormalizeStepLocks(PatternStep& step) noexcept
    {
        auto const count = std::min<size_t>(step.LockCount, step.Locks.size());
        size_t kept{ 0 };

        for (size_t i = 0; i < count; ++i)
        {
            auto const lock = step.Locks[i];

            if (!IsStepLockTarget(lock.Target) || (lock.Target == LaneTarget::Controller && lock.Number > 127))
            {
                continue;
            }

            auto const duplicate = std::any_of(step.Locks.begin(), step.Locks.begin() + kept, [&lock](StepLock const& other)
            {
                return other.Target == lock.Target && other.Number == lock.Number;
            });

            if (!duplicate)
            {
                step.Locks[kept++] = lock;
            }
        }

        step.LockCount = static_cast<uint8_t>(kept);
        ClearUnusedLocks(step);
    }

    _Use_decl_annotations_
    void NormalizeLockRestores(PatternSettings& pattern)
    {
        auto& restores = pattern.LockRestores;

        for (auto& restore : restores)
        {
            restore.Controller &= 0x7F;
        }

        std::stable_sort(restores.begin(), restores.end(), [](LockRestore const& a, LockRestore const& b) { return a.Controller < b.Controller; });

        // The first of each controller stays, as reading a file keeps the first of a key.
        restores.erase(std::unique(restores.begin(), restores.end(), [](LockRestore const& a, LockRestore const& b) { return a.Controller == b.Controller; }), restores.end());

        restores.erase(std::remove_if(restores.begin(), restores.end(), [](LockRestore const& restore)
        {
            return restore.Value == DefaultLockRestore(restore.Controller);
        }), restores.end());
    }

    _Use_decl_annotations_
    void BuildLockMessage(StepLock const& lock, uint8_t channel, uint8_t note, ClipEvent& event) noexcept
    {
        event = ClipEvent{};
        event.WordCount = 2;
        event.Words[1] = lock.Value;

        auto const channelBits = static_cast<uint32_t>(channel & 0x0F) << 16;

        switch (lock.Target)
        {
        case LaneTarget::Registered:
        case LaneTarget::Assignable:
        {
            auto const status = lock.Target == LaneTarget::Registered ? RegisteredPerNoteStatus : AssignablePerNoteStatus;
            event.Words[0] = 0x40000000u | (status << 20) | channelBits | (static_cast<uint32_t>(note & 0x7F) << 8) | lock.Number;
            break;
        }

        default:
            event.Words[0] = 0x40000000u | (ControlChangeStatus << 20) | channelBits | (static_cast<uint32_t>(lock.Number & 0x7F) << 8);
            break;
        }
    }

    _Use_decl_annotations_
    void BuildLockRestoreMessage(uint8_t controller, uint8_t channel, uint32_t value, ClipEvent& event) noexcept
    {
        StepLock lock{};
        lock.Target = LaneTarget::Controller;
        lock.Number = static_cast<uint8_t>(controller & 0x7F);
        lock.Value = value;
        BuildLockMessage(lock, channel, 0, event);
    }

    _Use_decl_annotations_
    uint32_t LockRestoreAt(Clip const& clip, PatternTimer const& timing, int64_t passStart, int64_t passEnd, uint64_t pass, bool fill, uint8_t controller, int64_t tick) noexcept
    {
        if (!clip.Pattern.has_value())
        {
            return DefaultLockRestore(controller);
        }

        auto const& pattern = *clip.Pattern;
        auto const fillPass = [fill, &pattern](uint64_t p) noexcept { return fill ? FillPassOf(p, pattern.FillEvery) : p; };

        // The latest value an event lane sent in this pass, and failing that, the last one it sent
        // in the pass before.
        std::optional<uint32_t> held{};
        int64_t heldAt{ INT64_MIN };
        std::optional<uint32_t> before{};
        int64_t beforeAt{ INT64_MIN };

        for (auto const& lane : pattern.EventLanes)
        {
            if (lane.Muted || lane.Steps.empty() || lane.Target != LaneTarget::Controller || lane.Number != controller ||
                (lane.Channel & 0x0F) != (pattern.Channel & 0x0F))
            {
                continue;
            }

            auto const stepTicks = LaneStepTicks(pattern, lane);
            auto const perPass = static_cast<int64_t>(LaneStepsPerPass(pattern, lane));
            auto const laneSteps = static_cast<uint64_t>(LaneStepCount(pattern, lane));
            auto const swing = LaneSwing(pattern, lane);

            if (stepTicks <= 0 || perPass <= 0 || laneSteps == 0)
            {
                continue;
            }

            // Where ForEachPatternEvent plays each step of this pass.
            for (int64_t local = 0; local < perPass; ++local)
            {
                auto const into = local * stepTicks;

                if (passStart + into >= passEnd || passStart + into - stepTicks / 2 - timing.Reach() > tick)
                {
                    break;
                }

                auto const global = pass * static_cast<uint64_t>(perPass) + static_cast<uint64_t>(local);
                auto const step = FindEventStep(lane, static_cast<uint16_t>(global % laneSteps));

                if (step == nullptr || !StepPlaysOnPass(*step, clip.Seed, lane.Id, global / laneSteps, fillPass(pass), pattern.FillEvery))
                {
                    continue;
                }

                auto const reach = stepTicks / 2;
                auto const nudge = std::clamp<int64_t>(step->Nudge, -reach, reach);
                auto on = std::max(passStart, passStart + into + timing.Swing(swing, stepTicks, global, into) + timing.GrooveOffset(into) +
                    timing.Push(lane.Push, lane.PushInTicks, passStart + into) + nudge);

                if (on >= passEnd)
                {
                    on = passEnd - 1;
                }

                if (on <= tick && on >= heldAt)
                {
                    held = step->Value;
                    heldAt = on;
                }
            }

            if (held.has_value() || pass == 0)
            {
                continue;
            }

            // The last step that played in the pass before. Only its value matters here.
            for (auto local = perPass - 1; local >= 0; --local)
            {
                auto const global = (pass - 1) * static_cast<uint64_t>(perPass) + static_cast<uint64_t>(local);
                auto const step = FindEventStep(lane, static_cast<uint16_t>(global % laneSteps));

                if (step != nullptr && StepPlaysOnPass(*step, clip.Seed, lane.Id, global / laneSteps, fillPass(pass - 1), pattern.FillEvery))
                {
                    if (local * stepTicks >= beforeAt)
                    {
                        before = step->Value;
                        beforeAt = local * stepTicks;
                    }

                    break;
                }
            }
        }

        if (held.has_value())
        {
            return *held;
        }

        if (before.has_value())
        {
            return *before;
        }

        return LockRestoreValue(pattern, controller);
    }
}
