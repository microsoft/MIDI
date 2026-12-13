// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencePatternEvents.h"
#include "SequenceHumanize.h"
#include "SequencePattern.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternTiming.h"
#include "SequenceRender.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <unordered_set>

namespace midisequencer
{
    namespace
    {
        constexpr int64_t LongestStepTicks = TicksPerQuarterNote * 4;

        void SortEventSteps(_Inout_ PatternEventLane& lane)
        {
            std::stable_sort(lane.Steps.begin(), lane.Steps.end(), [](PatternEventStep const& a, PatternEventStep const& b) { return a.Index < b.Index; });
        }

        // The value a program lane keeps: its program, scaled up from 7 bits.
        uint32_t CanonicalValue(_In_ LaneTarget target, _In_ uint32_t value) noexcept
        {
            return target == LaneTarget::Program ? ScaleUp(ScaleDown(value, 32, 7), 7, 32) : value;
        }

        // The words that say what a lane sends once a track's destination has set the group and the
        // channel. The value doesn't matter: only the first word names the target.
        uint32_t SentWord(_In_opt_ TrackDestination const* destination, _In_ LaneTarget target, _In_ uint16_t number, _In_ uint8_t channel) noexcept
        {
            ClipEvent event{};
            event.WordCount = 2;
            BuildTargetMessage(target, number, channel, 0, event.Words.data());

            if (destination != nullptr)
            {
                ApplyDestination(*destination, event.Words, event.WordCount);
            }

            return event.Words[0];
        }

        uint32_t SentWord(_In_opt_ TrackDestination const* destination, _In_ PatternEventLane const& lane) noexcept
        {
            return SentWord(destination, lane.Target, lane.Number, lane.Channel);
        }

        // The tracks that play a clip, from their timelines or their slots.
        std::vector<Track const*> TracksPlaying(_In_ Sequence const& sequence, _In_ std::wstring_view clipId)
        {
            std::vector<Track const*> tracks{};

            ForEachTrack(sequence, [&](Track const& track, size_t)
            {
                if (track.IsFolder)
                {
                    return true;
                }

                auto const uses = std::any_of(track.Timeline.begin(), track.Timeline.end(), [clipId](Placement const& placement) { return placement.ClipId == clipId; }) ||
                    std::any_of(track.Slots.begin(), track.Slots.end(), [clipId](std::wstring const& slot) { return slot == clipId; });

                if (uses)
                {
                    tracks.push_back(&track);
                }

                return true;
            });

            return tracks;
        }

        // An event lane against automation of its track or its clip that sends the same message, as
        // one track hears them. Both play, so this is only for a warning.
        void CollectAutomationOverlaps(
            _In_ Clip const& clip,
            _In_opt_ Track const* track,
            _Inout_ std::vector<PatternEventCollision>& collisions)
        {
            auto const destination = track != nullptr ? &track->Destination : nullptr;

            for (auto const& event : clip.Pattern->EventLanes)
            {
                if (event.Muted)
                {
                    continue;
                }

                auto const word = SentWord(destination, event);

                auto const compare = [&](AutomationLane const& lane)
                {
                    // A lane without points sends nothing for an event to disagree with.
                    if (lane.Points.empty() || SentWord(destination, lane.Target, lane.Number, lane.Channel) != word)
                    {
                        return;
                    }

                    PatternEventCollision overlap{};

                    if (track != nullptr)
                    {
                        overlap.TrackId = track->Id;
                        overlap.TrackName = track->Name;
                    }

                    overlap.ClipId = clip.Id;
                    overlap.FirstLaneId = event.Id;
                    overlap.SecondLaneId = lane.Id;
                    overlap.WithAutomation = true;
                    overlap.Target = event.Target;
                    overlap.Number = event.Number;
                    overlap.Channel = static_cast<uint8_t>((word >> 16) & 0x0F);
                    collisions.push_back(std::move(overlap));
                };

                if (track != nullptr)
                {
                    for (auto const& lane : track->Lanes)
                    {
                        compare(lane);
                    }
                }

                for (auto const& lane : clip.Lanes)
                {
                    compare(lane);
                }
            }
        }

