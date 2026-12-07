// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Detect beat and insert tempo (#1379), in the piano roll's Timing menu. A part played without the
// metronome doesn't line up with the bars. This finds the beat the person played and writes tempo
// changes so each beat they played lands on a beat of the song, then moves the notes to the new
// ticks so they still sound when they were played.
//
// Finding the beat is shared with the other MIDI apps (midi-app-shared\BeatFinder.h). This part is
// the Sequencer's own: the tempo map, and moving notes, clips and the rest of the song to it. Tap
// tempo uses the shared midiapp::TapTempo.
//
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "BeatFinder.h"
#include "SequenceModel.h"
#include "SequenceUndo.h"

namespace midisequencer
{
    // The note value the person felt as the beat while they played.
    enum class BeatNote : uint8_t
    {
        Quarter = 0,
        Eighth = 1,
        Half = 2,
    };

    int64_t BeatNoteTicks(_In_ BeatNote beat) noexcept;

    inline constexpr size_t MaximumDetectedTempoPoints = 2000;

    // Tempo changes, in quarter notes a minute, that put beat i at firstTick + i * beatTicks.
    // Neighboring beats within half a beat per minute of their average share one change
    // (midiapp::TemposForBeats). No more than maximumPoints, and always in the app's tempo range.
    std::vector<TempoPoint> TempoPointsForBeats(
        _In_ std::vector<double> const& beatSeconds,
        _In_ int64_t firstTick,
        _In_ int64_t beatTicks,
        _In_ size_t maximumPoints = MaximumDetectedTempoPoints);

    struct BeatTempoSettings
    {
        BeatNote Beat{ BeatNote::Quarter };

        // About how fast they played, in the song's beats per minute (quarter notes).
        double StartBeatsPerMinute{ 120.0 };

        midiapp::BeatFollow Drift{ midiapp::BeatFollow::Some };

        // False: the other tracks keep their bars and beats, and only this clip's notes move. True:
        // everything else in the song moves too, so it still sounds at the same time.
        bool KeepOthersInRealTime{ false };
    };

    enum class BeatTempoProblem : uint8_t
    {
        None = 0,
        NotNotes,           // not a notes clip
        Shared,             // the clip is used in more than one place
        Loops,              // the placement plays the clip more than once
        TooFewNotes,
        NoBeat,
    };

    // The edit, ready to apply. Only what changed is filled in.
    struct BeatTempoEdit
    {
        BeatTempoProblem Problem{ BeatTempoProblem::None };

        std::vector<TempoPoint> Tempo{};
        std::optional<std::vector<Track>> Tracks{};
        std::vector<Clip> Clips{};

        bool LyricsChanged{ false };
        std::optional<LyricsTrack> Lyrics{};
        bool HarmonyChanged{ false };
        std::optional<HarmonyTrack> Harmony{};
        bool TagsChanged{ false };
        std::vector<Tag> Tags{};

        // What was found, for the status line.
        size_t Beats{ 0 };
        size_t TempoChanges{ 0 };
        double SlowestBeatsPerMinute{ 0 };
        double FastestBeatsPerMinute{ 0 };
    };

    // Finds the beat in notes (the whole clip when notes is empty) of the clip placed at placement
    // on trackId, and works out the new tempo map and where everything goes.
    BeatTempoEdit PlanBeatTempo(
        _In_ Sequence const& sequence,
        _In_ std::wstring_view trackId,
        _In_ Placement const& placement,
        _In_ std::vector<Note> const& notes,
        _In_ BeatTempoSettings const& settings);

    // A whole clip before and after, for an edit that changes its notes, events, lanes and length
    // together.
    std::unique_ptr<SequenceChange> MakeWholeClipChange(_In_ Clip before, _In_ Clip after);

    // ---- tap tempo (the shared midiapp::TapTempo does the averaging) ----

    // Set the tempo after a pause this long, and only with this many taps.
    inline constexpr double TapTempoSetAfterSeconds = 2.0;
    inline constexpr size_t TapTempoMinimumTaps = 4;
}
