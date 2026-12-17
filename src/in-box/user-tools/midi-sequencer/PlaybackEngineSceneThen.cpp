// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A scene's Then in the playback engine (design section 71): the scene launched last, where its
// Then goes and when, and launching that scene exactly on time. SceneThen.h has the counting.
//
// The launch is queued a little ahead of the look-ahead, before any track has handed over the
// place it's due, so every track switches exactly there, as a launch by hand quantized to that
// point would. Each switch ends the notes the track was playing there, as any launch does.

#include "PlaybackEngine.h"

#include <algorithm>
#include <limits>

namespace midisequencer
{
    SceneLoop PlaybackEngine::PlaybackLoop() const noexcept
    {
        return SceneLoop{ m_settings.LoopEnabled && !m_following, m_settings.LoopStart, m_settings.LoopEnd };
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::WrapAhead(int64_t unwrapped) const noexcept
    {
        auto tick = Wrap(unwrapped);
        auto const end = SegmentEnd();

        if (end != std::numeric_limits<int64_t>::max() && tick >= end)
        {
            tick = m_settings.LoopStart + (tick - end);
        }

        return std::max<int64_t>(0, tick);
    }

    _Use_decl_annotations_
    void PlaybackEngine::FollowSceneLocked(int32_t slot, bool started, int64_t startUnwrapped)
    {
        m_sceneFollow = SceneFollow{};

        if (m_sequence == nullptr || slot < 0 || static_cast<size_t>(slot) >= m_sequence->Scenes.size())
        {
            return;
        }

        m_sceneFollow.SceneId = m_sequence->Scenes[static_cast<size_t>(slot)].Id;
        m_sceneFollow.Slot = slot;
        m_sceneFollow.Started = started;
        m_sceneFollow.StartUnwrapped = startUnwrapped;
        m_sceneFollow.StartTick = started ? WrapAhead(startUnwrapped) : 0;
        m_sceneFollow.Draw = static_cast<uint32_t>(m_sceneRandom());

        // A Then's launch says so after this.
        ++m_sceneLaunches;
        m_sceneLaunchByThen = false;

        PlanSceneThenLocked();
    }

    // Play and a jump start the launched clips again from their beginning, so the count starts
    // again with them.
    void PlaybackEngine::RestartSceneThenLocked()
    {
        if (m_sceneFollow.Slot < 0)
        {
            return;
        }

        m_sceneFollow.Started = true;
        m_sceneFollow.StartUnwrapped = m_segment.UnwrappedStart;
        m_sceneFollow.StartTick = m_segment.StartTick;
        PlanSceneThenLocked();
    }

    // Worked out again after each edit and each change to the loop, from where the scene started,
    // so changing a scene's Then while it plays takes effect at once. A deleted scene ends it.
    void PlaybackEngine::PlanSceneThenLocked()
    {
        auto& follow = m_sceneFollow;
        follow.Counting = false;
        follow.Target = SceneThenTarget{};

        if (follow.Slot < 0 || m_sequence == nullptr)
        {
            return;
        }

        auto const& scenes = m_sequence->Scenes;
        auto const found = std::find_if(scenes.begin(), scenes.end(), [&follow](Scene const& scene) { return scene.Id == follow.SceneId; });

        if (found == scenes.end())
        {
            follow = SceneFollow{};
            return;
        }

        auto const index = static_cast<size_t>(found - scenes.begin());
        follow.Slot = static_cast<int32_t>(index);

        if (!follow.Started)
        {
            return;
        }

        follow.Target = SceneAfter(scenes, index, follow.Draw);

        if (!follow.Target.Launches && !follow.Target.Stops)
        {
            return;
        }

        follow.AtUnwrapped = follow.StartUnwrapped + std::max<int64_t>(1, SceneThenTicks(*m_sequence, index, follow.StartTick, PlaybackLoop()));
        follow.Counting = true;
    }

    _Use_decl_annotations_
    void PlaybackEngine::FireSceneThenIfDue(uint64_t now)
    {
        if (!m_playing || m_sequence == nullptr)
        {
            return;
        }

        // A few in a row only when bars go by faster than the engine sweeps.
        for (int guard = 0; guard < 4 && m_sceneFollow.Counting; ++guard)
        {
            auto const ahead = static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + LongestLeadMicroseconds() + 2ull * m_settings.SweepMicroseconds;
            auto const horizon = now + ahead * m_clock.TicksPerSecond / 1000000;

            if (m_sceneFollow.AtUnwrapped > Unwrap(TickAtTimestamp(horizon)))
            {
                return;
            }

            // Exactly where it's due, unless a track has already handed over past it.
            auto at = m_sceneFollow.AtUnwrapped;

            for (auto const& [id, until] : m_renderedUntil)
            {
                at = std::max(at, Unwrap(until));
            }

            auto const target = m_sceneFollow.Target;
            auto const& scenes = m_sequence->Scenes;
            auto const launches = target.Launches && target.Scene < scenes.size();
            auto const slot = launches ? static_cast<int32_t>(target.Scene) : -1;

            // The screen shows the scene before it until this is heard.
            KeepHeardSceneLocked(at, now);

            // Every track takes part, as in a launch by hand: an empty slot stops its track, and
            // Stop stops them all.
            ForEachTrack(*m_sequence, [this, &target, launches, slot, at](Track const& track, size_t)
            {
                if (!track.IsFolder)
                {
                    auto const clipId = launches && target.Scene < track.Slots.size() ? track.Slots[target.Scene] : std::wstring{};
                    auto& state = m_launch[track.Id];
                    state.Pending = true;
                    state.PendingMode = clipId.empty() ? TrackPlayMode::Stopped : TrackPlayMode::Clip;
                    state.PendingClipId = clipId;
                    state.PendingSlot = clipId.empty() ? -1 : slot;
                    state.PendingAtUnwrapped = at;
                }

                return true;
            });

            if (!launches)
            {
                m_sceneFollow = SceneFollow{};
                return;
            }

            // A performance being recorded notes it like a scene launched by hand.
            if (m_tap != nullptr && m_tapWaiting.size() < 256)
            {
                PerformanceEvent marker{};
                marker.Kind = PerformanceEventKind::Marker;
                marker.Marker = PerformanceMarkerKind::Scene;
                marker.Amount = slot;
                marker.Text = scenes[target.Scene].Name;
                m_tapWaiting.emplace_back(at, std::move(marker));
            }

            FollowSceneLocked(slot, true, at);
            m_sceneLaunchByThen = true;
        }
    }

    SceneThenView PlaybackEngine::RenderedSceneThenState() const
    {
        std::scoped_lock guard{ m_lock };
        return SceneThenViewLocked(m_sceneFollow, m_sceneLaunches, m_sceneLaunchByThen);
    }

    _Use_decl_annotations_
    SceneThenView PlaybackEngine::SceneThenViewLocked(SceneFollow const& follow, uint64_t launches, bool byThen) const
    {
        SceneThenView view{};
        view.Scene = follow.Slot;
        view.Launches = launches;
        view.ByThen = byThen;
        view.Started = follow.Slot >= 0 && follow.Started && m_playing;
        view.StartsAt = follow.StartUnwrapped;

        if (!follow.Counting || !m_playing || m_sequence == nullptr || !m_clock.Now)
        {
            return view;
        }

        view.Counting = true;
        view.Stops = follow.Target.Stops;
        view.NextScene = follow.Target.Launches ? static_cast<int32_t>(follow.Target.Scene) : -1;
        view.NextAt = follow.AtUnwrapped;

        // Counted from now, or from where the scene starts if it hasn't yet.
        auto const now = m_clock.Now();
        auto const nowUnwrapped = now >= m_segment.StartTimestamp ? Unwrap(TickAtTimestamp(now)) : m_segment.UnwrappedStart;
        auto const from = std::max(nowUnwrapped, follow.StartUnwrapped);
        auto const fromTick = from == follow.StartUnwrapped ? follow.StartTick : WrapAhead(from);
        auto const left = follow.AtUnwrapped - from;

        view.BarsLeft = left > 0 ? BarLinesBefore(m_sequence->Meter, fromTick, left, PlaybackLoop()) + 1 : 0;

        auto const length = follow.AtUnwrapped - follow.StartUnwrapped;
        view.Progress = length > 0 ? std::clamp(static_cast<double>(from - follow.StartUnwrapped) / static_cast<double>(length), 0.0, 1.0) : 1.0;

        return view;
    }

    // ---- performance states (design section 80) ----

    int64_t PlaybackEngine::StateRecallHorizonLocked() const
    {
        // What's handed over already, the look-ahead and the longest device lead, and 50 ms more,
        // since the window looks again only with its next frame.
        constexpr uint64_t WindowMicroseconds = 50000;

        auto const now = m_clock.Now();
        auto const ahead = static_cast<uint64_t>(m_settings.LookAheadMicroseconds) + LongestLeadMicroseconds() + WindowMicroseconds;
        return std::max(TickAtTimestamp(now + ahead * m_clock.TicksPerSecond / 1000000), LiveTempoEarliestLocked());
    }

    int64_t PlaybackEngine::UnwrappedPositionTick() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || !m_clock.Now)
        {
            return m_segment.UnwrappedStart;
        }

