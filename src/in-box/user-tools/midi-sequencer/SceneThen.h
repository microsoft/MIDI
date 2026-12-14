// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A scene's Then (design section 71): which scene a scene launches by itself once it has played
// a while, and how long that is, counted in bars across meter changes and the timeline loop.
// No XAML, so the tests use it. The engine does the launching (PlaybackEngineSceneThen.cpp).

#include <sal.h>

#include <cstdint>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // Where a scene's Then goes: another scene, every track stopping, or nowhere.
    struct SceneThenTarget
    {
        bool Launches{ false };
        bool Stops{ false };
        size_t Scene{ 0 };
    };

    // The scene after the current one for its Then. Draw is a random number, used by Random and
    // Random other. Next and Previous go round at the ends. A picked scene that's gone, Random
    // other with one scene, and Nothing go nowhere.
    SceneThenTarget SceneAfter(_In_ std::vector<Scene> const& scenes, _In_ size_t current, _In_ uint32_t draw) noexcept;

    // The timeline loop as playback goes round it: from End back to Start, for playback that's
    // before End.
    struct SceneLoop
    {
        bool Enabled{ false };
        int64_t Start{ 0 };
        int64_t End{ 0 };
    };

    // How many ticks of playback from a place on the timeline it takes to cross a number of bar
    // lines. The loop's end counts as a bar line, so a loop that isn't a whole number of bars
    // makes a short bar. Bars are kept between MinimumSceneThenBars and MaximumSceneThenBars.
    int64_t TicksForBars(
        _In_ std::vector<MeterChange> const& meter,
        _In_ int64_t fromTick,
        _In_ int64_t bars,
        _In_ SceneLoop const& loop) noexcept;

    // How many bar lines playback crosses from a place on the timeline before it has gone a
    // number of ticks. One that falls exactly at the end isn't counted.
    int64_t BarLinesBefore(
        _In_ std::vector<MeterChange> const& meter,
        _In_ int64_t fromTick,
        _In_ int64_t ticks,
        _In_ SceneLoop const& loop) noexcept;

    // The length of the longest clip in a scene, or 0 when it has none.
    int64_t LongestSceneClip(_In_ Sequence const& sequence, _In_ size_t scene);

    // How many ticks of playback a scene launched at a place on the timeline plays before its
    // Then: its bars, or its longest clip once through.
    int64_t SceneThenTicks(
        _In_ Sequence const& sequence,
        _In_ size_t scene,
        _In_ int64_t fromTick,
        _In_ SceneLoop const& loop);

    // A scene's Then as it stands now, for the launcher's scene headers and the stage view: the
    // scene launched last, by hand or by a Then, and where its Then goes and when.
    struct SceneThenView
    {
        // The scene launched last, or -1 for none (or after Back to timeline).
        int32_t Scene{ -1 };

        // Its Then is counting while playing. When it isn't, the rest means nothing.
        bool Counting{ false };

        // Where it goes: every track stops, or this scene starts.
        bool Stops{ false };
        int32_t NextScene{ -1 };

        // Bars to go, the one playing now counted, so it's 1 during the last bar.
        int64_t BarsLeft{ 0 };

        // How far through, 0 to 1.
        double Progress{ 0 };

        // For performance states (design section 80). Counts every scene launch, by hand or by
        // a Then, so the window can tell a new one from the last; ByThen says the last was a
        // Then's.
        uint64_t Launches{ 0 };
        bool ByThen{ false };

        // Whether the scene launched last has a place it takes over yet (it hasn't while
        // stopped), and that place as an unwrapped tick (PlaybackEngine::UnwrappedPositionTick).
        bool Started{ false };
        int64_t StartsAt{ 0 };

        // While Counting: the unwrapped tick where the Then launches the next scene or stops.
        int64_t NextAt{ 0 };
    };
}
