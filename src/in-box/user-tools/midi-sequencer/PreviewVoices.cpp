// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PreviewVoices.h"

#include "HarmonyFollow.h"
#include "SequenceMerge.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        bool Contains(std::vector<PreviewVoice> const& voices, PreviewVoice const& voice) noexcept
        {
            return std::any_of(voices.begin(), voices.end(), [&voice](PreviewVoice const& other) { return SameVoice(other, voice); });
        }

        void AddTrackVoices(Sequence const& sequence, Track const& track, int64_t songTick, size_t cap, std::vector<PreviewVoice>& voices)
        {
            if (track.Destination.Endpoint.IsEmpty())
            {
                return;
            }

            for (auto const& placement : track.Timeline)
            {
                if (voices.size() >= cap)
                {
                    return;
                }

                AddVoices(track.Destination, NotesSoundingInPlacement(sequence, placement, songTick), cap, voices);
            }
        }

        void AddTracks(Sequence const& sequence, std::vector<Track> const& tracks, int64_t songTick, size_t cap, bool anySolo, bool insideSoloed, bool insideMuted, std::vector<PreviewVoice>& voices)
        {
            for (auto const& track : tracks)
            {
                if (voices.size() >= cap)
                {
                    return;
                }

                if (track.IsFolder)
                {
                    AddTracks(sequence, track.Children, songTick, cap, anySolo, insideSoloed || track.Soloed, insideMuted || track.Muted, voices);
                    continue;
                }

                // The same rule playback uses (PlaybackEngine::IsAudible).
                auto const audible = !track.Muted && !insideMuted && (!anySolo || track.Soloed || insideSoloed);

                if (audible)
                {
                    AddTrackVoices(sequence, track, songTick, cap, voices);
                }
            }
        }
    }

    _Use_decl_annotations_
    bool SameVoice(PreviewVoice const& a, PreviewVoice const& b) noexcept
    {
        return a.Number == b.Number &&
            a.Destination.Channel == b.Destination.Channel &&
            a.Destination.Group == b.Destination.Group &&
            a.Destination.Endpoint == b.Destination.Endpoint;
    }

    _Use_decl_annotations_
    std::vector<Note> NotesSoundingInClip(Clip const& clip, int64_t tick)
    {
        std::vector<Note> sounding{};

        if (tick < 0)
        {
            return sounding;
        }

        auto const clipLength = std::max<int64_t>(1, clip.Length);
        auto at = tick;

        if (clip.Loop)
        {
            at = tick % clipLength;
        }

        for (auto const& note : clip.Notes)
        {
            if (note.Tick >= clipLength || note.Tick > at)
            {
                continue;
            }

            auto end = note.Tick + std::max<int64_t>(1, note.Length);

            // A looping clip's notes end where it goes round.
            if (clip.Loop)
            {
                end = std::min(end, clipLength);
            }

            if (at < end)
            {
                sounding.push_back(note);
            }
        }

        return sounding;
    }

    _Use_decl_annotations_
    std::vector<Note> NotesSoundingInPlacement(Sequence const& sequence, Placement const& placement, int64_t songTick)
    {
        std::vector<Note> sounding{};

        auto const clip = FindClip(sequence, placement.ClipId);

        if (clip == nullptr || songTick < placement.Tick || songTick >= placement.Tick + PlacementLength(sequence, placement))
        {
            return sounding;
        }

        auto const into = songTick - placement.Tick;
        auto const clipLength = std::max<int64_t>(1, clip->Length);
        auto const passStart = placement.Tick + (clip->Loop ? (into / clipLength) * clipLength : 0);

        for (auto const& note : NotesSoundingInClip(*clip, into))
        {
            sounding.push_back(AsPlayed(sequence, *clip, note, passStart + note.Tick));
        }

        return sounding;
    }

    _Use_decl_annotations_
    void AddVoices(TrackDestination const& destination, std::vector<Note> const& notes, size_t cap, std::vector<PreviewVoice>& voices)
    {
        for (auto const& note : notes)
        {
            if (voices.size() >= cap)
            {
                return;
            }

            PreviewVoice voice{};
            voice.Destination = destination;
            voice.Destination.Channel = static_cast<int8_t>(destination.Channel >= 0 ? (destination.Channel & 0x0F) : (note.Channel & 0x0F));
            voice.Number = static_cast<uint8_t>(note.Number & 0x7F);
            voice.Velocity = std::max<uint16_t>(note.Velocity, 1);

            if (!Contains(voices, voice))
            {
                voices.push_back(std::move(voice));
            }
        }
    }

    _Use_decl_annotations_
    std::vector<PreviewVoice> SongVoicesAt(Sequence const& sequence, int64_t songTick, size_t cap)
    {
        std::vector<PreviewVoice> voices{};

        bool anySolo{ false };

        ForEachTrack(sequence, [&anySolo](Track const& track, size_t)
        {
            anySolo = anySolo || track.Soloed;
            return !anySolo;
        });

        AddTracks(sequence, sequence.Tracks, songTick, cap, anySolo, false, false, voices);
        return voices;
    }

    _Use_decl_annotations_
    PreviewChange DiffVoices(std::vector<PreviewVoice> const& sounding, std::vector<PreviewVoice> const& wanted)
    {
        PreviewChange change{};

        for (auto const& voice : sounding)
        {
            if (!Contains(wanted, voice))
            {
                change.Stop.push_back(voice);
            }
        }

        for (auto const& voice : wanted)
        {
            if (!Contains(sounding, voice) && !Contains(change.Start, voice))
            {
                change.Start.push_back(voice);
            }
        }

        return change;
    }

    _Use_decl_annotations_
    void PreviewVoices::Play(std::vector<PreviewVoice> const& wanted, size_t cap, Sender const& send)
    {
        auto const change = DiffVoices(m_sounding, wanted);

        // Ends first, so a note that stops and a new one on the same key don't overlap.
        for (auto const& voice : change.Stop)
        {
            auto const found = std::find_if(m_sounding.begin(), m_sounding.end(), [&voice](PreviewVoice const& other) { return SameVoice(other, voice); });

            if (found != m_sounding.end())
            {
                m_sounding.erase(found);
            }

            try
            {
                send(voice, false);
            }
            catch (...)
            {
            }
        }

        for (auto const& voice : change.Start)
        {
            if (m_sounding.size() >= cap)
            {
                break;
            }

            // Kept before it's sent, so its note off goes even when the send fails part way.
            m_sounding.push_back(voice);

            try
            {
                send(voice, true);
            }
            catch (...)
            {
            }
        }
    }

    _Use_decl_annotations_
    void PreviewVoices::StopAll(Sender const& send) noexcept
    {
        auto sounding = std::move(m_sounding);
        m_sounding = {};

        for (auto const& voice : sounding)
        {
            try
            {
                if (send)
                {
                    send(voice, false);
                }
            }
            catch (...)
            {
            }
        }
    }
}
