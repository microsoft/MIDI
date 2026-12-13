// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencePatternTiming.h"
#include "SequenceHumanize.h"
#include "SequencePattern.h"
#include "SequencePatternEvents.h"
#include "NoteTools.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    namespace
    {
        // The quietest a grace hit can be and still be a note: 1 in MIDI 1.0's 7 bits.
        constexpr uint16_t QuietestGrace = 512;

        // A hit this close to the groove's grid, in parts of the grid, follows the groove. Hits
        // further off, like triplets over sixteenths, are left alone.
        constexpr int64_t GrooveCatchParts = 8;

        // The loudest and softest a groove taken from a clip makes a hit.
        constexpr double MostAccent = 2.0;
        constexpr double LeastAccent = 0.25;

        constexpr int16_t Scaled(double ticksAt960) noexcept
        {
            return static_cast<int16_t>(ticksAt960 * static_cast<double>(TicksPerQuarterNote) / 960.0 + (ticksAt960 < 0 ? -0.5 : 0.5));
        }

        // Every second sixteenth late by a swing percentage: 50 is straight and 66 is a triplet.
        std::array<int16_t, GrooveSteps> SixteenthSwing(double percent) noexcept
        {
            std::array<int16_t, GrooveSteps> offsets{};
            auto const late = Scaled((percent - 50.0) / 50.0 * 240.0);

            for (size_t i = 1; i < GrooveSteps; i += 2)
            {
                offsets[i] = late;
            }

            return offsets;
        }
    }

    _Use_decl_annotations_
    int64_t LaneStepTicks(PatternSettings const& pattern, PatternLane const& lane) noexcept
    {
        auto const own = pattern.Mode == PatternMode::Drums && lane.StepTicks > 0 ? lane.StepTicks : pattern.StepTicks;
        return std::clamp<int64_t>(own, 1, TicksPerQuarterNote * 4);
    }

    _Use_decl_annotations_
    bool LaneHasOwnStepSize(PatternSettings const& pattern, PatternLane const& lane) noexcept
    {
        return LaneStepTicks(pattern, lane) != std::clamp<int64_t>(pattern.StepTicks, 1, TicksPerQuarterNote * 4);
    }

    _Use_decl_annotations_
    uint64_t LaneStepsPerPass(PatternSettings const& pattern, PatternLane const& lane) noexcept
    {
        auto const stepCount = static_cast<int64_t>(std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps));

        if (!LaneHasOwnStepSize(pattern, lane))
        {
            return static_cast<uint64_t>(stepCount);
        }

        auto const passLength = stepCount * std::clamp<int64_t>(pattern.StepTicks, 1, TicksPerQuarterNote * 4);
        auto const laneStep = LaneStepTicks(pattern, lane);
        return static_cast<uint64_t>(std::max<int64_t>(1, (passLength + laneStep - 1) / laneStep));
    }

    _Use_decl_annotations_
    uint16_t StepsFillingPass(PatternSettings const& pattern, int64_t stepTicks) noexcept
    {
        auto const passLength = static_cast<int64_t>(std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps)) *
            std::clamp<int64_t>(pattern.StepTicks, 1, TicksPerQuarterNote * 4);
        auto const step = std::clamp<int64_t>(stepTicks, 1, TicksPerQuarterNote * 4);
        return static_cast<uint16_t>(std::clamp<int64_t>((passLength + step - 1) / step, 1, MaximumPatternSteps));
    }

    _Use_decl_annotations_
    void SetLaneStepTicks(PatternSettings& pattern, size_t lane, int64_t stepTicks) noexcept
    {
        if (lane >= pattern.Lanes.size() || pattern.Mode != PatternMode::Drums)
        {
            return;
        }

        auto& edited = pattern.Lanes[lane];
        auto const before = LaneHasOwnStepSize(pattern, edited) ? edited.StepCount : LaneStepCount(pattern, edited);
        auto const filled = before == StepsFillingPass(pattern, LaneStepTicks(pattern, edited));

        edited.StepTicks = stepTicks <= 0 || stepTicks == pattern.StepTicks ? 0 : std::clamp<int64_t>(stepTicks, 1, TicksPerQuarterNote * 4);

        if (filled)
        {
            edited.StepCount = StepsFillingPass(pattern, LaneStepTicks(pattern, edited));
        }
    }

    _Use_decl_annotations_
    void SetPatternStepTicks(PatternSettings& pattern, int64_t stepTicks) noexcept
    {
        stepTicks = std::clamp<int64_t>(stepTicks, 1, TicksPerQuarterNote * 4);

        std::vector<bool> filled(pattern.Lanes.size(), false);

        for (size_t i = 0; i < pattern.Lanes.size(); ++i)
        {
            auto const& lane = pattern.Lanes[i];
            filled[i] = LaneHasOwnStepSize(pattern, lane) && lane.StepCount == StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
        }

        auto const eventsFilled = EventLanesFillingPass(pattern);
        pattern.StepTicks = stepTicks;

        for (size_t i = 0; i < pattern.Lanes.size(); ++i)
        {
            auto& lane = pattern.Lanes[i];

            if (lane.StepTicks == stepTicks)
            {
                lane.StepTicks = 0;
            }

            if (filled[i])
            {
                lane.StepCount = StepsFillingPass(pattern, LaneStepTicks(pattern, lane));
            }
        }

        FollowPatternStepTicks(pattern, stepTicks, eventsFilled);
    }

    _Use_decl_annotations_
    uint8_t LaneSwing(PatternSettings const& pattern, PatternLane const& lane) noexcept
    {
        return std::clamp(lane.Swing != 0 ? lane.Swing : pattern.Swing, MinimumSwing, MaximumSwing);
    }

    _Use_decl_annotations_
    double RatchetPosition(RatchetTiming timing, uint8_t repeat, uint8_t count) noexcept
    {
        if (count <= 1)
        {
            return 0.0;
        }

        auto const x = static_cast<double>(std::min(repeat, count)) / static_cast<double>(count);

        switch (timing)
        {
        case RatchetTiming::SpeedingUp: return 1.0 - (1.0 - x) * (1.0 - x);
        case RatchetTiming::SlowingDown: return x * x;
        default: return x;
        }
    }

    _Use_decl_annotations_
    std::array<int16_t, GrooveSteps> BuiltInGroove(GrooveKind kind) noexcept
    {
        std::array<int16_t, GrooveSteps> offsets{};

        switch (kind)
        {
        case GrooveKind::Swing54: return SixteenthSwing(54);
        case GrooveKind::Swing58: return SixteenthSwing(58);
        case GrooveKind::Swing62: return SixteenthSwing(62);
        case GrooveKind::Swing66: return SixteenthSwing(66);
        case GrooveKind::Swing71: return SixteenthSwing(71);

        case GrooveKind::TripletShuffle:
            // The eighth between two beats moves to the last third of the beat.
            for (size_t i = 2; i < GrooveSteps; i += 4)
            {
                offsets[i] = Scaled(160);
            }
            break;

        case GrooveKind::LaidBack:
            offsets[4] = Scaled(24);
            offsets[12] = Scaled(24);
            break;

        case GrooveKind::Pushed:
            // The eighths between the beats early, and the sixteenths between those a little less.
            for (size_t i = 1; i < GrooveSteps; ++i)
            {
                offsets[i] = i % 4 == 2 ? Scaled(-20) : i % 2 == 1 ? Scaled(-10) : int16_t{ 0 };
            }
            break;

        default:
            break;
        }

        return offsets;
    }

    _Use_decl_annotations_
    void NormalizePatternTiming(PatternSettings& pattern) noexcept
    {
        if (pattern.SwingEvery > SwingGrid::Sixteenths)
        {
            pattern.SwingEvery = SwingGrid::Steps;
        }

        pattern.GraceMs = std::clamp(pattern.GraceMs, MinimumGraceMs, MaximumGraceMs);
        pattern.GraceVelocity = std::clamp(pattern.GraceVelocity, MinimumGraceVelocity, MaximumGraceVelocity);

        if (pattern.Groove > GrooveKind::FromClip)
        {
            pattern.Groove = GrooveKind::None;
        }

        pattern.GrooveAmount = std::min<uint8_t>(pattern.GrooveAmount, 100);

        if (pattern.GrooveClipId.size() > 128)
        {
            pattern.GrooveClipId.clear();
        }

        for (auto& lane : pattern.Lanes)
        {
            auto const most = lane.PushInTicks ? MaximumLanePushTicks : MaximumLanePushMs;
            lane.Push = std::clamp<int16_t>(lane.Push, static_cast<int16_t>(-most), most);

            if (lane.Swing != 0)
            {
                lane.Swing = std::clamp(lane.Swing, MinimumSwing, MaximumSwing);
            }

            if (pattern.Mode != PatternMode::Drums || lane.StepTicks < 0)
            {
                lane.StepTicks = 0;
            }

            lane.StepTicks = std::min<int64_t>(lane.StepTicks, TicksPerQuarterNote * 4);

            for (auto& step : lane.Steps)
            {
                if (step.Grace > StepGrace::Drag)
                {
                    step.Grace = StepGrace::None;
                }

                if (step.Timing > RatchetTiming::SlowingDown)
                {
                    step.Timing = RatchetTiming::Even;
                }
            }
        }
    }

    _Use_decl_annotations_
    bool SamePatternTiming(PatternSettings const& a, PatternSettings const& b) noexcept
    {
        return a.SwingEvery == b.SwingEvery && a.GraceMs == b.GraceMs && a.GraceVelocity == b.GraceVelocity && a.Groove == b.Groove &&
            a.GrooveAmount == b.GrooveAmount && a.GrooveClipId == b.GrooveClipId;
    }

    _Use_decl_annotations_
    bool SameLaneTiming(PatternLane const& a, PatternLane const& b) noexcept
    {
        return a.Push == b.Push && a.PushInTicks == b.PushInTicks && a.Swing == b.Swing && a.StepTicks == b.StepTicks;
    }

    _Use_decl_annotations_
    void KeepPatternTiming(PatternSettings const& from, PatternSettings& to)
    {
        to.SwingEvery = from.SwingEvery;
        to.GraceMs = from.GraceMs;
        to.GraceVelocity = from.GraceVelocity;
        to.Groove = from.Groove;
        to.GrooveAmount = from.GrooveAmount;
        to.GrooveClipId = from.GrooveClipId;
    }

    _Use_decl_annotations_
    uint64_t PatternTimingPrint(PatternSettings const& pattern) noexcept
    {
        uint64_t print{ 0xCBF29CE484222325ull };

        auto const add = [&print](uint64_t value) noexcept
        {
            print ^= value;
            print *= 0x100000001B3ull;
        };

        add((static_cast<uint64_t>(pattern.SwingEvery) << 32) | (static_cast<uint64_t>(pattern.GraceMs) << 24) |
            (static_cast<uint64_t>(pattern.GraceVelocity) << 16) | (static_cast<uint64_t>(pattern.Groove) << 8) | pattern.GrooveAmount);

        for (auto const c : pattern.GrooveClipId)
        {
            add(static_cast<uint16_t>(c));
        }

        for (auto const& lane : pattern.Lanes)
        {
            add((static_cast<uint64_t>(static_cast<uint16_t>(lane.Push)) << 40) | (static_cast<uint64_t>(lane.PushInTicks ? 1 : 0) << 32) |
                (static_cast<uint64_t>(lane.Swing) << 24) | static_cast<uint64_t>(std::max<int64_t>(0, lane.StepTicks) & 0xFFFFFF));

            for (auto const& step : lane.Steps)
            {
                add((static_cast<uint64_t>(step.Index) << 16) | (static_cast<uint64_t>(step.Grace) << 8) | static_cast<uint64_t>(step.Timing));
            }
        }

        return print;
    }

    _Use_decl_annotations_
    PatternTimer::PatternTimer(Clip const& clip, int64_t, int64_t, HumanizeContext const* context)
    {
        if (!clip.Pattern.has_value())
        {
            return;
        }

        auto const& pattern = *clip.Pattern;
        m_pattern = &pattern;

        if (context != nullptr)
        {
            m_song = context->Song;
            m_songTick = context->SongTick;
        }

        auto anyPush = false;
        auto anyMs = false;
        auto anyGrace = false;

        for (auto const& lane : pattern.Lanes)
        {
            anyPush = anyPush || lane.Push != 0;
            anyMs = anyMs || (lane.Push != 0 && !lane.PushInTicks);

            anyGrace = anyGrace || std::any_of(lane.Steps.begin(), lane.Steps.end(), [](PatternStep const& step) { return step.Grace != StepGrace::None; });
        }

        // An event lane is pushed the same way, and its steps have no graces.
        for (auto const& lane : pattern.EventLanes)
        {
            anyPush = anyPush || lane.Push != 0;
            anyMs = anyMs || (lane.Push != 0 && !lane.PushInTicks);
        }

        if ((anyMs || anyGrace) && m_song != nullptr && !m_song->Tempo.empty())
        {
            m_tempo.emplace(m_song->Tempo);
        }

        // The groove, with its amount.
        auto const amount = static_cast<double>(std::min<uint8_t>(pattern.GrooveAmount, 100)) / 100.0;

        if (amount > 0 && pattern.Groove != GrooveKind::None && pattern.Groove != GrooveKind::FromClip)
        {
            m_grooveGrid = GrooveGridTicks;

            for (auto const offset : BuiltInGroove(pattern.Groove))
            {
                m_grooveOffsets.push_back(static_cast<double>(offset) * amount);
            }

            m_grooveAccents.assign(m_grooveOffsets.size(), 1.0);
        }
        else if (amount > 0 && pattern.Groove == GrooveKind::FromClip && m_song != nullptr && !pattern.GrooveClipId.empty() && pattern.GrooveClipId != clip.Id)
        {
            // The other clip's feel, measured from its own start in 4/4 bars, on the pattern's grid.
            if (auto const source = FindClip(*m_song, pattern.GrooveClipId); source != nullptr && !source->Notes.empty())
            {
                m_grooveGrid = std::clamp<int64_t>(pattern.StepTicks, TicksPerQuarterNote / 8, TicksPerQuarterNote);

                NoteToolContext measure{};
                auto const groove = ExtractGroove(source->Notes, measure, m_grooveGrid);
                auto const most = static_cast<double>(std::min(m_grooveGrid / 2, MaximumGrooveTicks));

                for (size_t i = 0; i < groove.Offsets.size() && i < groove.Accents.size(); ++i)
                {
                    m_grooveOffsets.push_back(std::clamp(groove.Offsets[i], -most, most) * amount);
                    m_grooveAccents.push_back(1.0 + (std::clamp(groove.Accents[i], LeastAccent, MostAccent) - 1.0) * amount);
                }
            }
        }

        m_reach = (anyPush ? MaximumPushTicks : 0) + (anyGrace ? MaximumGraceTicks * 2 : 0) +
            (m_grooveOffsets.empty() ? 0 : MaximumGrooveTicks) + (pattern.SwingEvery != SwingGrid::Steps ? TicksPerQuarterNote / 4 : 0);
    }

    _Use_decl_annotations_
    int64_t PatternTimer::TicksForMs(int64_t tick, double ms) const noexcept
    {
        if (!m_tempo.has_value())
        {
            // 120 BPM.
            return static_cast<int64_t>(std::llround(ms / 1000.0 * 2.0 * static_cast<double>(TicksPerQuarterNote)));
        }

        auto song = tick;

        if (m_songTick != nullptr && *m_songTick)
        {
            try
            {
                song = (*m_songTick)(tick);
            }
            catch (...)
            {
                song = tick;
            }
        }

        return m_tempo->TickAtSeconds(std::max(0.0, m_tempo->SecondsAtTick(song) + ms / 1000.0)) - song;
    }

    _Use_decl_annotations_
    int64_t PatternTimer::Push(PatternLane const& lane, int64_t tick) const noexcept
    {
        return Push(lane.Push, lane.PushInTicks, tick);
    }

    _Use_decl_annotations_
    int64_t PatternTimer::Push(int16_t push, bool inTicks, int64_t tick) const noexcept
    {
        if (push == 0)
        {
            return 0;
        }

        auto const ticks = inTicks ? static_cast<int64_t>(push) : TicksForMs(tick, static_cast<double>(push));
        return std::clamp<int64_t>(ticks, -MaximumPushTicks, MaximumPushTicks);
    }

    _Use_decl_annotations_
    int64_t PatternTimer::Swing(uint8_t swing, int64_t laneStepTicks, uint64_t global, int64_t into) const noexcept
    {
        if (m_pattern == nullptr || swing <= MinimumSwing)
        {
            return 0;
        }

        auto const amount = static_cast<double>(std::min(swing, MaximumSwing) - 50) / 50.0;

        if (m_pattern->SwingEvery == SwingGrid::Steps)
        {
            return global % 2 == 1 ? static_cast<int64_t>(std::llround(static_cast<double>(laneStepTicks) * amount)) : 0;
        }

        // The notes exactly halfway between two eighths, or two quarters.
        auto const grid = m_pattern->SwingEvery == SwingGrid::Eighths ? TicksPerQuarterNote / 2 : TicksPerQuarterNote / 4;
        return into >= 0 && into % (grid * 2) == grid ? static_cast<int64_t>(std::llround(static_cast<double>(grid) * amount)) : 0;
    }

    _Use_decl_annotations_
    std::optional<size_t> PatternTimer::GrooveIndex(int64_t into) const noexcept
    {
        if (m_grooveOffsets.empty() || into < 0)
        {
            return std::nullopt;
        }

        auto const index = (into + m_grooveGrid / 2) / m_grooveGrid;

        if (std::abs(into - index * m_grooveGrid) > m_grooveGrid / GrooveCatchParts)
        {
            return std::nullopt;
        }

        return static_cast<size_t>(index) % m_grooveOffsets.size();
    }

    _Use_decl_annotations_
    int64_t PatternTimer::GrooveOffset(int64_t into) const noexcept
    {
        auto const index = GrooveIndex(into);
        return index.has_value() ? static_cast<int64_t>(std::llround(m_grooveOffsets[*index])) : 0;
    }

    _Use_decl_annotations_
    double PatternTimer::GrooveAccent(int64_t into) const noexcept
    {
        auto const index = GrooveIndex(into);
        return index.has_value() ? m_grooveAccents[*index] : 1.0;
    }

    _Use_decl_annotations_
    int64_t PatternTimer::GraceSpacing(int64_t tick) const noexcept
    {
        if (m_pattern == nullptr)
        {
            return 1;
        }

        auto const ms = static_cast<double>(std::clamp(m_pattern->GraceMs, MinimumGraceMs, MaximumGraceMs));
        return std::clamp<int64_t>(TicksForMs(tick, ms), 1, MaximumGraceTicks);
    }

    _Use_decl_annotations_
    uint16_t PatternTimer::GraceVelocity(uint16_t velocity) const noexcept
    {
        auto const percent = m_pattern != nullptr ? std::clamp(m_pattern->GraceVelocity, MinimumGraceVelocity, MaximumGraceVelocity) : uint8_t{ 50 };
        auto const softer = static_cast<int64_t>(velocity) * percent / 100;
        return static_cast<uint16_t>(std::clamp<int64_t>(softer, QuietestGrace, 65535));
    }
}
