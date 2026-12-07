// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Finding the beat in notes played freely, from when each note started. Used by the Windows MIDI
// Sequencer's Detect beat and insert tempo, and written for anything else that hears notes, such
// as the MIDI Multitool's tapping with notes. Free of pch.h, WinRT and XAML, like TapTempo.h, so
// the unit tests compile it unchanged.
//
// 1. FindOnsets: notes that start within 30 ms of each other, such as a chord, are one onset,
//    weighted by how hard they were played.
// 2. EstimateBeatPeriod: how long a beat lasts, from the gaps between onsets near the start,
//    close to a guess.
// 3. TrackBeats: from a first beat, predict the next one, move it to the onset nearest the
//    prediction when there is one in reach, and let the beat length follow slowly or quickly.
// 4. TemposForBeats: the tempo between each pair of beats, joined where they barely differ.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace midiapp
{
    inline constexpr double OnsetMergeSeconds = 0.030;
    inline constexpr size_t MaximumBeatFinderHits = 200000;
    inline constexpr size_t MaximumFoundBeats = 20000;

    // A note start, or a group of them heard as one.
    struct Onset
    {
        double Seconds{ 0 };
        double Weight{ 1 };         // how hard it was played: 1 for full velocity, more for a chord
    };

    // Sorted by time. Hits within mergeSeconds of the first hit of a group are one onset, whose
    // weight is theirs added up.
    std::vector<Onset> FindOnsets(_In_ std::vector<Onset> hits, _In_ double mergeSeconds = OnsetMergeSeconds);

    // The beat length in seconds that best explains the gaps between onsets near the start, no
    // further from the guess than TapTempo lets a tapped interval be from the tempo in hand. 0
    // when there aren't enough onsets.
    double EstimateBeatPeriod(_In_ std::vector<Onset> const& onsets, _In_ double guessSeconds);

    // How far the tempo may wander while the person played.
    enum class BeatFollow : uint8_t
    {
        Steady = 0,         // close to one tempo: small changes, smoothed
        Some = 1,           // follows the playing, smoothed a little
        Free = 2,           // follows every beat
    };

    // Beat times in seconds, from the first beat to the last onset. The first beat is the onset in
    // the first two beats that lines up the most onsets after it, so a pickup note isn't taken for
    // the beat. A beat with no onset in reach stays where it was predicted. Empty when there isn't
    // anything to follow.
    std::vector<double> TrackBeats(_In_ std::vector<Onset> const& onsets, _In_ double periodSeconds, _In_ BeatFollow follow);

    // One tempo from a beat on.
    struct BeatTempo
    {
        size_t FirstBeat{ 0 };
        double BeatsPerMinute{ 0 };     // quarter notes a minute
    };

    // The tempo from each beat to the next, in quarter notes a minute when each beat is
    // quarterNotesPerBeat long. Neighboring beats whose tempos are within tolerance of their
    // average share one tempo, which keeps the group's first and last beats exactly where they
    // were played. The tolerance doubles until there are no more than maximumTempos. Values are
    // kept between minimum and maximum.
    std::vector<BeatTempo> TemposForBeats(
        _In_ std::vector<double> const& beatSeconds,
        _In_ double quarterNotesPerBeat,
        _In_ double minimumBeatsPerMinute,
        _In_ double maximumBeatsPerMinute,
        _In_ size_t maximumTempos,
        _In_ double tolerance = 0.5);
}
