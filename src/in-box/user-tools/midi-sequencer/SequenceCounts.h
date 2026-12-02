// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// How many events a clip holds and a track plays (#1352), for the inspector and the track's
// tooltip. No XAML here, so the tests compile it unchanged.

#include <sal.h>

#include <cstddef>

#include "SequenceModel.h"

namespace midisequencer
{
    struct EventCounts
    {
        size_t Notes{ 0 };
        size_t OtherEvents{ 0 };            // messages other than notes: controllers, program changes...
    };

    // What the clip holds, once through.
    EventCounts CountClipEvents(_In_ Clip const& clip) noexcept;

    struct TrackCounts
    {
        size_t Placements{ 0 };             // clips on its timeline, a clip placed twice counted twice
        EventCounts Played{};               // what those placements play
    };

    // What a track's timeline plays. A looped clip counts each time round, and a placement cut
    // short counts only what plays before it stops. Folders count nothing.
    TrackCounts CountTrackEvents(_In_ Sequence const& sequence, _In_ Track const& track) noexcept;
}
