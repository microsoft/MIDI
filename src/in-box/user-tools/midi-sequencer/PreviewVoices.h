// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The Preview tool (#1377): the notes under the pointer, heard while it's held down. The clip
// editor plays the clip's notes at the pointer's tick, and the track view plays every track that
// can be heard. No XAML here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // At most this many notes sound at once while previewing, so a dense clip or song can't
    // flood a device.
    inline constexpr size_t MaximumClipPreviewNotes = 32;
    inline constexpr size_t MaximumSongPreviewNotes = 64;

    // One note the preview plays. Two voices are the same when they'd play the same note on the
    // same channel of the same group of the same device, whatever their velocities.
    struct PreviewVoice
    {
        // The channel here is the one the note plays on: never -1.
        TrackDestination Destination{};
        uint8_t Number{ 0 };
        uint16_t Velocity{ 0xC000 };
    };

    bool SameVoice(_In_ PreviewVoice const& a, _In_ PreviewVoice const& b) noexcept;

    // The notes of a clip sounding at a tick from its start. A looping clip goes round, and its
    // notes end where it does, the way it plays. A clip that doesn't loop plays once.
    std::vector<Note> NotesSoundingInClip(_In_ Clip const& clip, _In_ int64_t tick);

    // The notes one placement plays at a song tick, as they play: a clip that follows the song's
    // key is moved into it. Nothing outside the placement.
    std::vector<Note> NotesSoundingInPlacement(_In_ Sequence const& sequence, _In_ Placement const& placement, _In_ int64_t songTick);

    // Notes as voices on a track's destination, each once, up to the cap.
    void AddVoices(_In_ TrackDestination const& destination, _In_ std::vector<Note> const& notes, _In_ size_t cap, _Inout_ std::vector<PreviewVoice>& voices);

    // Every note the song plays at a tick, on each track's destination, up to the cap. Muted
    // tracks, tracks in muted folders and, when anything is soloed, tracks that aren't soloed
    // (or in a soloed folder) are left out, as in playback. So are tracks with no destination.
    std::vector<PreviewVoice> SongVoicesAt(_In_ Sequence const& sequence, _In_ int64_t songTick, _In_ size_t cap);

    // What has to change to go from the notes sounding to the notes wanted: the ones to stop
    // and the ones to start. A note in both keeps sounding.
    struct PreviewChange
    {
        std::vector<PreviewVoice> Stop{};
        std::vector<PreviewVoice> Start{};
    };

    PreviewChange DiffVoices(_In_ std::vector<PreviewVoice> const& sounding, _In_ std::vector<PreviewVoice> const& wanted);

    // The notes a preview has started, so every one of them is stopped. The window sends; this
    // only keeps the list. A send that fails still counts as sent, so nothing is retried forever.
    class PreviewVoices
    {
    public:
        using Sender = std::function<void(PreviewVoice const& voice, bool on)>;

        // Stops what's no longer wanted, then starts what's new, up to the cap.
        void Play(_In_ std::vector<PreviewVoice> const& wanted, _In_ size_t cap, _In_ Sender const& send);

        // A note off for every note still sounding.
        void StopAll(_In_ Sender const& send) noexcept;

        bool IsSounding() const noexcept { return !m_sounding.empty(); }
        std::vector<PreviewVoice> const& Sounding() const noexcept { return m_sounding; }

    private:
        std::vector<PreviewVoice> m_sounding{};
    };
}
