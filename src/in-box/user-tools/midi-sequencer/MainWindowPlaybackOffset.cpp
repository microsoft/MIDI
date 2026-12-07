// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A track's Playback Offset (Pete, December 2 2026: "the milliseconds offset per-track as requested
// to help account for early/late devices. It's a playback offset only and can be negative or
// positive up to maybe 250ms."). In the track inspector under Play to, and on the track's mixer
// strip (MainWindowMixerOffset.cpp). The engine moves the
// track's messages by it on top of the offset MIDI Settings gives the device
// (PlaybackEngine::TrackLeadMicroseconds). Recording, echo and exports don't change.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::UpdatePlaybackOffset(seq::Track const& track) noexcept
    {
        try
        {
            if (!m_playbackOffsetReady)
            {
                midiapp::UseTouchSpinButtons(PlaybackOffsetBox());
                m_playbackOffsetReady = true;
            }

            auto const value = static_cast<double>(track.PlaybackOffsetMs);

            if (PlaybackOffsetBox().Value() != value)
            {
                PlaybackOffsetBox().Value(value);
            }
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to show the track's playback offset.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPlaybackOffsetChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr)
            {
                return;
            }

            // Cleared or not a number: back to what the track has.
            if (!SetPlaybackOffset(m_inspectorTrackId, args.NewValue()))
            {
                sender.Value(static_cast<double>(track->PlaybackOffsetMs));
            }
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the track's playback offset.")
    }

    _Use_decl_annotations_
    bool MainWindow::SetPlaybackOffset(std::wstring const& trackId, double typed)
    {
        auto const track = seq::FindTrack(m_doc, trackId);
        auto const offset = seq::TypedPlaybackOffset(typed);

        if (track == nullptr || !offset.has_value())
        {
            return false;
        }

        if (*offset == track->PlaybackOffsetMs)
        {
            return true;
        }

        auto const id = trackId;

        EditTracks(std::wstring{ res::GetString(L"UndoPlaybackOffset") }, [&](seq::Sequence& doc)
        {
            if (auto t = seq::FindTrack(doc, id); t != nullptr)
            {
                t->PlaybackOffsetMs = *offset;
            }
        });

        return true;
    }
}
