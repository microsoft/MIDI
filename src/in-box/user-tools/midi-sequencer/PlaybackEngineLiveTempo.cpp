// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Live tempo (design section 77): Tempo to…, Back to song tempo, Half tempo and Double tempo.
// LiveTempo.h has the arithmetic. Here the engine keeps the tempo map each stretch of playback
// plays (m_tempoPoints, and m_tempo made from it), so everything timed by the map follows: the
// tracks, the metronome, the clock outputs' pulses and their MIDI 2.0 Set Tempo messages, and a
// performance being recorded. A change only starts past everything already handed over, so the
// map before it stays exactly as it was and nothing already sent moves. Notes already started end
// when they were going to, so a change can't leave one sounding.

#include "PlaybackEngine.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    void PlaybackEngine::RebuildTempoLocked()
    {
        if (m_sequence == nullptr)
        {
            return;
        }

        auto const plain = m_liveTempo.Points.empty() && m_liveTempo.ScaleChanges.empty() && m_liveTempo.BaseScale == TempoScale::Normal;

        m_tempoPoints = plain
            ? m_sequence->Tempo
            : LiveTempoMap(m_sequence->Tempo, m_liveTempo, m_segment.StartTick, m_segment.UnwrappedStart);

        if (m_tempoPoints.empty())
        {
            m_tempoPoints.push_back(TempoPoint{});
        }

        m_tempo = TempoMap{ m_tempoPoints };
        m_fastestTempo = FastestTempo(m_tempoPoints);
    }

    // Past what the tracks, the metronome, the clock outputs and a performance being recorded
    // have been handed, on the timeline.
    int64_t PlaybackEngine::LiveTempoEarliestLocked() const
    {
        return std::max({ FurthestRendered(), m_clockUntil, m_metronomeUntil, m_tapUntil });
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextBarLocked(int64_t tick) const
    {
        auto point = tick;

        if (m_sequence != nullptr && !m_sequence->Meter.empty())
        {
            auto const position = BarPositionAtTick(m_sequence->Meter, tick);
            auto const onBar = position.Beat == 1 && position.TicksIntoBeat == 0;
            point = TickAtBar(m_sequence->Meter, position.Bar + (onBar ? 0 : 1));
        }

        // Past the loop's end, the next bar playback reaches is the loop's start.
        return std::min(point, SegmentEnd());
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextBeatLocked(int64_t tick) const
    {
        auto point = tick;

        if (m_sequence != nullptr && !m_sequence->Meter.empty())
        {
            auto const position = BarPositionAtTick(m_sequence->Meter, tick);

            if (position.TicksIntoBeat != 0)
            {
                point = tick + (TicksPerBeat(MeterAtTick(m_sequence->Meter, tick)) - position.TicksIntoBeat);
            }
        }

        return std::min(point, SegmentEnd());
    }

    _Use_decl_annotations_
    TempoRampPlan PlaybackEngine::PlanTempoRampLocked(int32_t bars, int64_t& startUnwrapped) const
    {
        TempoRampPlan plan{};

        auto const point = NextBarLocked(m_playing ? LiveTempoEarliestLocked() : m_segment.StartTick);
        startUnwrapped = Unwrap(point);

        plan.StartTick = point >= SegmentEnd() ? m_settings.LoopStart : point;
        plan.EndTick = plan.StartTick + TempoRampLength(m_sequence->Meter, plan.StartTick, bars);
        plan.Factor = TempoScaleFactor(LiveTempoScaleAt(m_liveTempo, startUnwrapped));

        auto const live = LiveBaseTempoAt(m_liveTempo, startUnwrapped);
        plan.FromBeatsPerMinute = live.has_value() ? *live : TempoMap{ m_sequence->Tempo }.BeatsPerMinuteAtTick(plan.StartTick);

        return plan;
    }

    // A performer who keeps changing the tempo for hours gets a list that stays short: what has
    // played folds into one point, and this stretch of playback starts again where the music is.
    void PlaybackEngine::FoldLiveTempoIfLongLocked()
    {
        if (!m_playing || !m_clock.Now || m_liveTempo.Points.size() + m_liveTempo.ScaleChanges.size() < MaximumLiveTempoChanges)
        {
            return;
        }

        auto const now = m_clock.Now();

        if (now < m_segment.StartTimestamp)
        {
            return;
        }

        auto const tick = std::max(m_segment.StartTick, TickAtTimestamp(now));
        auto const at = TimestampAtTick(tick);
        auto const unwrapped = Unwrap(tick);

        m_history.push_back(m_segment);
        m_history.back().Tempo = std::make_shared<TempoMap const>(m_tempo);

        if (m_history.size() > 8)
        {
            m_history.erase(m_history.begin());
        }

        ShiftLiveTempo(m_liveTempo, unwrapped, unwrapped);

        m_segment.StartTick = tick;
        m_segment.StartTimestamp = at;
        m_segment.UnwrappedStart = unwrapped;
        RebuildTempoLocked();
        m_segment.StartSeconds = m_tempo.SecondsAtTick(tick);
    }

    _Use_decl_annotations_
    bool PlaybackEngine::RampTempo(double beatsPerMinute, int32_t bars)
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || m_following || m_sequence == nullptr || !m_clock.Now || !std::isfinite(beatsPerMinute))
        {
            return false;
        }

        FoldLiveTempoIfLongLocked();

        int64_t start{ 0 };
        auto const plan = PlanTempoRampLocked(bars, start);

        AddLiveTempoRamp(m_liveTempo, start, start + (plan.EndTick - plan.StartTick), plan.FromBeatsPerMinute, beatsPerMinute / plan.Factor);
        RebuildTempoLocked();
        return true;
    }

    bool PlaybackEngine::ReturnToSongTempo()
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || m_following || m_sequence == nullptr || !m_clock.Now)
        {
            return false;
        }

        FoldLiveTempoIfLongLocked();

        midisequencer::ReturnToSongTempo(m_liveTempo, Unwrap(NextBarLocked(LiveTempoEarliestLocked())));
        RebuildTempoLocked();
        return true;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetTempoScale(TempoScale scale)
    {
        std::scoped_lock guard{ m_lock };

        if (m_following || m_sequence == nullptr)
        {
            return;
        }

        scale = MakeTempoScale(scale.Percent);

        if (!m_playing || !m_clock.Now)
        {
            m_liveTempo.BaseScale = scale;
            m_liveTempo.ScaleChanges.clear();
            RebuildTempoLocked();
            m_segment.StartSeconds = m_tempo.SecondsAtTick(m_segment.StartTick);
            return;
        }

        FoldLiveTempoIfLongLocked();

        SetLiveTempoScale(m_liveTempo, Unwrap(NextBeatLocked(LiveTempoEarliestLocked())), scale);
        RebuildTempoLocked();
    }

    LiveTempoView PlaybackEngine::LiveTempoState() const
    {
        std::scoped_lock guard{ m_lock };

        LiveTempoView view{};
        view.Scale = LiveTempoScaleWanted(m_liveTempo);

        if (m_following)
        {
            view.BeatsPerMinute = m_followTicksPerSecond > 0
                ? m_followTicksPerSecond * 60.0 / static_cast<double>(TicksPerQuarterNote)
                : m_tempo.BeatsPerMinuteAtTick(m_segment.StartTick);
            return view;
        }

        if (!m_playing || !m_clock.Now)
        {
            view.BeatsPerMinute = m_tempo.BeatsPerMinuteAtTick(m_segment.StartTick);
            return view;
        }

        auto const now = m_clock.Now();
        auto const tick = now >= m_segment.StartTimestamp ? std::max(m_segment.StartTick, TickAtTimestamp(now)) : m_segment.StartTick;
        auto const unwrapped = Unwrap(tick);

        view.Live = HasLiveTempoFrom(m_liveTempo, unwrapped);
        view.BeatsPerMinute = m_tempo.BeatsPerMinuteAtTick(tick);

        if (auto const target = LastLiveTempoTarget(m_liveTempo); target.has_value() && target->AtUnwrapped > unwrapped)
        {
            view.Ramping = true;
            view.TargetBeatsPerMinute = std::clamp(target->BeatsPerMinute * TempoScaleFactor(LiveTempoScaleAt(m_liveTempo, target->AtUnwrapped)), MinimumBeatsPerMinute, MaximumBeatsPerMinute);
        }

        return view;
    }

    _Use_decl_annotations_
    std::optional<TempoRampPlan> PlaybackEngine::PlanTempoRamp(int32_t bars) const
    {
        std::scoped_lock guard{ m_lock };

        if (m_following || m_sequence == nullptr)
        {
            return std::nullopt;
        }

        int64_t start{ 0 };
        return PlanTempoRampLocked(bars, start);
    }
}
