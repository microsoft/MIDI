// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Live tempo (design section 77, idea 10 of section 66.3): Tempo to… ramps the tempo to a target
// over a number of bars, and the speed plays the whole song at a share of its tempo: Half tempo and
// Double tempo are 50 and 200 percent, and Slower, Faster and the speed slider pick any percent in
// between or beyond. Both are changes made while playing, not edits to the sequence. The playback
// engine plays them; this is the arithmetic, with no XAML, so the tests use it unchanged.
//
// Places here are unwrapped ticks (PlaybackEngine), which keep counting when the timeline loop goes
// round, so a ramp under way carries on across the loop. Tempos in LiveTempoPoint are the song's
// own, before Half tempo or Double tempo.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr int32_t MinimumTempoRampBars = 1;
    inline constexpr int32_t MaximumTempoRampBars = 64;

    // Kept short: past this many, what has played is folded into one point.
    inline constexpr size_t MaximumLiveTempoChanges = 64;

    // The speed range, the same as the MIDI Player's: 10 to 400 percent in whole percents. Slower
    // and Faster move by 5 percent.
    inline constexpr int32_t MinimumTempoScalePercent = 10;
    inline constexpr int32_t NormalTempoScalePercent = 100;
    inline constexpr int32_t MaximumTempoScalePercent = 400;
    inline constexpr int32_t TempoScaleStepPercent = 5;

    // How much of the song's tempo plays, as a whole percent. Half tempo and Double tempo are two
    // values of it, not a kind of their own. Not the performance effect Half time (section 74),
    // which plays T tracks at half speed while the tempo stays as it is.
    struct TempoScale
    {
        int32_t Percent{ NormalTempoScalePercent };

        static const TempoScale Normal;
        static const TempoScale Half;
        static const TempoScale Double;

        constexpr bool operator==(TempoScale const&) const noexcept = default;
    };

    inline constexpr TempoScale TempoScale::Normal{ NormalTempoScalePercent };
    inline constexpr TempoScale TempoScale::Half{ 50 };
    inline constexpr TempoScale TempoScale::Double{ 200 };

    // A scale of a percent, kept in range.
    TempoScale MakeTempoScale(_In_ int32_t percent) noexcept;

    // The next scale a number of steps of TempoScaleStepPercent away, on the steps: from 47, one
    // step faster is 50 and one step slower is 45. Kept in range.
    TempoScale SteppedTempoScale(_In_ TempoScale from, _In_ int32_t steps) noexcept;

    // The share of the song's tempo that plays, 1.0 for Normal. A scale out of range is kept in it.
    double TempoScaleFactor(_In_ TempoScale scale) noexcept;

    struct TempoScaleChange
    {
        int64_t AtUnwrapped{ 0 };
        TempoScale Scale{ TempoScale::Normal };
    };

    // From here, a tempo of its own in place of the song's, held or ramping to the next point, or
    // back to the song's own tempo.
    struct LiveTempoPoint
    {
        int64_t AtUnwrapped{ 0 };
        double BeatsPerMinute{ 120.0 };
        bool RampToNext{ false };
        bool FollowSong{ false };
    };

    // What's played in place of the song's tempo: the scale playback started with and each change
    // after it, and the points, oldest first.
    struct LiveTempo
    {
        TempoScale BaseScale{ TempoScale::Normal };
        std::vector<TempoScaleChange> ScaleChanges{};
        std::vector<LiveTempoPoint> Points{};
    };

    TempoScale LiveTempoScaleAt(_In_ LiveTempo const& live, _In_ int64_t unwrapped) noexcept;

    // The latest scale asked for, which may not have started yet.
    TempoScale LiveTempoScaleWanted(_In_ LiveTempo const& live) noexcept;

    // The live tempo at a place, in the song's terms, or nothing while the song's own plays.
    std::optional<double> LiveBaseTempoAt(_In_ LiveTempo const& live, _In_ int64_t unwrapped) noexcept;

    // Whether a tempo of its own plays at or after a place, rather than the song's.
    bool HasLiveTempoFrom(_In_ LiveTempo const& live, _In_ int64_t unwrapped) noexcept;

    // Where the last ramp ends, or nothing when the last point doesn't ramp.
    std::optional<LiveTempoPoint> LastLiveTempoTarget(_In_ LiveTempo const& live) noexcept;

    // Half tempo or Double tempo from a place on. Anything asked for after it goes.
    void SetLiveTempoScale(_Inout_ LiveTempo& live, _In_ int64_t atUnwrapped, _In_ TempoScale scale);

    // A ramp in the song's terms from one place to another, then held there. Anything asked for
    // after its start goes.
    void AddLiveTempoRamp(_Inout_ LiveTempo& live, _In_ int64_t startUnwrapped, _In_ int64_t endUnwrapped, _In_ double fromBeatsPerMinute, _In_ double toBeatsPerMinute);

    // Back to the song's own tempo from a place on.
    void ReturnToSongTempo(_Inout_ LiveTempo& live, _In_ int64_t atUnwrapped);

    // Playback jumped: the tempo playing where it jumped from carries on from where it went, and
    // anything still to come keeps its distance from it. Also folds what has played into one point
    // when from and to are the same.
    void ShiftLiveTempo(_Inout_ LiveTempo& live, _In_ int64_t fromUnwrapped, _In_ int64_t toUnwrapped);

    // Stop: the song's own tempo again. Half tempo or Double tempo stays as last asked for.
    void ClearLiveTempo(_Inout_ LiveTempo& live);

    // The tempo map a stretch of playback plays: the song's, with the live tempo over it. The
    // stretch starts at a tick on the timeline that's a place in unwrapped ticks; everything else is
    // worked out as if it carried on that way in both directions. Before a change, the map is
    // exactly what it would be without it, so the music already handed over keeps its times.
    std::vector<TempoPoint> LiveTempoMap(_In_ std::vector<TempoPoint> const& song, _In_ LiveTempo const& live, _In_ int64_t startTick, _In_ int64_t startUnwrapped);

    // How long a ramp of a number of bars is from a tick, to the bar line that many bars on.
    int64_t TempoRampLength(_In_ std::vector<MeterChange> const& meter, _In_ int64_t startTick, _In_ int32_t bars) noexcept;

    // Tempo to… with Write it into the song: a ramp from one tick to another, in the song's own
    // tempo map. Points between them go, so nothing interrupts it.
    void WriteTempoRamp(_Inout_ std::vector<TempoPoint>& tempo, _In_ int64_t startTick, _In_ int64_t endTick, _In_ double fromBeatsPerMinute, _In_ double toBeatsPerMinute);
}