        auto const now = m_clock.Now();
        return now >= m_segment.StartTimestamp ? Unwrap(TickAtTimestamp(now)) : m_segment.UnwrappedStart;
    }

    int64_t PlaybackEngine::StateRecallLead() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || !m_clock.Now)
        {
            return 0;
        }

        auto const now = m_clock.Now();
        auto const position = now >= m_segment.StartTimestamp ? TickAtTimestamp(now) : m_segment.StartTick;
        return std::max<int64_t>(0, StateRecallHorizonLocked() - position);
    }

    int64_t PlaybackEngine::NextUnplayedBar() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || !m_clock.Now)
        {
            return m_segment.UnwrappedStart;
        }

        return Unwrap(NextBarLocked(StateRecallHorizonLocked()));
    }

    _Use_decl_annotations_
    void PlaybackEngine::MarkPerformanceState(std::wstring const& name)
    {
        std::scoped_lock guard{ m_lock };

        if (m_tap == nullptr || !m_playing || m_tapWaiting.size() >= 256)
        {
            return;
        }

        PerformanceEvent marker{};
        marker.Kind = PerformanceEventKind::Marker;
        marker.Marker = PerformanceMarkerKind::State;
        marker.Text = name;
        m_tapWaiting.emplace_back(Unwrap(std::max(FurthestRendered(), m_tapUntil)), std::move(marker));
    }
}