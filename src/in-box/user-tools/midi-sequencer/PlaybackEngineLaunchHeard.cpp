// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What the launcher shows: the clip each track is heard playing. A launch takes over in the
// render, up to the look-ahead plus the device lead before anyone hears it. So the render keeps
// what played before its last switch, and the screen shows that, with the switch still pending,
// until the switch is heard. What the engine does at a launch doesn't change.
//
// When a second switch is rendered before the first is heard, the screen goes straight from the
// first clip to the third. The one between plays for less than the look-ahead and isn't shown.
//
// A scene's Then works the same way: it's queued a little ahead of the look-ahead, so the scene
// headers and the stage view keep showing the scene before it, counting down, until it's heard.

#include "PlaybackEngine.h"

#include <algorithm>
#include <utility>

namespace midisequencer
{
    _Use_decl_annotations_
    void PlaybackEngine::KeepHeardLaunchLocked(TrackLaunch& state, int64_t switchUnwrapped, uint64_t now) noexcept
    {
        // The clip heard now is the one before the last switch until that switch is heard, and
        // what the render plays after it.
        if (!state.Replaced || state.ReplacedAtUnwrapped <= Unwrap(TickAtTimestamp(now)))
        {
            state.HeardMode = state.Mode;
            std::swap(state.HeardClipId, state.ClipId);
            state.HeardSlot = state.Slot;
            state.HeardClipStartUnwrapped = state.ClipStartUnwrapped;
        }

        state.Replaced = true;
        state.ReplacedAtUnwrapped = switchUnwrapped;
    }

    std::vector<TrackLaunchView> PlaybackEngine::LaunchState() const
    {
        std::scoped_lock guard{ m_lock };

        std::vector<TrackLaunchView> views{};

        auto const nowUnwrapped = m_playing && m_clock.Now ? Unwrap(TickAtTimestamp(m_clock.Now())) : m_segment.UnwrappedStart;

        for (auto const& [id, state] : m_launch)
        {
            auto const unheard = m_playing && state.Replaced && nowUnwrapped < state.ReplacedAtUnwrapped;

            if (!unheard && state.Mode == TrackPlayMode::Timeline && !state.Pending)
            {
                continue;
            }

            TrackLaunchView view{};
            view.TrackId = id;
            view.Rendered = TrackLaunchPlay{ state.Mode, state.ClipId, state.Slot, state.Pending };
            auto clipStart = state.ClipStartUnwrapped;

            if (unheard)
            {
                // The switch the render made is the one waiting. Anything queued after it waits
                // behind it, and shows once the switch is heard.
                view.Mode = state.HeardMode;
                view.ClipId = state.HeardClipId;
                view.Slot = state.HeardSlot;
                view.Pending = true;
                view.PendingMode = state.Mode;
                view.PendingClipId = state.ClipId;
                view.PendingSlot = state.Slot;
                view.PendingTick = std::max(Wrap(state.ReplacedAtUnwrapped), m_segment.StartTick);
                clipStart = state.HeardClipStartUnwrapped;
            }
            else
            {
                view.Mode = state.Mode;
                view.ClipId = state.ClipId;
                view.Slot = state.Slot;
                view.Pending = state.Pending;
                view.PendingMode = state.PendingMode;
                view.PendingClipId = state.PendingClipId;
                view.PendingSlot = state.PendingSlot;
                view.PendingTick = Wrap(state.PendingAtUnwrapped);
            }

            if (view.Mode == TrackPlayMode::Clip && m_sequence != nullptr && m_playing)
            {
                if (auto const clip = FindClip(*m_sequence, view.ClipId); clip != nullptr && clip->Length > 0)
                {
                    auto const into = nowUnwrapped - clipStart;

                    if (into >= 0)
                    {
                        view.Progress = clip->Loop || into < clip->Length
                            ? static_cast<double>(into % clip->Length) / static_cast<double>(clip->Length)
                            : 1.0;
                        view.Pass = static_cast<uint64_t>(into / clip->Length);
                    }
                }
            }

            views.push_back(std::move(view));
        }

        return views;
    }

    _Use_decl_annotations_
    void PlaybackEngine::KeepHeardSceneLocked(int64_t switchUnwrapped, uint64_t now)
    {
        auto& heard = m_sceneHeard;

        if (!heard.Replaced || heard.AtUnwrapped <= Unwrap(TickAtTimestamp(now)))
        {
            heard.Follow = m_sceneFollow;
            heard.Follow.AtUnwrapped = switchUnwrapped;
            heard.Launches = m_sceneLaunches;
            heard.ByThen = m_sceneLaunchByThen;
        }

        heard.Replaced = true;
        heard.AtUnwrapped = switchUnwrapped;
    }

    SceneThenView PlaybackEngine::SceneThenState() const
    {
        std::scoped_lock guard{ m_lock };

        auto const& heard = m_sceneHeard;

        if (heard.Replaced && m_playing && m_clock.Now)
        {
            auto const now = m_clock.Now();
            auto const nowUnwrapped = now >= m_segment.StartTimestamp ? Unwrap(TickAtTimestamp(now)) : m_segment.UnwrappedStart;

            if (nowUnwrapped < heard.AtUnwrapped)
            {
                return SceneThenViewLocked(heard.Follow, heard.Launches, heard.ByThen);
            }
        }

        return SceneThenViewLocked(m_sceneFollow, m_sceneLaunches, m_sceneLaunchByThen);
    }
}
