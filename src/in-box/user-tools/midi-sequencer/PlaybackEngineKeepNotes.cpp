// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keep played notes in the key (design section 78): the key and the chord a note played live
// lands in. KeepPlayedNotes.h moves the notes.

#include "PlaybackEngine.h"

namespace midisequencer
{
    _Use_decl_annotations_
    PlayedHarmony PlaybackEngine::PlayedHarmonyAt(uint64_t timestamp) const
    {
        std::scoped_lock guard{ m_lock };
        PlayedHarmony harmony{};

        if (m_sequence == nullptr)
        {
            return harmony;
        }

        // Stopped, it's where the next Play starts, with the chord it starts with.
        auto unwrapped = m_segment.UnwrappedStart;
        auto playing = false;

        if (m_playing && m_clock.Now)
        {
            auto const now = m_clock.Now();
            auto const at = timestamp == 0 || timestamp > now ? now : timestamp;
            unwrapped = at < m_segment.StartTimestamp ? m_segment.UnwrappedStart : Unwrap(TickAtTimestamp(at));
            playing = true;
        }

        auto const tick = Wrap(unwrapped);

        RenderOptions options{};
        SetLiveChordOptions(unwrapped, options);

        LiveHarmony live{};
        live.Chord = options.LiveChord;
        live.ChordStart = options.LiveChordStart;
        live.ChordsEndBy = options.ChordsEndBy;

        harmony.Written.Key = PlayingKeyAt(*m_sequence, live, tick, false);
        harmony.Written.Chord = PlayingChordAt(*m_sequence, live, tick);

        // Live transpose moves only what plays, and only while the global button is on.
        auto const amount = playing && m_sequence->LiveTranspose ? TransposeAt(unwrapped) : 0;

        if (amount == 0)
        {
            harmony.Moved = harmony.Written;
            return harmony;
        }

        live.Shift = amount;
        live.ShiftInScaleSteps = m_transposeSettings.Mode == TransposeMode::ScaleSteps;
        live.NoTransposeKey = m_transposeSettings.NoTransposeKey;
        harmony.Moved.Key = PlayingKeyAt(*m_sequence, live, tick, true);
        harmony.Moved.Chord = PlayingChordAt(*m_sequence, live, tick);
        return harmony;
    }
}
