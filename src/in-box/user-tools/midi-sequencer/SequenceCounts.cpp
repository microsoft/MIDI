// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequenceCounts.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        // How many times something at this tick in the clip plays in a placement this long.
        size_t TimesPlayed(int64_t tick, int64_t clipLength, int64_t playLength, bool loop) noexcept
        {
            if (tick < 0 || tick >= playLength || tick >= clipLength)
            {
                return 0;
            }

            if (!loop)
            {
                return 1;
            }

            return static_cast<size_t>((playLength - 1 - tick) / clipLength) + 1;
        }
    }

    _Use_decl_annotations_
    EventCounts CountClipEvents(Clip const& clip) noexcept
    {
        return EventCounts{ clip.Notes.size(), clip.Events.size() };
    }

    _Use_decl_annotations_
    TrackCounts CountTrackEvents(Sequence const& sequence, Track const& track) noexcept
    {
        TrackCounts counts{};

        if (track.IsFolder)
        {
            return counts;
        }

        for (auto const& placement : track.Timeline)
        {
            ++counts.Placements;

            auto const clip = FindClip(sequence, placement.ClipId);

            if (clip == nullptr || clip->Length <= 0)
            {
                continue;
            }

            auto const playLength = placement.Length > 0 ? placement.Length : clip->Length;

            for (auto const& note : clip->Notes)
            {
                counts.Played.Notes += TimesPlayed(note.Tick, clip->Length, playLength, clip->Loop);
            }

            for (auto const& event : clip->Events)
            {
                counts.Played.OtherEvents += TimesPlayed(event.Tick, clip->Length, playLength, clip->Loop);
            }
        }

        return counts;
    }
}
