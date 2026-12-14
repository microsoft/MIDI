// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Chords from the keyboard in the playback engine (design section 69): when a chord played on the
// transpose keyboard takes effect, what each piece of a track is rendered with, and ending the
// notes made from the chord before. LiveChords.h has the chords themselves.

#include "PlaybackEngine.h"

#include <algorithm>
#include <limits>

namespace midisequencer
{
    namespace
    {
        constexpr int64_t NeverChanges = std::numeric_limits<int64_t>::max();
        constexpr int64_t NeverLeftTheRow = std::numeric_limits<int64_t>::min();

        // Chords played faster than the music plays: the oldest settle into where it started.
        constexpr size_t MaximumWaitingChords = 64;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetLiveChord(uint64_t timestamp, std::optional<KeyboardChord> const& chord, bool rightAway)
    {
        std::scoped_lock guard{ m_lock };

        // Stopped, it's what the next Play starts with.
        if (!m_playing || !m_clock.Now)
        {
            ResetLiveChordLocked(chord);
            return;
        }

        auto const now = m_clock.Now();
        auto const at = timestamp == 0 || timestamp > now ? now : timestamp;

        // A chord played before this stretch of playback began counts from its start.
        auto const tick = at >= m_segment.StartTimestamp ? std::max(m_segment.StartTick, TickAtTimestamp(at)) : m_segment.StartTick;
        auto const when = rightAway ? TransposeTakesEffect::RightAway : m_transposeSettings.TakesEffect;
        auto effect = TransposeTakesEffectAt(m_sequence != nullptr ? m_sequence->Meter : std::vector<MeterChange>{ MeterChange{} }, tick, when);

        // Never inside what's already been handed over, so the new chord's first notes can't be
        // missed, and a bar line past the loop's end is where the loop goes round.
        effect = std::min(std::max(effect, FurthestRendered()), SegmentEnd());
        auto const unwrapped = Unwrap(effect);

        // A later chord replaces one still waiting. The same chord again changes nothing.
        std::erase_if(m_liveChordChanges, [unwrapped](LiveChordChange const& change) { return change.AtUnwrapped >= unwrapped; });

        if (LiveChordAt(unwrapped).Chord == chord)
        {
            return;
        }

        m_liveChordChanges.push_back(LiveChordChange{ unwrapped, chord });

        // Notes the old chord already started end where the new one takes over.
        EndChordNotesAt(unwrapped);

        // A performance being recorded notes the change where it takes effect.
        if (m_tap != nullptr)
        {
            std::erase_if(m_tapWaiting, [unwrapped](auto const& waiting)
            {
                return waiting.first >= unwrapped && waiting.second.Marker == PerformanceMarkerKind::Chord;
            });

            if (m_tapWaiting.size() < 256)
            {
                m_tapWaiting.emplace_back(unwrapped, LiveChordMarker(chord, effect));
            }
        }

        while (m_liveChordChanges.size() > MaximumWaitingChords)
        {
            m_liveChordBase = std::move(m_liveChordChanges.front());
            m_liveChordChanges.erase(m_liveChordChanges.begin());
        }
    }

    std::optional<KeyboardChord> PlaybackEngine::LiveChord() const
    {
        std::scoped_lock guard{ m_lock };

        if (!m_playing || !m_clock.Now)
        {
            return m_liveChordBase.Chord;
        }

        auto const now = m_clock.Now();
        return (now < m_segment.StartTimestamp ? LiveChordAt(m_segment.UnwrappedStart) : LiveChordAt(Unwrap(TickAtTimestamp(now)))).Chord;
    }

    _Use_decl_annotations_
    void PlaybackEngine::ResetLiveChordLocked(std::optional<KeyboardChord> chord)
    {
        // A chord from the keyboard starts where playback does. Without one, nothing left the row.
        m_liveChordBase.AtUnwrapped = chord.has_value() ? m_segment.UnwrappedStart : NeverLeftTheRow;
        m_liveChordBase.Chord = std::move(chord);
        m_liveChordChanges.clear();
    }

    _Use_decl_annotations_
    PlaybackEngine::LiveChordChange const& PlaybackEngine::LiveChordAt(int64_t unwrapped) const noexcept
    {
        auto const* current = &m_liveChordBase;

        for (auto const& change : m_liveChordChanges)
        {
            if (change.AtUnwrapped > unwrapped)
            {
                break;
            }

            current = &change;
        }

        return *current;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextLiveChordChange(int64_t afterUnwrapped, int64_t until) const noexcept
    {
        for (auto const& change : m_liveChordChanges)
        {
            if (change.AtUnwrapped > afterUnwrapped)
            {
                return std::min(change.AtUnwrapped, until);
            }
        }

        return until;
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetLiveChordOptions(int64_t pieceUnwrapped, RenderOptions& options) const
    {
        auto const& current = LiveChordAt(pieceUnwrapped);
        options.LiveChord = current.Chord;

        // Song ticks, as the Key and chords row counts them. A chord from before the loop went
        // round started again where this stretch of playback did; going back to the row before
        // then is long done.
        if (current.AtUnwrapped != NeverLeftTheRow && current.AtUnwrapped >= m_segment.UnwrappedStart)
        {
            options.LiveChordStart = Wrap(current.AtUnwrapped);
        }
        else
        {
            options.LiveChordStart = current.Chord.has_value() ? m_segment.StartTick : NeverLeftTheRow;
        }

        auto const next = NextLiveChordChange(pieceUnwrapped, NeverChanges);
        options.ChordsEndBy = next != NeverChanges ? Wrap(next) : NeverChanges;
    }

    _Use_decl_annotations_
    void PlaybackEngine::EndChordNotesAt(int64_t unwrapped)
    {
        auto const beat = TimestampAtTick(Wrap(unwrapped));

        for (auto& note : m_sounding)
        {
            if (!note.ReadsChords || note.HandedOver)
            {
                continue;
            }

            // At the change, as the track's device needs it.
            auto const end = static_cast<uint64_t>(std::max<int64_t>(1, static_cast<int64_t>(beat) - note.Lead));

            if (note.OffTimestamp > end)
            {
                note.OffTimestamp = std::max(end, note.OnTimestamp + 1);
            }
        }
    }

    _Use_decl_annotations_
    PerformanceEvent PlaybackEngine::LiveChordMarker(std::optional<KeyboardChord> const& chord, int64_t tick) const
    {
        PerformanceEvent marker{};
        marker.Kind = PerformanceEventKind::Marker;
        marker.Marker = PerformanceMarkerKind::Chord;

        // The window puts "Chord" before the name, or says it went back to the row.
        if (chord.has_value() && m_sequence != nullptr)
        {
            marker.Text = KeyboardChordName(*m_sequence, *chord, tick);
        }

        return marker;
    }
}