        // Lane against lane, as one track hears them. Each lane is named with the first earlier one
        // it duplicates, so three lanes that send one thing are two collisions.
        void CollectCollisions(
            _In_ PatternSettings const& pattern,
            _In_ std::wstring_view clipId,
            _In_opt_ Track const* track,
            _Inout_ std::vector<PatternEventCollision>& collisions)
        {
            auto const destination = track != nullptr ? &track->Destination : nullptr;

            for (size_t later = 1; later < pattern.EventLanes.size(); ++later)
            {
                auto const word = SentWord(destination, pattern.EventLanes[later]);

                for (size_t earlier = 0; earlier < later; ++earlier)
                {
                    if (SentWord(destination, pattern.EventLanes[earlier]) != word)
                    {
                        continue;
                    }

                    PatternEventCollision collision{};

                    if (track != nullptr)
                    {
                        collision.TrackId = track->Id;
                        collision.TrackName = track->Name;
                    }

                    collision.ClipId = clipId;
                    collision.FirstLaneId = pattern.EventLanes[earlier].Id;
                    collision.SecondLaneId = pattern.EventLanes[later].Id;
                    collision.Target = pattern.EventLanes[later].Target;
                    collision.Number = pattern.EventLanes[later].Number;
                    collision.Channel = static_cast<uint8_t>((word >> 16) & 0x0F);
                    collisions.push_back(std::move(collision));
                    break;
                }
            }
        }

        // Whether the lane with this id sends this word from the track. A lane that isn't there
        // sends nothing.
        bool LaneSends(
            _In_ PatternSettings const& pattern,
            _In_opt_ TrackDestination const* destination,
            _In_ std::wstring_view laneId,
            _In_ uint32_t word) noexcept
        {
            auto const found = std::find_if(pattern.EventLanes.begin(), pattern.EventLanes.end(), [laneId](PatternEventLane const& lane) { return lane.Id == laneId; });
            return found != pattern.EventLanes.end() && SentWord(destination, *found) == word;
        }

        void AddToPrint(_Inout_ uint64_t& print, _In_ uint64_t value) noexcept
        {
            print ^= value;
            print *= 0x100000001B3ull;
        }

        bool SameLane(_In_ PatternEventLane const& a, _In_ PatternEventLane const& b) noexcept
        {
            return a.Id == b.Id && a.Name == b.Name && a.Target == b.Target && a.Number == b.Number && a.Channel == b.Channel &&
                a.StepCount == b.StepCount && a.Muted == b.Muted && a.Push == b.Push && a.PushInTicks == b.PushInTicks &&
                a.Swing == b.Swing && a.StepTicks == b.StepTicks && a.Steps == b.Steps;
        }
    }

    _Use_decl_annotations_
    double LaneValueToUnits(LaneTarget target, uint32_t value) noexcept
    {
        switch (target)
        {
        case LaneTarget::Program:
            return static_cast<double>(ScaleDown(value, 32, 7) + 1);

        case LaneTarget::PitchBend:
            return (static_cast<double>(value) - 2147483648.0) / (value >= 0x80000000u ? 2147483647.0 : 2147483648.0) * 100.0;

        default:
            return static_cast<double>(value) / 4294967295.0 * 100.0;
        }
    }

    _Use_decl_annotations_
    std::optional<uint32_t> UnitsToLaneValue(LaneTarget target, double units) noexcept
    {
        switch (target)
        {
        case LaneTarget::Program:
            if (!(units >= 1.0 && units <= 128.0))
            {
                return std::nullopt;
            }

            return ScaleUp(static_cast<uint32_t>(std::lround(units)) - 1, 7, 32);

        case LaneTarget::PitchBend:
            if (!(units >= -100.0 && units <= 100.0))
            {
                return std::nullopt;
            }

            return static_cast<uint32_t>(std::clamp<long long>(std::llround(2147483648.0 + units / 100.0 * (units >= 0 ? 2147483647.0 : 2147483648.0)), 0, 0xFFFFFFFFLL));

        default:
            if (!(units >= 0.0 && units <= 100.0))
            {
                return std::nullopt;
            }

            return static_cast<uint32_t>(std::llround(units / 100.0 * 4294967295.0));
        }
    }

