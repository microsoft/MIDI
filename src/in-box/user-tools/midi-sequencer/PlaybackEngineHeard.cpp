// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The heard record (BL05 and BL06, design live-preview-context-proposal.md). Playback renders up
// to the look-ahead and the device lead before anything is heard, so what it's rendering isn't
// what's playing yet. Each piece it renders goes in its track's ring (HeardRecord.h) with when
// it's heard and the context it was rendered with, and the clip editor looks up what's heard now.

#include "PlaybackEngine.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        void AddHeardTracks(_In_ std::vector<Track> const& tracks, _Inout_ std::vector<std::wstring const*>& ids)
        {
            for (auto const& track : tracks)
            {
                if (track.IsFolder)
                {
                    AddHeardTracks(track.Children, ids);
                }
                else
                {
                    ids.push_back(&track.Id);
                }
            }
        }
    }

    // Called where the song is handed over, never by the sweep: a track keeps its ring while it's
    // in the song, so the book is only made again when tracks come or go. When there's no memory
    // for a new book, the old one stays, and a new track's previews show what they show while
    // stopped until the song is handed over again.
    void PlaybackEngine::UpdateHeardBookLocked() noexcept
    {
        if (m_sequence == nullptr)
        {
            return;
        }

        try
        {
            std::vector<std::wstring const*> ids{};
            AddHeardTracks(m_sequence->Tracks, ids);

            auto book = std::make_shared<HeardBook>();
            size_t kept{ 0 };

            for (auto const* id : ids)
            {
                if (book->Rings.contains(*id))
                {
                    continue;
                }

                std::shared_ptr<HeardRing> ring{};

                if (m_heardBook != nullptr)
                {
                    if (auto const found = m_heardBook->Rings.find(*id); found != m_heardBook->Rings.end())
                    {
                        ring = found->second;
                        ++kept;
                    }
                }

                book->Rings.emplace(*id, ring != nullptr ? std::move(ring) : std::make_shared<HeardRing>());
            }

            if (m_heardBook != nullptr && kept == book->Rings.size() && kept == m_heardBook->Rings.size())
            {
                return;
            }

            std::shared_ptr<HeardBook const> made{ std::move(book) };

            {
                std::scoped_lock share{ m_heardShareLock };
                m_heardShared = made;
            }

            m_heardBook = std::move(made);
        }
        catch (...)
        {
            // Out of memory. The old book stays (see above).
        }
    }

    _Use_decl_annotations_
    HeardRing* PlaybackEngine::HeardRingLocked(std::wstring const& trackId) const noexcept
    {
        if (m_heardBook == nullptr)
        {
            return nullptr;
        }

        auto const found = m_heardBook->Rings.find(trackId);
        return found != m_heardBook->Rings.end() ? found->second.get() : nullptr;
    }

    // In the sweep, after each piece is rendered. Nothing here allocates or waits.
    _Use_decl_annotations_
    void PlaybackEngine::WriteHeardLocked(HeardRing* ring, TrackLaunch const& state, int64_t fromUnwrapped, int64_t toUnwrapped, bool transposes,
        RenderOptions const& options) noexcept
    {
        if (ring == nullptr || toUnwrapped <= fromUnwrapped)
        {
            return;
        }

        HeardStretch piece{};
        piece.StartTick = Wrap(fromUnwrapped);
        piece.EndTick = Wrap(toUnwrapped);
        piece.StartUnwrapped = fromUnwrapped;

        // Messages go out early by each destination's lead, so they're heard at the time their
        // tick has, whatever the destination.
        piece.From = TimestampAtTick(piece.StartTick);
        piece.To = TimestampAtTick(piece.EndTick);
        piece.Run = m_heardRun.load(std::memory_order_relaxed);

        switch (state.Mode)
        {
        case TrackPlayMode::Clip:
            piece.Play = HeardPlay::LaunchedClip;
            piece.Clip = HeardClipHash(state.ClipId);
            piece.ClipStartUnwrapped = state.ClipStartUnwrapped;
            break;
        case TrackPlayMode::Stopped:
            piece.Play = HeardPlay::Stopped;
            break;
        default:
            piece.Play = HeardPlay::Timeline;
            break;
        }

        piece.Harmony.Shift = options.HarmonyShift;
        piece.Harmony.ShiftInScaleSteps = options.HarmonyShiftInScaleSteps;
        piece.Harmony.NoTransposeKey = options.NoTransposeKey;
        piece.Harmony.Chord = options.LiveChord;
        piece.Harmony.ChordStart = options.LiveChordStart;
        piece.Harmony.ChordsEndBy = options.ChordsEndBy;
        piece.Transposes = transposes;
        piece.Fill = options.Fill;
        piece.Pins = m_heardPins;

        ring->Write(piece);
    }

    // Never takes m_lock: the clock is set once, when the engine is made, the run is atomic, and
    // the book is shared under its own small lock, which the sweep never takes.
    _Use_decl_annotations_
    HeardLookup PlaybackEngine::HeardAt(std::wstring const& trackId, uint64_t timestamp) const noexcept
    {
        try
        {
            std::shared_ptr<HeardBook const> book{};

            {
                std::scoped_lock share{ m_heardShareLock };
                book = m_heardShared;
            }

            auto const run = m_heardRun.load(std::memory_order_acquire);

            if (book == nullptr)
            {
                return HeardLookup{ HeardResult::NotYet, HeardStretch{}, run };
            }

            auto const found = book->Rings.find(trackId);

            if (found == book->Rings.end() || found->second == nullptr)
            {
                return HeardLookup{ HeardResult::NotYet, HeardStretch{}, run };
            }

            auto const now = timestamp != 0 ? timestamp : (m_clock.Now ? m_clock.Now() : 0);
            return found->second->Find(now, run);
        }
        catch (...)
        {
            // Only the clock could throw. The preview shows what it shows while stopped.
            return HeardLookup{ HeardResult::Unavailable, HeardStretch{}, 0 };
        }
    }
}
