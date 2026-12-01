// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// How many events there are (#1352), where people look for them and nowhere else: the track
// name's tooltip says how many clips are on the timeline and how many notes and other events they
// play, and the piano roll's inspector says what the open clip holds when no note is selected.
// The tooltip counts when it opens, so a long song doesn't count on every edit.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "SequenceCounts.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::SetTrackCountsToolTip(xaml::DependencyObject const& element, std::wstring const& trackId)
    {
        controls::ToolTip tip{};

        // Something to open with; the counts go in as it opens.
        if (auto const track = seq::FindTrack(m_doc, trackId); track != nullptr)
        {
            tip.Content(winrt::box_value(winrt::hstring{ track->Name }));
        }

        tip.Opened([weak = get_weak(), trackId](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto strong = weak.get();

                if (!strong)
                {
                    return;
                }

                auto const track = seq::FindTrack(strong->m_doc, trackId);

                if (track == nullptr)
                {
                    return;
                }

                auto const counts = seq::CountTrackEvents(strong->m_doc, *track);
                auto const text = track->Name + L"\n" + std::wstring{ res::FormatString(L"TrackCountsFormat",
                    counts.Placements, counts.Played.Notes, counts.Played.OtherEvents) };

                sender.as<controls::ToolTip>().Content(winrt::box_value(winrt::hstring{ text }));
            }
            MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to count the track's events.")
        });

        controls::ToolTipService::SetToolTip(element, tip);
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::ClipCountsText(seq::Clip const& clip) const
    {
        auto const counts = seq::CountClipEvents(clip);
        return res::FormatString(L"ClipCountsFormat", counts.Notes, counts.OtherEvents);
    }
}