    _Use_decl_annotations_
    uint32_t DefaultEventValue(LaneTarget target) noexcept
    {
        return target == LaneTarget::Program ? 0u : 0x80000000u;
    }

    _Use_decl_annotations_
    uint16_t EventLaneNumber(LaneTarget target, uint16_t number) noexcept
    {
        switch (target)
        {
        case LaneTarget::Controller:
            return std::min<uint16_t>(number, 127);

        case LaneTarget::Registered:
        case LaneTarget::Assignable:
            return std::min<uint16_t>(number, 16383);

        default:
            return 0;
        }
    }

    _Use_decl_annotations_
    PatternEventLane MakePatternEventLane(LaneTarget target, uint16_t number, uint8_t channel, uint16_t stepCount)
    {
        PatternEventLane lane{};
        lane.Id = NewId(L"e");
        lane.Target = target;
        lane.Number = EventLaneNumber(target, number);
        lane.Channel = static_cast<uint8_t>(channel & 0x0F);
        lane.StepCount = std::clamp<uint16_t>(stepCount, 1, MaximumPatternSteps);
        return lane;
    }

    _Use_decl_annotations_
    PatternEventStep const* FindEventStep(PatternEventLane const& lane, uint16_t index) noexcept
    {
        auto const found = std::lower_bound(lane.Steps.begin(), lane.Steps.end(), index,
            [](PatternEventStep const& step, uint16_t value) { return step.Index < value; });

        return found != lane.Steps.end() && found->Index == index ? &*found : nullptr;
    }

    _Use_decl_annotations_
    PatternEventStep* FindEventStep(PatternEventLane& lane, uint16_t index) noexcept
    {
        auto const found = std::lower_bound(lane.Steps.begin(), lane.Steps.end(), index,
            [](PatternEventStep const& step, uint16_t value) { return step.Index < value; });

        return found != lane.Steps.end() && found->Index == index ? &*found : nullptr;
    }

    _Use_decl_annotations_
    PatternEventStep* SetEventStepOn(PatternEventLane& lane, uint16_t index, bool on, uint32_t value)
    {
        if (index >= MaximumPatternSteps)
        {
            return nullptr;
        }

        auto const at = std::lower_bound(lane.Steps.begin(), lane.Steps.end(), index,
            [](PatternEventStep const& step, uint16_t other) { return step.Index < other; });

        auto const exists = at != lane.Steps.end() && at->Index == index;

        if (!on)
        {
            if (exists)
            {
                lane.Steps.erase(at);
            }

            return nullptr;
        }

        if (exists)
        {
            return &*at;
        }

        PatternEventStep step{};
        step.Index = index;
        step.Value = CanonicalValue(lane.Target, value);

        return &*lane.Steps.insert(at, step);
    }

    // ---------------------------------------------------------------- timing

    _Use_decl_annotations_
    int64_t LaneStepTicks(PatternSettings const& pattern, PatternEventLane const& lane) noexcept
    {
        auto const own = lane.StepTicks > 0 ? lane.StepTicks : pattern.StepTicks;
        return std::clamp<int64_t>(own, 1, LongestStepTicks);
    }

    _Use_decl_annotations_
    bool LaneHasOwnStepSize(PatternSettings const& pattern, PatternEventLane const& lane) noexcept
    {
        return LaneStepTicks(pattern, lane) != std::clamp<int64_t>(pattern.StepTicks, 1, LongestStepTicks);
    }

    _Use_decl_annotations_
    uint16_t LaneStepCount(PatternSettings const& pattern, PatternEventLane const& lane) noexcept
    {
        auto const count = pattern.LanesKeepLength || LaneHasOwnStepSize(pattern, lane) ? lane.StepCount : pattern.StepCount;
        return std::clamp<uint16_t>(count, 1, MaximumPatternSteps);
    }

