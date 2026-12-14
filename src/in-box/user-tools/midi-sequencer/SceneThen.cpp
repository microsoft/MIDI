// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SceneThen.h"

#include <algorithm>
#include <utility>

namespace midisequencer
{
    namespace
    {
        // Each count stops here, so a tiny loop can't keep it going.
        constexpr int64_t MaximumBarLines = 100000;

        // The next bar line playback crosses from a place: how far away it is, and where playback
        // is just after it. The loop going round is a bar line too.
        std::pair<int64_t, int64_t> NextBarLine(
            _In_ std::vector<MeterChange> const& meter,
            _In_ int64_t position,
            _In_ SceneLoop const& loop) noexcept
        {
            auto const next = TickAtBar(meter, BarPositionAtTick(meter, position).Bar + 1);

            if (loop.Enabled && loop.End > loop.Start && position < loop.End && next >= loop.End)
            {
                return { loop.End - position, loop.Start };
            }

            return { std::max<int64_t>(1, next - position), std::max(next, position + 1) };
        }
    }

    _Use_decl_annotations_
    SceneThenTarget SceneAfter(std::vector<Scene> const& scenes, size_t current, uint32_t draw) noexcept
    {
        SceneThenTarget target{};

        if (current >= scenes.size())
        {
            return target;
        }

        auto const count = scenes.size();
        auto const& then = scenes[current].Then;

        auto const launch = [&target](size_t scene)
        {
            target.Launches = true;
            target.Scene = scene;
        };

        switch (then.Action)
        {
        case SceneThenAction::Next:
            launch((current + 1) % count);
            break;

        case SceneThenAction::Previous:
            launch((current + count - 1) % count);
            break;

        case SceneThenAction::First:
            launch(0);
            break;

        case SceneThenAction::Pick:
        {
            auto const found = std::find_if(scenes.begin(), scenes.end(), [&then](Scene const& scene) { return !then.Scene.empty() && scene.Id == then.Scene; });

            if (found != scenes.end())
            {
                launch(static_cast<size_t>(found - scenes.begin()));
            }

            break;
        }

        case SceneThenAction::Random:
            launch(draw % count);
            break;

        case SceneThenAction::RandomOther:
            if (count >= 2)
            {
                auto scene = static_cast<size_t>(draw % (count - 1));
                launch(scene >= current ? scene + 1 : scene);
            }

            break;

        case SceneThenAction::Stop:
            target.Stops = true;
            break;

        case SceneThenAction::Nothing:
        default:
            break;
        }

        return target;
    }

    _Use_decl_annotations_
    int64_t TicksForBars(std::vector<MeterChange> const& meter, int64_t fromTick, int64_t bars, SceneLoop const& loop) noexcept
    {
        auto const count = std::clamp<int64_t>(bars, MinimumSceneThenBars, MaximumSceneThenBars);
        auto position = std::max<int64_t>(0, fromTick);
        int64_t ticks{ 0 };

        for (int64_t i = 0; i < count; ++i)
        {
            auto const [distance, after] = NextBarLine(meter, position, loop);
            ticks += distance;
            position = after;
        }

        return ticks;
    }

    _Use_decl_annotations_
    int64_t BarLinesBefore(std::vector<MeterChange> const& meter, int64_t fromTick, int64_t ticks, SceneLoop const& loop) noexcept
    {
        auto position = std::max<int64_t>(0, fromTick);
        int64_t elapsed{ 0 };
        int64_t count{ 0 };

        while (count < MaximumBarLines)
        {
            auto const [distance, after] = NextBarLine(meter, position, loop);

            if (elapsed + distance >= ticks)
            {
                break;
            }

            elapsed += distance;
            position = after;
            ++count;
        }

        return count;
    }

    _Use_decl_annotations_
    int64_t LongestSceneClip(Sequence const& sequence, size_t scene)
    {
        int64_t longest{ 0 };

        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            if (!track.IsFolder && scene < track.Slots.size() && !track.Slots[scene].empty())
            {
                if (auto const clip = FindClip(sequence, track.Slots[scene]); clip != nullptr)
                {
                    longest = std::max(longest, clip->Length);
                }
            }

            return true;
        });

        return longest;
    }

    _Use_decl_annotations_
    int64_t SceneThenTicks(Sequence const& sequence, size_t scene, int64_t fromTick, SceneLoop const& loop)
    {
        if (scene >= sequence.Scenes.size())
        {
            return 0;
        }

        auto const& then = sequence.Scenes[scene].Then;

        if (then.AfterLongestClip)
        {
            if (auto const longest = LongestSceneClip(sequence, scene); longest > 0)
            {
                return longest;
            }
        }

        return TicksForBars(sequence.Meter, fromTick, then.Bars, loop);
    }
}
