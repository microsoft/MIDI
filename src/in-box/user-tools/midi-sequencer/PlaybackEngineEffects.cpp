// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Performance effects (design section 74, PerformanceEffects.h): Repeat and Half time on tracks
// with T on, and Fill on every track's patterns, while a button is held.
//
// - Each change waits in a list at the unwrapped tick it takes effect, never inside what's been
//   handed over (QuantizePoint), as a launch does. Repeat starts on its slice's grid, Half time on
//   the beat, and letting go and Fill take effect at the next sixteenth note.
// - A track meets a change of time effect as a cut, like a launch: SweepTrack stops the stretch
//   there, every note the track was playing ends there (EndTrackNotesAt), and the track's run starts
//   with its anchor there. A repeat takes its slice from what the track played just before
//   (m_effectPlayed), so it repeats what was heard, a repeat included. The music goes on unheard
//   underneath it, so arpeggiators and generators keep their place. Half time renders the music
//   from the anchor at half speed, from the stretch of playback each part of it was in, so a loop
//   that went round plays as it was heard.
// - Every note comes out with its end from the same render, and ends are only ever moved earlier,
//   so no effect can leave a note sounding. Live transpose moves what an effect plays like
//   anything else, after it, and Record performance taps it as it's handed over.

#include "PlaybackEngine.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        // A repeat's slice is at most a beat, so this is enough to take it from.
        constexpr int64_t PlayedKeptTicks = TicksPerQuarterNote * 2;
        constexpr size_t MaximumPlayedKept = 4096;

        // Buttons hammered faster than the music plays: the oldest settle in.
        constexpr size_t MaximumEffectChanges = 64;

        PerformanceEffect EffectOf(TimeEffect time) noexcept
        {
            switch (time)
            {
            case TimeEffect::Repeat4: return PerformanceEffect::Repeat4;
            case TimeEffect::Repeat8: return PerformanceEffect::Repeat8;
            case TimeEffect::Repeat16: return PerformanceEffect::Repeat16;
            default: return PerformanceEffect::HalfTime;
            }
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::SetPerformanceEffects(EffectsNow const& effects)
    {
        std::scoped_lock guard{ m_lock };
        m_effectsWanted = effects;

        if (!m_playing || m_sequence == nullptr)
        {
            ResetEffectsLocked();
            return;
        }

        // Markers for an effect that hasn't started yet go with it.
        auto const forgetMarkers = [this](int64_t from, bool fill)
        {
            std::erase_if(m_tapWaiting, [from, fill](auto const& waiting)
            {
                return waiting.first >= from && waiting.second.Marker == PerformanceMarkerKind::Effect &&
                    (waiting.second.Amount == static_cast<int32_t>(PerformanceEffect::Fill)) == fill;
            });
        };

        auto const lastTime = (m_timeEffectChanges.empty() ? m_timeEffectBase : m_timeEffectChanges.back()).Time;

        if (effects.Time != lastTime)
        {
            auto const at = QuantizePoint(effects.Time == TimeEffect::None ? EffectChangeGrid : EffectStartGrid(effects.Time));

            // One still waiting is replaced; one let go before it started never starts.
            std::erase_if(m_timeEffectChanges, [at](TimeEffectChange const& change) { return change.AtUnwrapped >= at; });
            forgetMarkers(at, false);

            if (TimeEffectAt(at).Time != effects.Time)
            {
                m_timeEffectChanges.push_back(TimeEffectChange{ at, effects.Time });

                if (m_tap != nullptr && effects.Time != TimeEffect::None && m_tapWaiting.size() < 256)
                {
                    m_tapWaiting.emplace_back(at, EffectMarker(EffectOf(effects.Time)));
                }
            }

            while (m_timeEffectChanges.size() > MaximumEffectChanges)
            {
                m_timeEffectBase = m_timeEffectChanges.front();
                m_timeEffectChanges.erase(m_timeEffectChanges.begin());
            }
        }

        auto const lastFill = m_fillChanges.empty() ? m_fillBase : m_fillChanges.back().second;

        if (effects.Fill != lastFill)
        {
            auto const at = QuantizePoint(EffectChangeGrid);
            std::erase_if(m_fillChanges, [at](auto const& change) { return change.first >= at; });
            forgetMarkers(at, true);

            if (FillAt(at) != effects.Fill)
            {
                m_fillChanges.emplace_back(at, effects.Fill);

                if (m_tap != nullptr && effects.Fill && m_tapWaiting.size() < 256)
                {
                    m_tapWaiting.emplace_back(at, EffectMarker(PerformanceEffect::Fill));
                }
            }

            while (m_fillChanges.size() > MaximumEffectChanges)
            {
                m_fillBase = m_fillChanges.front().second;
                m_fillChanges.erase(m_fillChanges.begin());
            }
        }
    }

    void PlaybackEngine::ResetEffectsLocked()
    {
        m_timeEffectBase = TimeEffectChange{};
        m_timeEffectChanges.clear();
        m_fillBase = m_effectsWanted.Fill;
        m_fillChanges.clear();
        m_effectRuns.clear();
        m_effectPlayed.clear();
    }

    _Use_decl_annotations_
    PerformanceEvent PlaybackEngine::EffectMarker(PerformanceEffect effect) const
    {
        PerformanceEvent marker{};
        marker.Kind = PerformanceEventKind::Marker;
        marker.Marker = PerformanceMarkerKind::Effect;
        marker.Amount = static_cast<int32_t>(effect);
        return marker;
    }

    _Use_decl_annotations_
    bool PlaybackEngine::EffectsTrack(Track const& track) const noexcept
    {
        return m_playing && track.Transpose && !track.IsFolder;
    }

    _Use_decl_annotations_
    PlaybackEngine::TimeEffectChange const& PlaybackEngine::TimeEffectAt(int64_t unwrapped) const noexcept
    {
        auto const* found = &m_timeEffectBase;

        for (auto const& change : m_timeEffectChanges)
        {
            if (change.AtUnwrapped > unwrapped)
            {
                break;
            }

            found = &change;
        }

        return *found;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextTimeEffectChange(int64_t afterUnwrapped, int64_t until) const noexcept
    {
        for (auto const& change : m_timeEffectChanges)
        {
            if (change.AtUnwrapped > afterUnwrapped)
            {
                return std::min(change.AtUnwrapped, until);
            }
        }

        return until;
    }

    _Use_decl_annotations_
    bool PlaybackEngine::FillAt(int64_t unwrapped) const noexcept
    {
        auto fill = m_fillBase;

        for (auto const& [at, on] : m_fillChanges)
        {
            if (at > unwrapped)
            {
                break;
            }

            fill = on;
        }

        return fill;
    }

    _Use_decl_annotations_
    int64_t PlaybackEngine::NextFillChange(int64_t afterUnwrapped, int64_t until) const noexcept
    {
        for (auto const& [at, on] : m_fillChanges)
        {
            if (at > afterUnwrapped)
            {
                return std::min(at, until);
            }
        }

        return until;
    }

    _Use_decl_annotations_
    void PlaybackEngine::EndTrackNotesAt(std::wstring const& trackId, uint64_t timestamp)
    {
        for (auto& note : m_sounding)
        {
            if (note.TrackId == trackId && !note.HandedOver && note.OffTimestamp > timestamp)
            {
                note.OffTimestamp = std::max(timestamp, note.OnTimestamp + 1);
                m_output.Send(note.Endpoint, note.OffTimestamp, note.OffWords, note.WordCount);
                ++m_counters.MessagesSent;
                note.HandedOver = true;
                TapNoteOff(note);
            }
        }
    }

    _Use_decl_annotations_
    bool PlaybackEngine::StartEffectRunIfDue(Track const& track, int64_t unwrapped, int64_t leadMicroseconds)
    {
        static TimeEffectChange const none{};
        auto const& wanted = EffectsTrack(track) ? TimeEffectAt(unwrapped) : none;
        auto run = m_effectRuns.find(track.Id);

        if (run == m_effectRuns.end())
        {
            if (wanted.Time == TimeEffect::None)
            {
                return false;
            }

            run = m_effectRuns.emplace(track.Id, TrackEffectRun{}).first;
        }

        auto& state = run->second;

        if (state.Time == wanted.Time && state.Start == wanted.AtUnwrapped)
        {
            return false;
        }

        // What the track was playing ends here, ahead of what plays next. A track turned on part
        // way through an effect joins it here.
        EndTrackNotesAt(track.Id, EarlierBy(TimestampAtTick(Wrap(unwrapped)), leadMicroseconds));

        state.Time = wanted.Time;
        state.Start = wanted.AtUnwrapped;
        state.Anchor = unwrapped;
        state.SliceLength = RepeatSliceTicks(wanted.Time);
        state.Slice.clear();

        if (state.SliceLength > 0)
        {
            if (auto const played = m_effectPlayed.find(track.Id); played != m_effectPlayed.end())
            {
                state.Slice = CaptureRepeatSlice(played->second, unwrapped - state.SliceLength, unwrapped);
            }
        }

        if (state.Time == TimeEffect::None)
        {
            m_effectRuns.erase(run);
        }

        return true;
    }

    _Use_decl_annotations_
    void PlaybackEngine::ReanchorEffect(std::wstring const& trackId, int64_t unwrapped)
    {
        // A launch during Half time plays the new clip at half speed from where it takes over.
        if (auto const run = m_effectRuns.find(trackId); run != m_effectRuns.end() && run->second.Time == TimeEffect::HalfTime)
        {
            run->second.Anchor = unwrapped;
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::RenderEffect(Track const& track, TrackLaunch const& state, int64_t fromUnwrapped, int64_t toUnwrapped, RenderOptions const& options, std::vector<RenderedMessage>& messages)
    {
        auto const run = m_effectRuns.find(track.Id);

        if (run == m_effectRuns.end() || run->second.Time == TimeEffect::None)
        {
            RenderMode(track, state, fromUnwrapped, toUnwrapped, options, messages);
            return;
        }

        auto const& effect = run->second;

        if (effect.Time == TimeEffect::HalfTime)
        {
            auto const [sourceFrom, sourceTo] = HalfTimeSource(effect.Anchor, fromUnwrapped, toUnwrapped);

            if (sourceTo <= sourceFrom)
            {
                return;
            }

            std::vector<RenderedMessage> source{};
            RenderUnwrapped(track, state, sourceFrom, sourceTo, options, source);

            for (auto& message : source)
            {
                message.Tick = Wrap(HalfTimeTick(effect.Anchor, message.Tick));
                messages.push_back(message);
            }

            return;
        }

        // The music goes on unheard underneath, so an arpeggiator playing held keys and the
        // generators that listen keep their place, and it carries on from there when let go.
        std::vector<RenderedMessage> underneath{};
        RenderMode(track, state, fromUnwrapped, toUnwrapped, options, underneath);

        auto const first = messages.size();
        ReplayRepeatSlice(effect.Slice, effect.SliceLength, effect.Anchor, fromUnwrapped, toUnwrapped, messages);

        for (auto i = first; i < messages.size(); ++i)
        {
            messages[i].Tick = Wrap(messages[i].Tick);
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::RenderUnwrapped(Track const& track, TrackLaunch const& state, int64_t fromUnwrapped, int64_t toUnwrapped, RenderOptions const& options, std::vector<RenderedMessage>& messages)
    {
        if (state.Mode != TrackPlayMode::Timeline)
        {
            // RenderMode gives a launched clip's ticks on the timeline; they go back unwrapped.
            std::vector<RenderedMessage> launched{};
            RenderMode(track, state, fromUnwrapped, toUnwrapped, options, launched);

            for (auto& message : launched)
            {
                message.Tick = Unwrap(message.Tick);
                messages.push_back(message);
            }

            return;
        }

        // The timeline, through each stretch of playback the range was in, so the loop's start
        // plays again where the loop went round. Older than the stretches kept, it's the oldest.
        std::vector<Segment const*> segments{};

        for (auto const& segment : m_history)
        {
            segments.push_back(&segment);
        }

        segments.push_back(&m_segment);

        auto timelineOptions = options;
        timelineOptions.HearTrack = &m_hearTimeline;

        for (size_t i = 0; i < segments.size(); ++i)
        {
            auto const& segment = *segments[i];
            auto const segmentFrom = i == 0 ? fromUnwrapped : std::max(fromUnwrapped, segment.UnwrappedStart);
            auto const segmentTo = i + 1 < segments.size() ? std::min(toUnwrapped, segments[i + 1]->UnwrappedStart) : toUnwrapped;

            if (segmentFrom >= segmentTo)
            {
                continue;
            }

            auto const shift = segment.StartTick - segment.UnwrappedStart;
            auto const first = messages.size();
            RenderTrack(*m_sequence, track, segmentFrom + shift, segmentTo + shift, messages, timelineOptions);

            for (auto j = first; j < messages.size(); ++j)
            {
                messages[j].Tick -= shift;
            }
        }
    }

    _Use_decl_annotations_
    void PlaybackEngine::KeepEffectPlayed(Track const& track, std::vector<RenderedMessage> const& messages, int64_t untilUnwrapped)
    {
        if (!EffectsTrack(track))
        {
            m_effectPlayed.erase(track.Id);
            return;
        }

        auto& played = m_effectPlayed[track.Id];

        for (auto const& message : messages)
        {
            auto copy = message;
            copy.Tick = Unwrap(message.Tick);
            played.push_back(copy);
        }

        // Only the last beat or so can be repeated. A note's end goes with the start before it.
        auto const keepFrom = untilUnwrapped - PlayedKeptTicks;
        std::erase_if(played, [keepFrom](RenderedMessage const& message) { return message.Tick < keepFrom; });

        if (played.size() > MaximumPlayedKept)
        {
            played.erase(played.begin(), played.begin() + static_cast<std::ptrdiff_t>(played.size() - MaximumPlayedKept));
        }
    }
}