    _Use_decl_annotations_
    uint64_t LaneStepsPerPass(PatternSettings const& pattern, PatternEventLane const& lane) noexcept
    {
        auto const stepCount = static_cast<int64_t>(std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps));

        if (!LaneHasOwnStepSize(pattern, lane))
        {
            return static_cast<uint64_t>(stepCount);
        }

        auto const passLength = stepCount * std::clamp<int64_t>(pattern.StepTicks, 1, LongestStepTicks);
        auto const laneStep = LaneStepTicks(pattern, lane);
        return static_cast<uint64_t>(std::max<int64_t>(1, (passLength + laneStep - 1) / laneStep));
    }

    _Use_decl_annotations_
    uint8_t LaneSwing(PatternSettings const& pattern, PatternEventLane const& lane) noexcept
    {
        return std::clamp(lane.Swing != 0 ? lane.Swing : pattern.Swing, MinimumSwing, MaximumSwing);
    }

    _Use_decl_annotations_
    void SetEventLaneStepTicks(PatternSettings& pattern, size_t lane, int64_t stepTicks) noexcept
    {
        if (lane >= pattern.EventLanes.size())
        {
            return;
        }

        auto& edited = pattern.EventLanes[lane];
        auto const filled = LaneStepCount(pattern, edited) == StepsFillingPass(pattern, LaneStepTicks(pattern, edited));

        edited.StepTicks = stepTicks <= 0 || stepTicks == pattern.StepTicks ? 0 : std::clamp<int64_t>(stepTicks, 1, LongestStepTicks);

        if (filled)
        {
            edited.StepCount = StepsFillingPass(pattern, LaneStepTicks(pattern, edited));
        }
    }

    _Use_decl_annotations_
    std::vector<bool> EventLanesFillingPass(PatternSettings const& pattern)
    {
        std::vector<bool> filled(pattern.EventLanes.size(), false);

        for (size_t i = 0; i < pattern.EventLanes.size(); ++i)
        {
            auto const& lane = pattern.EventLanes[i];
            filled[i] = LaneHasOwnStepSize(pattern, lane) && lane.StepCount == StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
        }

        return filled;
    }

    _Use_decl_annotations_
    void FollowPatternStepCount(PatternSettings& pattern, uint16_t before, std::vector<bool> const& filled)
    {
        for (size_t i = 0; i < pattern.EventLanes.size(); ++i)
        {
            auto& lane = pattern.EventLanes[i];

            if (LaneHasOwnStepSize(pattern, lane))
            {
                if (i < filled.size() && filled[i])
                {
                    lane.StepCount = StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
                }
            }
            else if (lane.StepCount == before)
            {
                lane.StepCount = pattern.StepCount;
            }
        }
    }

    _Use_decl_annotations_
    void FollowPatternStepTicks(PatternSettings& pattern, int64_t stepTicks, std::vector<bool> const& filled)
    {
        for (size_t i = 0; i < pattern.EventLanes.size(); ++i)
        {
            auto& lane = pattern.EventLanes[i];

            if (lane.StepTicks == stepTicks)
            {
                lane.StepTicks = 0;
            }

            if (i < filled.size() && filled[i])
            {
                lane.StepCount = StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
            }
        }
    }

    // ---------------------------------------------------------------- the pattern's event lanes

    _Use_decl_annotations_
    void NormalizePatternEvents(PatternSettings& pattern)
    {
        if (pattern.EventLanes.size() > MaximumPatternEventLanes)
        {
            pattern.EventLanes.resize(MaximumPatternEventLanes);
        }

        std::unordered_set<std::wstring> ids{};

        for (auto& lane : pattern.EventLanes)
        {
            if (lane.Id.empty() || ids.contains(lane.Id))
            {
                lane.Id = NewId(L"e");
            }

            ids.insert(lane.Id);

            if (lane.Target > LaneTarget::Assignable)
            {
                lane.Target = LaneTarget::Controller;
            }

            lane.Number = EventLaneNumber(lane.Target, lane.Number);
            lane.Channel &= 0x0F;
            lane.StepCount = std::clamp<uint16_t>(lane.StepCount, 1, MaximumPatternSteps);

            auto const most = lane.PushInTicks ? MaximumLanePushTicks : MaximumLanePushMs;
            lane.Push = std::clamp<int16_t>(lane.Push, static_cast<int16_t>(-most), most);

            if (lane.Swing != 0)
            {
                lane.Swing = std::clamp(lane.Swing, MinimumSwing, MaximumSwing);
            }

            lane.StepTicks = lane.StepTicks < 0 ? 0 : std::min<int64_t>(lane.StepTicks, LongestStepTicks);

            auto const reach = LaneStepTicks(pattern, lane) / 2;

            std::erase_if(lane.Steps, [](PatternEventStep const& step) { return step.Index >= MaximumPatternSteps; });
            SortEventSteps(lane);

            // One step per index: the last one written wins.
            std::vector<PatternEventStep> unique{};
            unique.reserve(lane.Steps.size());

            for (size_t i = 0; i < lane.Steps.size(); ++i)
            {
                if (i + 1 < lane.Steps.size() && lane.Steps[i + 1].Index == lane.Steps[i].Index)
                {
                    continue;
                }

                unique.push_back(lane.Steps[i]);
            }

            lane.Steps = std::move(unique);

            for (auto& step : lane.Steps)
            {
                step.Value = CanonicalValue(lane.Target, step.Value);
                step.Chance = std::min<uint8_t>(step.Chance, 100);

                if (step.Condition > StepCondition::NotFill)
                {
                    step.Condition = StepCondition::Always;
                }

                step.Every = std::clamp<uint8_t>(step.Every, 2, 16);
                step.Of = std::clamp<uint8_t>(step.Of, 1, step.Every);
                step.Nudge = static_cast<int16_t>(std::clamp<int64_t>(step.Nudge, std::max<int64_t>(-reach, INT16_MIN), std::min<int64_t>(reach, INT16_MAX)));
            }
        }
    }

    _Use_decl_annotations_
    bool SamePatternEvents(PatternSettings const& a, PatternSettings const& b) noexcept
    {
        return a.EventLanes.size() == b.EventLanes.size() &&
            std::equal(a.EventLanes.begin(), a.EventLanes.end(), b.EventLanes.begin(), [](PatternEventLane const& x, PatternEventLane const& y) { return SameLane(x, y); });
    }

    _Use_decl_annotations_
    void KeepPatternEvents(PatternSettings const& from, PatternSettings& to)
    {
        to.EventLanes = from.EventLanes;
    }

    _Use_decl_annotations_
    bool PatternHasEventSteps(PatternSettings const& pattern) noexcept
    {
        return std::any_of(pattern.EventLanes.begin(), pattern.EventLanes.end(), [](PatternEventLane const& lane) { return !lane.Steps.empty(); });
    }

    _Use_decl_annotations_
    bool PatternEventsHaveFills(PatternSettings const& pattern) noexcept
    {
        return std::any_of(pattern.EventLanes.begin(), pattern.EventLanes.end(), [](PatternEventLane const& lane)
        {
            return std::any_of(lane.Steps.begin(), lane.Steps.end(), [](PatternEventStep const& step)
            {
                return step.Condition == StepCondition::Fill || step.Condition == StepCondition::NotFill;
            });
        });
    }

    _Use_decl_annotations_
    uint64_t PatternEventsPrint(PatternSettings const& pattern) noexcept
    {
        uint64_t print{ 0xCBF29CE484222325ull };
        AddToPrint(print, pattern.EventLanes.size());

        for (auto const& lane : pattern.EventLanes)
        {
            for (auto const c : lane.Id)
            {
                AddToPrint(print, static_cast<uint16_t>(c));
            }

            AddToPrint(print, (static_cast<uint64_t>(lane.Target) << 56) | (static_cast<uint64_t>(lane.Number) << 40) | (static_cast<uint64_t>(lane.Channel) << 32) |
                (static_cast<uint64_t>(lane.StepCount) << 16) | (lane.Muted ? 1 : 0) | (lane.PushInTicks ? 2 : 0));
            AddToPrint(print, (static_cast<uint64_t>(static_cast<uint16_t>(lane.Push)) << 32) | (static_cast<uint64_t>(lane.Swing) << 24) |
                static_cast<uint64_t>(std::max<int64_t>(0, lane.StepTicks) & 0xFFFFFF));
            AddToPrint(print, lane.Steps.size());

            for (auto const& step : lane.Steps)
            {
                AddToPrint(print, (static_cast<uint64_t>(step.Index) << 48) | (static_cast<uint64_t>(step.Chance) << 40) | (static_cast<uint64_t>(step.Condition) << 32) |
                    (static_cast<uint64_t>(step.Every) << 24) | (static_cast<uint64_t>(step.Of) << 16) | static_cast<uint64_t>(static_cast<uint16_t>(step.Nudge)));
                AddToPrint(print, step.Value);
            }
        }

        return print;
    }

    // ---------------------------------------------------------------- what a step sends

    _Use_decl_annotations_
    void BuildEventMessage(PatternEventLane const& lane, uint32_t value, ClipEvent& event) noexcept
    {
        event = ClipEvent{};
        event.WordCount = 2;
        BuildTargetMessage(lane.Target, lane.Number, lane.Channel, value, event.Words.data());
    }

    _Use_decl_annotations_
    void ForEachPatternEvent(
        Clip const& clip,
        int64_t passStart,
        int64_t passEnd,
        uint64_t pass,
        int64_t fromTick,
        int64_t toTick,
        std::function<void(ClipEvent const&)> const& add,
        HumanizeContext const* humanize,
        bool fill)
    {
        if (!clip.Pattern.has_value() || !add)
        {
            return;
        }

        auto const& pattern = *clip.Pattern;
        auto const windowStart = std::max(fromTick, passStart);
        auto const windowEnd = std::min(toTick, passEnd);

        if (windowStart >= windowEnd || pattern.EventLanes.empty())
        {
            return;
        }

        // Fill and Not fill count the clip's passes, so every lane fills together.
        auto const fillPass = fill ? FillPassOf(pass, pattern.FillEvery) : pass;

        // Where the pattern's swing, groove and the lanes' pushes put a step. No Humanize.
        PatternTimer const timing{ clip, passStart, passEnd, humanize };

        for (auto const& lane : pattern.EventLanes)
        {
            if (lane.Steps.empty() || lane.Muted)
            {
                continue;
            }

            auto const stepTicks = LaneStepTicks(pattern, lane);
            auto const perPass = static_cast<int64_t>(LaneStepsPerPass(pattern, lane));
            auto const laneSteps = static_cast<uint64_t>(LaneStepCount(pattern, lane));
            auto const swing = LaneSwing(pattern, lane);

            // A step lands at most half a step early (a nudge) and less than two steps late (swing
            // and a nudge), and the timing can move it a little further, so only the steps near the
            // window can matter.
            auto const around = 3 + (timing.Reach() + stepTicks - 1) / stepTicks;
            auto const firstStep = std::max<int64_t>(0, (windowStart - passStart) / stepTicks - around);
            auto const lastStep = std::min<int64_t>(perPass - 1, (windowEnd - passStart) / stepTicks + around);

            for (auto local = firstStep; local <= lastStep; ++local)
            {
                auto const into = local * stepTicks;

                // The pass is cut off before this step.
                if (passStart + into >= passEnd)
                {
                    break;
                }

                auto const global = pass * static_cast<uint64_t>(perPass) + static_cast<uint64_t>(local);
                auto const step = FindEventStep(lane, static_cast<uint16_t>(global % laneSteps));

                if (step == nullptr || !StepPlaysOnPass(*step, clip.Seed, lane.Id, global / laneSteps, fillPass, pattern.FillEvery))
                {
                    continue;
                }

                auto const reach = stepTicks / 2;
                auto const nudge = std::clamp<int64_t>(step->Nudge, -reach, reach);

                auto on = std::max(passStart, passStart + into + timing.Swing(swing, stepTicks, global, into) + timing.GrooveOffset(into) +
                    timing.Push(lane.Push, lane.PushInTicks, passStart + into) + nudge);

                // A step pushed past the pass's end plays at its last tick, like a note's first hit.
                if (on >= passEnd)
                {
                    on = passEnd - 1;
                }

                if (on < windowStart || on >= windowEnd)
                {
                    continue;
                }

                ClipEvent event{};
                BuildEventMessage(lane, step->Value, event);
                event.Tick = on;
                add(event);
            }
        }
    }

    // ---------------------------------------------------------------- lane tools

    _Use_decl_annotations_
    bool ShiftEventLaneSteps(PatternSettings& pattern, size_t lane, int32_t steps)
    {
        if (lane >= pattern.EventLanes.size())
        {
            return false;
        }

        auto& row = pattern.EventLanes[lane];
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

        SortEventSteps(row);
        return !(row.Steps == before);
    }

    _Use_decl_annotations_
    bool ReverseEventLaneSteps(PatternSettings& pattern, size_t lane)
    {
        if (lane >= pattern.EventLanes.size())
        {
            return false;
        }

        auto& row = pattern.EventLanes[lane];
        auto const count = LaneStepCount(pattern, row);
        auto const before = row.Steps;

        for (auto& step : row.Steps)
        {
            if (step.Index < count)
            {
                step.Index = static_cast<uint16_t>(count - 1 - step.Index);
            }
        }

        SortEventSteps(row);
        return !(row.Steps == before);
    }

    _Use_decl_annotations_
    bool ClearEventLaneSteps(PatternSettings& pattern, size_t lane)
    {
        if (lane >= pattern.EventLanes.size() || pattern.EventLanes[lane].Steps.empty())
        {
            return false;
        }

        pattern.EventLanes[lane].Steps.clear();
        return true;
    }

    _Use_decl_annotations_
    bool MovePatternEventLane(PatternSettings& pattern, size_t lane, size_t before) noexcept
    {
        auto const count = pattern.EventLanes.size();

        if (lane >= count || before > count || before == lane || before == lane + 1)
        {
            return false;
        }

        auto const lanes = pattern.EventLanes.begin();
        auto const from = static_cast<ptrdiff_t>(lane);
        auto const to = static_cast<ptrdiff_t>(before);

        if (to < from)
        {
            std::rotate(lanes + to, lanes + from, lanes + from + 1);
        }
        else
        {
            std::rotate(lanes + from, lanes + from + 1, lanes + to);
        }

        return true;
    }

    _Use_decl_annotations_
    std::optional<PatternEventLaneCopy> CopyPatternEventLane(PatternSettings const& pattern, size_t lane)
    {
        if (lane >= pattern.EventLanes.size())
        {
            return std::nullopt;
        }

        PatternEventLaneCopy copy{};
        copy.Lane = pattern.EventLanes[lane];
        copy.Lane.Unknown = nullptr;
        copy.StepCount = LaneStepCount(pattern, pattern.EventLanes[lane]);
        return copy;
    }

    _Use_decl_annotations_
    bool PasteEventLaneSteps(PatternSettings& pattern, size_t lane, PatternEventLaneCopy const& copy)
    {
        if (lane >= pattern.EventLanes.size())
        {
            return false;
        }

        auto& row = pattern.EventLanes[lane];
        std::vector<PatternEventStep> steps{};
        steps.reserve(std::min<size_t>(copy.Lane.Steps.size(), MaximumPatternSteps));

        for (auto step : copy.Lane.Steps)
        {
            if (step.Index >= MaximumPatternSteps || steps.size() >= MaximumPatternSteps)
            {
                continue;
            }

            step.Value = CanonicalValue(row.Target, step.Value);
            steps.push_back(step);
        }

        if (steps == row.Steps)
        {
            return false;
        }

        row.Steps = std::move(steps);
        SortEventSteps(row);
        return true;
    }

    _Use_decl_annotations_
    bool PasteAsNewEventLane(PatternSettings& pattern, PatternEventLaneCopy const& copy)
    {
        if (pattern.EventLanes.size() >= MaximumPatternEventLanes)
        {
            return false;
        }

        // Its own id, so the copy and the lane it came from never share what a chance rolls.
        auto lane = MakePatternEventLane(copy.Lane.Target, copy.Lane.Number, copy.Lane.Channel, std::clamp<uint16_t>(copy.StepCount, 1, MaximumPatternSteps));
        lane.Name = copy.Lane.Name;
        lane.Muted = copy.Lane.Muted;
        lane.Push = copy.Lane.Push;
        lane.PushInTicks = copy.Lane.PushInTicks;
        lane.Swing = copy.Lane.Swing;
        lane.StepTicks = copy.Lane.StepTicks;

        pattern.EventLanes.push_back(std::move(lane));
        PasteEventLaneSteps(pattern, pattern.EventLanes.size() - 1, copy);
        return true;
    }

    // ---------------------------------------------------------------- collisions

    _Use_decl_annotations_
    std::vector<PatternEventCollision> FindPatternEventCollisions(Sequence const& sequence, std::wstring_view clipId, PatternSettings const& pattern)
    {
        std::vector<PatternEventCollision> collisions{};

        if (pattern.EventLanes.size() < 2)
        {
            return collisions;
        }

        auto placed = false;

        for (auto const track : TracksPlaying(sequence, clipId))
        {
            placed = true;
            CollectCollisions(pattern, clipId, track, collisions);
        }

        // A clip no track plays yet is compared as it's stored.
        if (!placed)
        {
            CollectCollisions(pattern, clipId, nullptr, collisions);
        }

        return collisions;
    }

    _Use_decl_annotations_
    std::vector<PatternEventCollision> FindEventCollisions(Sequence const& sequence)
    {
        std::vector<PatternEventCollision> collisions{};

        for (auto const& clip : sequence.Clips)
        {
            if (!clip.Pattern.has_value() || clip.Pattern->EventLanes.empty())
            {
                continue;
            }

            auto found = FindPatternEventCollisions(sequence, clip.Id, *clip.Pattern);
            collisions.insert(collisions.end(), std::make_move_iterator(found.begin()), std::make_move_iterator(found.end()));

            // Automation that sends the same thing is a warning as well, never a reason to refuse an edit.
            auto const tracks = TracksPlaying(sequence, clip.Id);

            if (tracks.empty())
            {
                CollectAutomationOverlaps(clip, nullptr, collisions);
            }

            for (auto const track : tracks)
            {
                CollectAutomationOverlaps(clip, track, collisions);
            }
        }

        return collisions;
    }

    _Use_decl_annotations_
    std::optional<PatternEventCollision> FindNewEventCollision(Sequence const& sequence, std::wstring_view clipId, PatternSettings const& before, PatternSettings const& after)
    {
        if (after.EventLanes.size() < 2)
        {
            return std::nullopt;
        }

        auto tracks = TracksPlaying(sequence, clipId);

        // A clip no track plays yet is compared as it's stored.
        if (tracks.empty())
        {
            tracks.push_back(nullptr);
        }

        for (auto const track : tracks)
        {
            auto const destination = track != nullptr ? &track->Destination : nullptr;

            std::vector<PatternEventCollision> now{};
            CollectCollisions(after, clipId, track, now);

            // A warning names each lane with only the first earlier lane it matches, so which
            // pair it names changes when lanes move or go. What counts is whether both lanes
            // already sent this message from this track before the edit.
            for (auto& collision : now)
            {
                auto const second = std::find_if(after.EventLanes.begin(), after.EventLanes.end(),
                    [&collision](PatternEventLane const& lane) { return lane.Id == collision.SecondLaneId; });

                if (second == after.EventLanes.end())
                {
                    continue;
                }

                auto const word = SentWord(destination, *second);

                if (!LaneSends(before, destination, collision.FirstLaneId, word) || !LaneSends(before, destination, collision.SecondLaneId, word))
                {
                    return std::move(collision);
                }
            }
        }

        return std::nullopt;
    }
}
