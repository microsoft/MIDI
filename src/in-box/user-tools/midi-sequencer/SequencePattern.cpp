// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencePattern.h"
#include "HarmonyFollow.h"
#include "LivePreview.h"
#include "SequenceHumanize.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternEvents.h"
#include "SequencePatternLocks.h"
#include "SequencePatternSlide.h"
#include "SequencePatternTiming.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_set>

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

        // From the lane's id rather than its place in the list, so moving a lane doesn't change
        // which of its steps play.
        uint64_t HashText(_In_ std::wstring_view text) noexcept
        {
            uint64_t hash{ 0xCBF29CE484222325ull };

            for (auto const c : text)
            {
                hash ^= static_cast<uint16_t>(c);
                hash *= 0x100000001B3ull;
            }

            return hash;
        }

        // Both kinds of step have a condition, and an Every of Of.
        template<typename Step>
        bool ConditionHolds(_In_ Step const& step, _In_ uint64_t lanePass, _In_ uint64_t pass, _In_ uint8_t fillEvery) noexcept
        {
            switch (step.Condition)
            {
            case StepCondition::Every:
            {
                auto const every = static_cast<uint64_t>(std::max<uint8_t>(step.Every, 1));
                auto const of = static_cast<uint64_t>(std::clamp<uint8_t>(step.Of, 1, std::max<uint8_t>(step.Every, 1)));
                return lanePass % every == of - 1;
            }

            case StepCondition::FirstPass:
                return lanePass == 0;

            case StepCondition::NotFirstPass:
                return lanePass > 0;

            // Fills count the clip's passes, not the lane's, so every lane fills together.
            case StepCondition::Fill:
            case StepCondition::NotFill:
                return FillConditionHolds(step.Condition, pass, fillEvery);

            case StepCondition::Always:
            default:
                return true;
            }
        }

        uint16_t ShapedVelocity(_In_ uint16_t velocity, _In_ RatchetShape shape, _In_ uint8_t repeat, _In_ uint8_t count) noexcept
        {
            auto factor = 1.0;

            if (shape == RatchetShape::Softer)
            {
                factor = std::max(0.2, 1.0 - 0.2 * repeat);
            }
            else if (shape == RatchetShape::Louder && count > 1)
            {
                factor = 0.45 + 0.55 * static_cast<double>(repeat) / static_cast<double>(count - 1);
            }

            return static_cast<uint16_t>(std::clamp<long>(std::lround(static_cast<double>(velocity) * factor), 1, 65535));
        }

        // The least common multiple, or more than limit when it would pass it.
        uint64_t CappedLcm(_In_ uint64_t a, _In_ uint64_t b, _In_ uint64_t limit) noexcept
        {
            if (a == 0 || b == 0)
            {
                return std::max(a, b);
            }

            auto const reduced = a / std::gcd(a, b);
            return reduced > limit / b ? limit + 1 : reduced * b;
        }

        int64_t ClampedNudge(_In_ int16_t nudge, _In_ int64_t stepTicks) noexcept
        {
            auto const reach = stepTicks / 2;
            return std::clamp<int64_t>(nudge, -reach, reach);
        }

        // Whether a step's condition and chance let it play on a pass. The salt keeps the two kinds of
        // lane from drawing the same chances, even if a note lane and an event lane share an id.
        template<typename Step>
        bool StepPlays(_In_ Step const& step, _In_ uint32_t clipSeed, _In_ std::wstring_view laneId, _In_ uint64_t lanePass, _In_ uint64_t pass, _In_ uint8_t fillEvery, _In_ uint64_t salt) noexcept
        {
            if (!ConditionHolds(step, lanePass, pass, fillEvery))
            {
                return false;
            }

            if (step.Chance >= 100)
            {
                return true;
            }

            if (step.Chance == 0)
            {
                return false;
            }

            auto const mixed = Mix((static_cast<uint64_t>(clipSeed) << 32) ^ Mix(lanePass) ^ HashText(laneId) ^ salt ^
                (static_cast<uint64_t>(step.Index) * 0x9E3779B97F4A7C15ull));

            return mixed % 100 < step.Chance;
        }
    }

    PatternSettings MakeDrumPattern()
    {
        PatternSettings pattern{};
        pattern.Mode = PatternMode::Drums;
        pattern.Channel = 9;

        // Kick, snare, closed hi-hat and open hi-hat in the General MIDI drum map.
        for (uint8_t const note : { uint8_t{ 36 }, uint8_t{ 38 }, uint8_t{ 42 }, uint8_t{ 46 } })
        {
            pattern.Lanes.push_back(MakePatternLane(note, pattern.StepCount));
        }

        return pattern;
    }

    PatternSettings MakeMelodicPattern()
    {
        PatternSettings pattern{};
        pattern.Mode = PatternMode::Melodic;
        pattern.Channel = 0;
        pattern.Lanes.push_back(MakePatternLane(48, pattern.StepCount));
        return pattern;
    }

    _Use_decl_annotations_
    PatternLane MakePatternLane(uint8_t note, uint16_t stepCount)
    {
        PatternLane lane{};
        lane.Id = NewId(L"p");
        lane.Note = static_cast<uint8_t>(note & 0x7F);
        lane.StepCount = std::clamp<uint16_t>(stepCount, 1, MaximumPatternSteps);
        return lane;
    }

    _Use_decl_annotations_
    void NormalizePattern(PatternSettings& pattern)
    {
        if (pattern.Mode != PatternMode::Drums && pattern.Mode != PatternMode::Melodic)
        {
            pattern.Mode = PatternMode::Drums;
        }

        pattern.StepCount = std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps);
        pattern.StepTicks = std::clamp<int64_t>(pattern.StepTicks, 1, TicksPerQuarterNote * 4);
        pattern.Swing = std::clamp(pattern.Swing, MinimumSwing, MaximumSwing);
        pattern.Channel &= 0x0F;
        pattern.Humanize.TimingMs = std::min(pattern.Humanize.TimingMs, MaximumHumanizeMs);
        pattern.Humanize.VelocityPercent = std::min(pattern.Humanize.VelocityPercent, MaximumHumanizeVelocity);

        if (pattern.Lanes.size() > MaximumPatternLanes)
        {
            pattern.Lanes.resize(MaximumPatternLanes);
        }

        if (pattern.Mode == PatternMode::Melodic)
        {
            if (pattern.Lanes.empty())
            {
                pattern.Lanes.push_back(MakePatternLane(48, pattern.StepCount));
            }
            else if (pattern.Lanes.size() > 1)
            {
                pattern.Lanes.resize(1);
            }
        }

        std::unordered_set<std::wstring> ids{};
        NormalizePatternTiming(pattern);
        NormalizePatternDynamics(pattern);
        NormalizePatternSlide(pattern);
        NormalizePatternEvents(pattern);

        for (auto& lane : pattern.Lanes)
        {
            auto const reach = LaneStepTicks(pattern, lane) / 2;

            if (lane.Id.empty() || ids.contains(lane.Id))
            {
                lane.Id = NewId(L"p");
            }

            ids.insert(lane.Id);
            lane.Note &= 0x7F;
            lane.StepCount = std::clamp<uint16_t>(lane.StepCount, 1, MaximumPatternSteps);

            std::erase_if(lane.Steps, [](PatternStep const& step) { return step.Index >= MaximumPatternSteps; });
            std::stable_sort(lane.Steps.begin(), lane.Steps.end(), [](PatternStep const& a, PatternStep const& b) { return a.Index < b.Index; });

            // One step per index: the last one written wins.
            std::vector<PatternStep> unique{};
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
                step.Chance = std::min<uint8_t>(step.Chance, 100);
                step.Ratchet = std::clamp<uint8_t>(step.Ratchet, 1, MaximumRatchet);

                if (step.Shape > RatchetShape::Louder)
                {
                    step.Shape = RatchetShape::Even;
                }

                if (step.Condition > StepCondition::NotFill)
                {
                    step.Condition = StepCondition::Always;
                }

                step.Every = std::clamp<uint8_t>(step.Every, 2, 16);
                step.Of = std::clamp<uint8_t>(step.Of, 1, step.Every);
                step.Nudge = static_cast<int16_t>(std::clamp<int64_t>(step.Nudge, std::max<int64_t>(-reach, INT16_MIN), std::min<int64_t>(reach, INT16_MAX)));
                step.Length = std::clamp<uint16_t>(step.Length, 1, MaximumStepLength);
                step.Note = pattern.Mode == PatternMode::Drums ? lane.Note : static_cast<uint8_t>(step.Note & 0x7F);
                NormalizeStepLocks(step);
            }
        }

        NormalizeLockRestores(pattern);
    }

    _Use_decl_annotations_
    uint16_t LaneStepCount(PatternSettings const& pattern, PatternLane const& lane) noexcept
    {
        // A lane with a step size of its own counts its steps its own way.
        auto const count = pattern.LanesKeepLength || LaneHasOwnStepSize(pattern, lane) ? lane.StepCount : pattern.StepCount;
        return std::clamp<uint16_t>(count, 1, MaximumPatternSteps);
    }

    _Use_decl_annotations_
    void SetPatternStepCount(PatternSettings& pattern, uint16_t count) noexcept
    {
        count = std::clamp<uint16_t>(count, 1, MaximumPatternSteps);

        // Lanes with a step size of their own that filled the pass go on filling it.
        std::vector<bool> filled(pattern.Lanes.size(), false);

        for (size_t i = 0; i < pattern.Lanes.size(); ++i)
        {
            auto const& lane = pattern.Lanes[i];
            filled[i] = LaneHasOwnStepSize(pattern, lane) && lane.StepCount == StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
        }

        auto const before = pattern.StepCount;
        auto const eventsFilled = EventLanesFillingPass(pattern);
        pattern.StepCount = count;
        FollowPatternStepCount(pattern, before, eventsFilled);
        for (size_t i = 0; i < pattern.Lanes.size(); ++i)
        {
            auto& lane = pattern.Lanes[i];

            if (LaneHasOwnStepSize(pattern, lane))
            {
                if (filled[i])
                {
                    lane.StepCount = StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
                }
            }
            else if (lane.StepCount == before || pattern.Mode == PatternMode::Melodic)
            {
                lane.StepCount = count;
            }
        }
    }

    _Use_decl_annotations_
    bool MovePatternLane(PatternSettings& pattern, size_t lane, size_t before) noexcept
    {
        auto const count = pattern.Lanes.size();

        if (lane >= count || before > count || before == lane || before == lane + 1)
        {
            return false;
        }

        auto const lanes = pattern.Lanes.begin();
        auto const from = static_cast<ptrdiff_t>(lane);
        auto const to = static_cast<ptrdiff_t>(before);

        // Turned in place, so nothing is copied or allocated.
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
    PatternStep const* FindStep(PatternLane const& lane, uint16_t index) noexcept
    {
        auto const found = std::lower_bound(lane.Steps.begin(), lane.Steps.end(), index,
            [](PatternStep const& step, uint16_t value) { return step.Index < value; });

        return found != lane.Steps.end() && found->Index == index ? &*found : nullptr;
    }

    _Use_decl_annotations_
    PatternStep* FindStep(PatternLane& lane, uint16_t index) noexcept
    {
        auto const found = std::lower_bound(lane.Steps.begin(), lane.Steps.end(), index,
            [](PatternStep const& step, uint16_t value) { return step.Index < value; });

        return found != lane.Steps.end() && found->Index == index ? &*found : nullptr;
    }

    _Use_decl_annotations_
    PatternStep* SetStepOn(PatternLane& lane, uint16_t index, bool on, uint8_t note)
    {
        if (index >= MaximumPatternSteps)
        {
            return nullptr;
        }

        auto const at = std::lower_bound(lane.Steps.begin(), lane.Steps.end(), index,
            [](PatternStep const& step, uint16_t value) { return step.Index < value; });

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

        PatternStep step{};
        step.Index = index;
        step.Note = static_cast<uint8_t>(note & 0x7F);

        return &*lane.Steps.insert(at, step);
    }

    _Use_decl_annotations_
    bool StepPlaysOnPass(PatternStep const& step, uint32_t clipSeed, std::wstring_view laneId, uint64_t lanePass, uint64_t pass, uint8_t fillEvery) noexcept
    {
        return StepPlays(step, clipSeed, laneId, lanePass, pass, fillEvery, 0);
    }

    _Use_decl_annotations_
    bool StepPlaysOnPass(PatternEventStep const& step, uint32_t clipSeed, std::wstring_view laneId, uint64_t lanePass, uint64_t pass, uint8_t fillEvery) noexcept
    {
        return StepPlays(step, clipSeed, laneId, lanePass, pass, fillEvery, 0x51ED270B1F0A3C95ull);
    }

    template<typename Add>
    static void VisitPatternHits(
        _In_ Clip const& clip,
        _In_ int64_t passStart,
        _In_ int64_t passEnd,
        _In_ uint64_t pass,
        _In_ int64_t fromTick,
        _In_ int64_t toTick,
        _In_ bool applyChance,
        _In_ Add const& add,
        _In_opt_ HumanizeContext const* humanize,
        _In_opt_ std::function<void(ClipEvent const&)> const* addEvent,
        _In_ bool fill,
        _In_opt_ std::function<void(ClipEvent const&)> const* addLock = nullptr,
        _In_ bool midi2 = true)
    {
        if (!clip.Pattern.has_value())
        {
            return;
        }

        auto const& pattern = *clip.Pattern;

        // Fill and Not fill are the only conditions that read the clip's pass.
        auto const fillPass = [fill, &pattern](uint64_t pass) noexcept { return fill ? FillPassOf(pass, pattern.FillEvery) : pass; };
        auto const windowStart = std::max(fromTick, passStart);
        auto const windowEnd = std::min(toTick, passEnd);

        if (windowStart >= windowEnd || pattern.Lanes.empty())
        {
            return;
        }

        // Humanize moves each note a little, differently each pass. The pattern's timing pushes or
        // pulls lanes, swings, plays a groove and adds flams and drags (SequencePatternTiming.h).
        Humanizer const human{ pattern.Humanize, clip.Seed, pass, passStart, passEnd, humanize };
        PatternTimer const timing{ clip, passStart, passEnd, humanize };
        auto const extra = human.Reach() + timing.Reach();

        auto const anySolo = std::any_of(pattern.Lanes.begin(), pattern.Lanes.end(), [](PatternLane const& lane) { return lane.Soloed; });
        auto const melodic = pattern.Mode == PatternMode::Melodic;

        // A melodic pattern's slide messages (SequencePatternSlide.h), only when they're asked for.
        // A bend runs on after its note starts, so a note that starts before the window can still
        // bend inside it.
        auto const slides = addEvent != nullptr && *addEvent && melodic && pattern.SlideStyle != PatternSlide::Overlap;
        auto const bends = slides && pattern.SlideStyle == PatternSlide::PerNoteBend;
        std::optional<SlideClock> clock{};
        std::vector<ClipEvent> events{};

        if (bends)
        {
            clock.emplace(humanize);
        }

        // Handed on in the order they're written: by step, then lane, then each hit of the step.
        struct Hit
        {
            int64_t Written{ 0 };
            size_t Lane{ 0 };
            uint8_t Order{ 0 };
            uint16_t Step{ 0 };
            Note Played{};
        };

        std::vector<Hit> hits{};

        // Step locks (SequencePatternLocks.h), only when they're asked for. A restore at a tick
        // goes before a lock set at the same tick. The list stays empty, and allocates nothing,
        // for a pattern without locks.
        struct LockEvent
        {
            ClipEvent Event{};
            bool Restore{ false };
        };

        auto const withLocks = addLock != nullptr && *addLock;
        std::vector<LockEvent> lockEvents{};

        for (size_t laneIndex = 0; laneIndex < pattern.Lanes.size(); ++laneIndex)
        {
            auto const& lane = pattern.Lanes[laneIndex];

            if (lane.Steps.empty() || lane.Muted || (anySolo && !lane.Soloed))
            {
                continue;
            }

            auto const stepTicks = LaneStepTicks(pattern, lane);
            auto const perPass = static_cast<int64_t>(LaneStepsPerPass(pattern, lane));
            auto const laneSteps = static_cast<uint64_t>(LaneStepCount(pattern, lane));
            auto const swing = LaneSwing(pattern, lane);
            auto const laneKey = HashText(lane.Id);

            // A step's notes start at most half a step early (a nudge) and less than two steps late
            // (swing, a nudge and its last ratchet), and the lane's timing and Humanize can move
            // them a little further, so only the steps near the window can matter. A note slid into
            // lasts at most 16 steps, and so does its bend.
            auto const around = 3 + (extra + stepTicks - 1) / stepTicks;
            auto const bendBack = bends ? static_cast<int64_t>(MaximumStepLength / 100 + 1) : int64_t{ 0 };
            auto const firstStep = std::max<int64_t>(0, (windowStart - passStart) / stepTicks - around - bendBack);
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
                auto const step = FindStep(lane, static_cast<uint16_t>(global % laneSteps));

                if (step == nullptr)
                {
                    continue;
                }

                auto const lanePass = global / laneSteps;

                if (applyChance ? !StepPlaysOnPass(*step, clip.Seed, lane.Id, lanePass, fillPass(pass), pattern.FillEvery) : !ConditionHolds(*step, lanePass, fillPass(pass), pattern.FillEvery))
                {
                    continue;
                }

                // The note this step slides from: the step before's, when that step slides and
                // plays, across the pass's start as well. It's moved into the key as it plays.
                std::optional<uint8_t> slidFrom{};

                if (slides && global > 0)
                {
                    auto const before = global - 1;
                    auto const previous = FindStep(lane, static_cast<uint16_t>(before % laneSteps));
                    auto const beforePass = before / static_cast<uint64_t>(perPass);
                    auto const beforeLanePass = before / laneSteps;

                    if (previous != nullptr && previous->Slide &&
                        (applyChance ? StepPlaysOnPass(*previous, clip.Seed, lane.Id, beforeLanePass, fillPass(beforePass), pattern.FillEvery)
                            : ConditionHolds(*previous, beforeLanePass, fillPass(beforePass), pattern.FillEvery)))
                    {
                        Note from{};
                        from.Tick = std::max(passStart, passStart + into - stepTicks);
                        from.Channel = static_cast<uint8_t>(pattern.Channel & 0x0F);
                        from.Number = static_cast<uint8_t>(previous->Note & 0x7F);
                        from.Velocity = previous->Velocity;

                        auto const prepare = humanize != nullptr ? humanize->Prepare : nullptr;
                        slidFrom = prepare != nullptr && *prepare ? (*prepare)(from).Number : from.Number;
                    }
                }

                auto const count = std::clamp<uint8_t>(step->Ratchet, 1, MaximumRatchet);
                auto const sub = std::max<int64_t>(1, stepTicks / count);
                auto const even = count == 1 || step->Timing == RatchetTiming::Even;
                auto const base = passStart + into + timing.Swing(swing, stepTicks, global, into) + timing.GrooveOffset(into) +
                    timing.Push(lane, passStart + into) + ClampedNudge(step->Nudge, stepTicks);

                // Where each repeat starts, from where the step does.
                auto const startOf = [&](uint8_t repeat) -> int64_t
                {
                    if (even)
                    {
                        return repeat >= count ? stepTicks : repeat * sub;
                    }

                    return repeat >= count ? stepTicks : static_cast<int64_t>(std::llround(RatchetPosition(step->Timing, repeat, count) * static_cast<double>(stepTicks)));
                };

                auto const lengthOf = [&](uint8_t repeat) -> int64_t
                {
                    auto const percent = static_cast<int64_t>(std::clamp<uint16_t>(step->Length, 1, MaximumStepLength));

                    if (melodic && step->Slide && count == 1)
                    {
                        // Runs on into the next step, so a synth set to glide on overlapping notes
                        // slides, or exactly to it when the slide is a bend.
                        return SlidingNoteLength(pattern, stepTicks);
                    }

                    if (count == 1)
                    {
                        return std::max<int64_t>(1, stepTicks * percent / 100);
                    }

                    auto const gap = even ? sub : std::max<int64_t>(1, startOf(static_cast<uint8_t>(repeat + 1)) - startOf(repeat));
                    return std::min(std::max<int64_t>(1, gap * percent / 100), gap);
                };

                // A ghost plays softer and an accent louder, and the accent row lifts every drum
                // lane on the steps it marks (SequencePatternDynamics.h).
                auto velocity = StepPlayVelocity(pattern, *step, into);

                if (auto const accent = timing.GrooveAccent(into); accent != 1.0)
                {
                    velocity = static_cast<uint16_t>(std::clamp<long>(std::lround(static_cast<double>(velocity) * accent), 1, 65535));
                }

                auto const graces = step->Grace == StepGrace::Drag ? 2 : step->Grace == StepGrace::Flam ? 1 : 0;

                // A locked step works out all its hits, even ones outside the window, so its
                // channel locks go out once, with its first hit, and are put back after its last.
                auto const locked = withLocks && step->LockCount > 0;
                auto lockOn = INT64_MAX;
                auto lockOff = INT64_MIN;

                // A per-note lock goes with every hit inside the window, just before its note on.
                auto const lockHit = [&](Note const& hit)
                {
                    lockOn = std::min(lockOn, hit.Tick);
                    lockOff = std::max(lockOff, std::min(hit.Tick + hit.Length, passEnd));

                    if (hit.Tick < windowStart || hit.Tick >= windowEnd)
                    {
                        return;
                    }

                    for (size_t i = 0; i < std::min<size_t>(step->LockCount, step->Locks.size()); ++i)
                    {
                        if (!LockChannelController(step->Locks[i], midi2).has_value())
                        {
                            LockEvent lock{};
                            BuildLockMessage(step->Locks[i], pattern.Channel, hit.Number, lock.Event);
                            lock.Event.Tick = hit.Tick;
                            lockEvents.push_back(lock);
                        }
                    }
                };

                for (uint8_t repeat = 0; repeat < count; ++repeat)
                {
                    auto on = std::max(passStart, base + startOf(repeat));

                    // A step's first hit always plays, so one pushed past the pass's end plays at its
                    // last tick. Later repeats past it don't.
                    if (on >= passEnd)
                    {
                        if (repeat > 0)
                        {
                            break;
                        }

                        on = passEnd - 1;
                    }

                    auto const withGraces = repeat == 0 && graces > 0;
                    auto const bendsIn = bends && repeat == 0 && slidFrom.has_value();

                    if (!locked && !withGraces && !human.Moves() && (on >= windowEnd || (on < windowStart && !bendsIn)))
                    {
                        continue;
                    }

                    Note note{};
                    note.Tick = on;
                    note.Length = lengthOf(repeat);
                    note.Channel = static_cast<uint8_t>(pattern.Channel & 0x0F);
                    note.Number = static_cast<uint8_t>((melodic ? step->Note : lane.Note) & 0x7F);
                    note.Velocity = ShapedVelocity(velocity, step->Shape, repeat, count);
                    note.ReleaseVelocity = 0x8000;
                    note.Chance = applyChance ? uint8_t{ 100 } : step->Chance;

                    auto const played = human.Apply(note, laneKey ^ ((static_cast<uint64_t>(local) << 4) | repeat));

                    // A flam's or a drag's softer hits, just before the step's first hit and moving
                    // with it. Before the pass starts there's nowhere for them to play.
                    if (withGraces)
                    {
                        auto const spacing = timing.GraceSpacing(played.Tick);

                        for (int32_t g = graces; g >= 1; --g)
                        {
                            auto grace = played;
                            grace.Tick = played.Tick - g * spacing;
                            grace.Velocity = timing.GraceVelocity(played.Velocity);
                            grace.Length = std::max<int64_t>(1, std::min(spacing, played.Length));

                            if (locked && grace.Tick >= passStart)
                            {
                                lockHit(grace);
                            }

                            if (grace.Tick >= passStart && grace.Tick >= windowStart && grace.Tick < windowEnd)
                            {
                                if (slides && !bends)
                                {
                                    AddSlideEvents(pattern, grace, slidFrom, grace.Tick, grace.Tick, events);
                                }

                                hits.push_back(Hit{ into, laneIndex, static_cast<uint8_t>(graces - g), step->Index, grace });
                            }
                        }
                    }

                    auto const inWindow = played.Tick >= windowStart && played.Tick < windowEnd;

                    if (locked)
                    {
                        lockHit(played);
                    }

                    // Portamento goes with every note on. A bend goes with the step's first hit,
                    // and only the part of it inside the window comes out.
                    if (slides && !bends && inWindow)
                    {
                        AddSlideEvents(pattern, played, repeat == 0 ? slidFrom : std::nullopt, played.Tick, played.Tick, events);
                    }
                    else if (bendsIn)
                    {
                        std::vector<ClipEvent> bend{};
                        AddSlideEvents(pattern, played, slidFrom, clock->After(played.Tick, pattern.SlideMs), passEnd - 1, bend);

                        for (auto const& event : bend)
                        {
                            if (event.Tick >= windowStart && event.Tick < windowEnd)
                            {
                                events.push_back(event);
                            }
                        }
                    }

                    if (!inWindow)
                    {
                        continue;
                    }

                    hits.push_back(Hit{ into, laneIndex, static_cast<uint8_t>(2 + repeat), step->Index, played });
                }

                // A channel lock is set once, with the step's first hit, when that's inside the
                // window, and put back when its last hit ends, as a note off is, even past the
                // window. It isn't put back when the next step of the lane that plays in this pass
                // locks the same controller.
                if (locked && lockOn >= windowStart && lockOn < windowEnd)
                {
                    // The next step of the lane in this pass that plays, if any.
                    PatternStep const* next{ nullptr };

                    for (auto later = local + 1; later < perPass && passStart + later * stepTicks < passEnd; ++later)
                    {
                        auto const laterGlobal = pass * static_cast<uint64_t>(perPass) + static_cast<uint64_t>(later);
                        auto const candidate = FindStep(lane, static_cast<uint16_t>(laterGlobal % laneSteps));

                        if (candidate != nullptr &&
                            (applyChance ? StepPlaysOnPass(*candidate, clip.Seed, lane.Id, laterGlobal / laneSteps, fillPass(pass), pattern.FillEvery)
                                : ConditionHolds(*candidate, laterGlobal / laneSteps, fillPass(pass), pattern.FillEvery)))
                        {
                            next = candidate;
                            break;
                        }
                    }

                    for (size_t i = 0; i < std::min<size_t>(step->LockCount, step->Locks.size()); ++i)
                    {
                        auto const controller = LockChannelController(step->Locks[i], midi2);

                        if (!controller.has_value())
                        {
                            continue;
                        }

                        LockEvent set{};
                        StepLock channelLock{ LaneTarget::Controller, *controller, step->Locks[i].Value };
                        BuildLockMessage(channelLock, pattern.Channel, 0, set.Event);
                        set.Event.Tick = lockOn;
                        lockEvents.push_back(set);

                        auto held = false;

                        for (size_t j = 0; next != nullptr && j < std::min<size_t>(next->LockCount, next->Locks.size()); ++j)
                        {
                            held = held || LockChannelController(next->Locks[j], midi2) == controller;
                        }

                        if (!held)
                        {
                            LockEvent restore{};
                            restore.Restore = true;
                            BuildLockRestoreMessage(*controller, pattern.Channel,
                                LockRestoreAt(clip, timing, passStart, passEnd, pass, fill, *controller, lockOff), restore.Event);
                            restore.Event.Tick = lockOff;
                            lockEvents.push_back(restore);
                        }
                    }
                }
            }
        }

        if (!lockEvents.empty())
        {
            std::stable_sort(lockEvents.begin(), lockEvents.end(), [](LockEvent const& a, LockEvent const& b)
            {
                return a.Event.Tick != b.Event.Tick ? a.Event.Tick < b.Event.Tick : a.Restore && !b.Restore;
            });

            for (auto const& lock : lockEvents)
            {
                (*addLock)(lock.Event);
            }
        }

        std::stable_sort(hits.begin(), hits.end(), [](Hit const& a, Hit const& b)
        {
            return a.Written != b.Written ? a.Written < b.Written : a.Lane != b.Lane ? a.Lane < b.Lane : a.Order < b.Order;
        });

        if (!events.empty())
        {
            std::stable_sort(events.begin(), events.end(), [](ClipEvent const& a, ClipEvent const& b) { return a.Tick < b.Tick; });

            for (auto const& event : events)
            {
                (*addEvent)(event);
            }
        }

        for (auto const& hit : hits)
        {
            add(hit.Step, hit.Played);
        }
    }

    _Use_decl_annotations_
    void ForEachPatternNote(Clip const& clip, int64_t passStart, int64_t passEnd, uint64_t pass, int64_t fromTick, int64_t toTick,
        bool applyChance, std::function<void(Note const&)> const& add, HumanizeContext const* humanize,
        std::function<void(ClipEvent const&)> const* addEvent, bool fill, std::function<void(ClipEvent const&)> const* addLock, bool midi2)
    {
        VisitPatternHits(clip, passStart, passEnd, pass, fromTick, toTick, applyChance,
            [&](uint16_t, Note const& note) { add(note); }, humanize, addEvent, fill, addLock, midi2);
    }

    _Use_decl_annotations_
    std::vector<std::vector<uint8_t>> PlayedPatternSteps(Sequence const& song, Clip const& clip, Placement const& placement, uint64_t pass,
        LivePlayContext const* live)
    {
        auto span = PlacementDrawingPass(clip, placement, pass);
        if (live != nullptr && live->PassStart.has_value() && clip.Length > 0) { span = DrawingPass{ *live->PassStart, clip.Length }; }
        if (!span || !ClipFollowsKey(clip) || !clip.Pattern || clip.Pattern->Lanes.empty()) { return {}; }

        // While playing, the pass as playback makes it (SequenceRender.cpp) and moves it.
        LivePlayContext const asWritten{};
        auto const& context = live != nullptr ? *live : asWritten;
        auto const rules = LiveRulesFor(song, clip, span->Start, context.Harmony);

        std::vector<std::vector<uint8_t>> numbers(LaneStepCount(*clip.Pattern, clip.Pattern->Lanes.front()));
        std::function<Note(Note const&)> const prepare = [&](Note const& note) { return AsPlayed(song, clip, note, note.Tick, rules.Key); };
        HumanizeContext const human{ &song, nullptr, &prepare };
        auto const end = span->Start + span->Length;
        VisitPatternHits(clip, span->Start, end, pass, span->Start, end, true, [&](uint16_t step, Note const& note)
        {
            if (step < numbers.size())
            {
                auto const number = LiveHeardNumber(song, rules, context, note.Number, note.Tick);
                auto& pitches = numbers[step];
                if (std::find(pitches.begin(), pitches.end(), number) == pitches.end()) { pitches.push_back(number); }
            }
        }, &human, nullptr, context.Fill);
        return numbers;
    }

    _Use_decl_annotations_
    void RefreshPatternPreview(Clip& clip)
    {
        if (clip.Kind != ClipKind::Pattern || !clip.Pattern.has_value())
        {
            return;
        }

        clip.Length = std::max<int64_t>(1, clip.Pattern->StepCount) * std::max<int64_t>(1, clip.Pattern->StepTicks);

        std::vector<Note> notes{};
        ForEachPatternNote(clip, 0, clip.Length, 0, 0, clip.Length, false, [&notes](Note const& note) { notes.push_back(note); });

        clip.Notes = std::move(notes);

        std::stable_sort(clip.Notes.begin(), clip.Notes.end(), [](Note const& a, Note const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
        });
    }

    _Use_decl_annotations_
    uint64_t PatternCycleSteps(PatternSettings const& pattern, bool withConditions, uint64_t limit) noexcept
    {
        limit = std::max<uint64_t>(1, limit);

        auto const stepCount = static_cast<uint64_t>(std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps));
        auto cycle = stepCount;

        // Folds one lane, a note lane or an event lane, into the cycle. False once it passes limit.
        auto const fold = [&](auto const& lane)
        {
            if (lane.Steps.empty())
            {
                return true;
            }

            auto laneCycle = static_cast<uint64_t>(LaneStepCount(pattern, lane));

            if (withConditions)
            {
                uint64_t passes{ 1 };

                for (auto const& step : lane.Steps)
                {
                    if (step.Condition == StepCondition::Every)
                    {
                        passes = CappedLcm(passes, std::max<uint8_t>(step.Every, 1), limit);
                    }
                }

                laneCycle = laneCycle > limit / std::max<uint64_t>(1, passes) ? limit + 1 : laneCycle * passes;
            }

            // Passes until the lane starts again with the pattern, in the pattern's steps. A lane
            // with a step size of its own fits a different number of steps into each pass.
            auto const perPass = std::max<uint64_t>(1, LaneStepsPerPass(pattern, lane));
            auto const turns = laneCycle / std::gcd(laneCycle, perPass);
            laneCycle = turns > limit / stepCount ? limit + 1 : turns * stepCount;

            cycle = CappedLcm(cycle, laneCycle, limit);
            return cycle <= limit;
        };

        for (auto const& lane : pattern.Lanes)
        {
            if (!fold(lane))
            {
                return limit;
            }
        }

        for (auto const& lane : pattern.EventLanes)
        {
            if (!fold(lane))
            {
                return limit;
            }
        }

        // Fills come round every FillEvery passes of the pattern.
        if (withConditions && PatternHasFills(pattern))
        {
            cycle = CappedLcm(cycle, stepCount * std::clamp(pattern.FillEvery, MinimumFillEvery, MaximumFillEvery), limit);
        }

        return std::min(cycle, limit);
    }

    _Use_decl_annotations_
    Clip MakeNotesFromPattern(Clip const& pattern, int64_t maximumTicks, HumanizeContext const* humanize)
    {
        Clip notes{};
        notes.Id = NewId(L"c");
        notes.Kind = ClipKind::Notes;
        notes.Name = pattern.Name;
        notes.Color = pattern.Color;
        notes.Length = pattern.Length;
        notes.Loop = pattern.Loop;
        notes.Seed = pattern.Seed;
        notes.Origin = pattern.Origin;
        notes.OriginDetail = pattern.OriginDetail;

        // A melodic pattern that follows the song's key makes notes that do too.
        notes.FollowKey = pattern.FollowKey;
        notes.WrittenRoot = pattern.WrittenRoot;
        notes.WrittenScale = pattern.WrittenScale;

        if (!pattern.Pattern.has_value())
        {
            notes.Notes = pattern.Notes;
            notes.Events = pattern.Events;
            notes.Lanes = pattern.Lanes;
            return notes;
        }

        auto const& settings = *pattern.Pattern;
        auto const stepTicks = std::max<int64_t>(1, settings.StepTicks);
        auto const stepCount = static_cast<uint64_t>(std::clamp<uint16_t>(settings.StepCount, 1, MaximumPatternSteps));
        auto const passLength = static_cast<int64_t>(stepCount) * stepTicks;

        auto const limitSteps = static_cast<uint64_t>(std::max<int64_t>(passLength, maximumTicks) / stepTicks);
        auto const cycle = PatternCycleSteps(settings, true, limitSteps);

        auto passes = std::max<uint64_t>(1, (cycle + stepCount - 1) / stepCount);

        while (passes > 1 && static_cast<int64_t>(passes) * passLength > maximumTicks)
        {
            --passes;
        }

        notes.Length = static_cast<int64_t>(passes) * passLength;

        // A melodic pattern's slide messages go in with its notes, so the notes clip slides too.
        std::function<void(ClipEvent const&)> const addEvent = [&notes](ClipEvent const& event) { notes.Events.push_back(event); };

        for (uint64_t pass = 0; pass < passes; ++pass)
        {
            auto const start = static_cast<int64_t>(pass) * passLength;

            // A step's locks go in as events, after the event lanes' at the same tick, as they play.
            // Like the event lanes, they can't keep a chance, so a step with a chance below 100
            // still sends its locks in the notes clip.
            std::vector<ClipEvent> locks{};
            std::function<void(ClipEvent const&)> const addLock = [&locks](ClipEvent const& event) { locks.push_back(event); };

            ForEachPatternNote(pattern, start, start + passLength, pass, start, start + passLength, false,
                [&notes](Note const& note) { notes.Notes.push_back(note); }, humanize, &addEvent, false, &addLock);

            for (auto event : pattern.Events)
            {
                if (event.Tick < passLength)
                {
                    event.Tick += start;
                    notes.Events.push_back(event);
                }
            }

            // The event lanes' messages are written out with their chances worked out, since an
            // event can't keep a chance.
            ForEachPatternEvent(pattern, start, start + passLength, pass, start, start + passLength, addEvent, humanize);
            notes.Events.insert(notes.Events.end(), locks.begin(), locks.end());
        }

        // The clip's own lanes went round with each pass, so they're written out once per pass.
        for (auto const& lane : pattern.Lanes)
        {
            auto copy = lane;
            copy.Points.clear();

            for (uint64_t pass = 0; pass < passes; ++pass)
            {
                auto const start = static_cast<int64_t>(pass) * passLength;

                for (auto point : lane.Points)
                {
                    if (point.Tick < passLength)
                    {
                        point.Tick += start;
                        copy.Points.push_back(point);
                    }
                }
            }

            notes.Lanes.push_back(std::move(copy));
        }

        SortClip(notes);
        return notes;
    }
}
