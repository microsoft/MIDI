// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "GeneralMidi.h"
#include "StringResources.h"

namespace winrt::midiplayer::implementation
{
    namespace native = ::midiplayer;
    namespace res = native::resources;

    _Use_decl_annotations_
    bool MainWindow::SetEngineTrackChannel(uint16_t trackIndex, std::optional<uint8_t> channel) noexcept
    {
        auto const wanted = channel ? static_cast<int32_t>(*channel) : -1;
        if (m_engine.GetTrackRoute(trackIndex).ChannelOverride != wanted)
        {
            if (channel)
            {
                native::TrackRoute route{};
                route.ChannelOverride = wanted;
                m_engine.SetTrackRoute(trackIndex, route);
            }
            else
            {
                m_engine.ClearTrackRoute(trackIndex);
            }
        }
        return m_engine.GetTrackRoute(trackIndex).ChannelOverride == wanted;
    }

    _Use_decl_annotations_
    bool MainWindow::RestoreTrackChannels(midifile::MidiSequence const& sequence, native::QueueEntry const& entry) noexcept
    {
        // The shared engine retains routes by track index across loads. The Player retains
        // them by queue entry instead, so clear any route the new entry did not ask for.
        for (size_t index = 0; index < sequence.Tracks.size(); ++index)
        {
            auto const trackIndex = static_cast<uint16_t>(index);
            if (!SetEngineTrackChannel(trackIndex, native::PlaybackChannelOverride(sequence, entry.PlaybackChannels, trackIndex)))
            {
                return false;
            }
        }
        return true;
    }

    bool MainWindow::CanChangeTrackChannel() const noexcept
    {
        auto const state = m_engine.State();
        return !m_busy && !m_gmResetSending &&
            (state == native::PlaybackState::Stopped || state == native::PlaybackState::Paused);
    }

    _Use_decl_annotations_
    void MainWindow::OnTrackPlaybackChannelClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const anchor = sender.try_as<xaml::FrameworkElement>();
            auto const sequence = m_currentSequence;
            auto const entry = m_queue.Current();
            if (!anchor || !sequence || !entry || entry->Id != m_currentSequenceId)
            {
                return;
            }

            auto const index = winrt::unbox_value_or<int32_t>(anchor.Tag(), -1);
            if (index < 0 || static_cast<size_t>(index) >= sequence->Tracks.size())
            {
                return;
            }

            auto const trackIndex = static_cast<uint16_t>(index);
            auto const source = native::SingleFileChannel(sequence->Tracks[trackIndex].ChannelMask);
            auto const channel = native::PlaybackChannelOverride(*sequence, entry->PlaybackChannels, trackIndex);
            controls::MenuFlyout menu{};

            if (!source || !CanChangeTrackChannel())
            {
                controls::MenuFlyoutItem reason{};
                reason.Text(res::GetString(!source ? L"TrackPlaybackSingleChannelOnly" :
                    m_busy || m_gmResetSending ? L"TrackPlaybackWait" : L"TrackPlaybackPauseFirst"));
                reason.IsEnabled(false);
                menu.Items().Append(reason);
            }
            else
            {
                auto addChoice = [&](winrt::hstring const& text, std::optional<uint8_t> choice)
                {
                    controls::RadioMenuFlyoutItem item{};
                    item.Text(text);
                    item.GroupName(L"PlaybackChannel");
                    item.IsChecked(choice == channel);
                    item.Click([weak = get_weak(), id = entry->Id, expectedSequence = std::weak_ptr{ sequence }, trackIndex, choice](auto const&, auto const&)
                    {
                        if (auto window = weak.get(); window && expectedSequence.lock() == window->m_currentSequence)
                        {
                            window->ChangeTrackChannel(id, trackIndex, choice);
                        }
                    });
                    menu.Items().Append(item);
                };

                addChoice(res::FormatString(L"TrackPlaybackUseFileChannel", *source + 1), std::nullopt);
                menu.Items().Append(controls::MenuFlyoutSeparator{});
                for (uint8_t choice = 0; choice < 16; ++choice)
                {
                    if (choice != *source)
                    {
                        addChoice(res::FormatString(L"TrackPlaybackChannelChoice", choice + 1), choice);
                    }
                }
            }

            menu.ShowAt(anchor);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show playback channels.")
    }

    _Use_decl_annotations_
    void MainWindow::ChangeTrackChannel(
        std::wstring const& id, uint16_t trackIndex, std::optional<uint8_t> channel) noexcept
    {
        try
        {
            auto const sequence = m_currentSequence;
            auto const entry = m_queue.Current();
            if (!sequence || !entry || entry->Id != id || m_currentSequenceId != id ||
                trackIndex >= sequence->Tracks.size())
            {
                return;
            }
            if (!CanChangeTrackChannel())
            {
                ShowStatus(res::GetString(m_busy || m_gmResetSending ? L"TrackPlaybackWait" : L"TrackPlaybackPauseFirst"),
                    controls::InfoBarSeverity::Informational);
                return;
            }

            auto const source = native::SingleFileChannel(sequence->Tracks[trackIndex].ChannelMask);
            if (!source || (channel && (*channel >= 16 || channel == source)))
            {
                ShowStatus(res::GetString(L"TrackPlaybackChangeFailed"), controls::InfoBarSeverity::Error);
                return;
            }

            auto const previous = native::PlaybackChannelOverride(*sequence, entry->PlaybackChannels, trackIndex);
            if (channel == previous)
            {
                return;
            }

            if (!m_queue.SetCurrentPlaybackChannel(id, trackIndex, channel))
            {
                ShowStatus(res::GetString(L"TrackPlaybackChangeFailed"), controls::InfoBarSeverity::Error);
                return;
            }
            if (!SetEngineTrackChannel(trackIndex, channel))
            {
                m_queue.SetCurrentPlaybackChannel(id, trackIndex, previous);
                ShowStatus(res::GetString(L"TrackPlaybackChangeFailed"), controls::InfoBarSeverity::Error);
                return;
            }

            for (auto const& item : m_tracks)
            {
                if (item.TrackIndex() == trackIndex)
                {
                    winrt::get_self<implementation::TrackItem>(item)->SetPlaybackChannelOverride(channel);
                    break;
                }
            }

            if (channel)
            {
                auto const warnings = native::GetPlaybackChannelWarnings(
                    *sequence, entry->PlaybackChannels, trackIndex, *source, *channel);
                std::wstring notice;
                auto append = [&](winrt::hstring const& text)
                {
                    if (!notice.empty())
                    {
                        notice += L' ';
                    }
                    notice += text;
                };
                if (warnings.SharedDestination)
                {
                    append(res::FormatString(L"TrackPlaybackSharedDestination", *channel + 1));
                }
                if (warnings.SetupLeftOnSource)
                {
                    append(res::GetString(L"TrackPlaybackSeparateSetup"));
                }
                if (*source == midiapp::PercussionChannelIndex || *channel == midiapp::PercussionChannelIndex)
                {
                    append(res::GetString(L"TrackPlaybackPercussion"));
                }
                if (!notice.empty())
                {
                    ShowStatus(winrt::hstring{ notice }, controls::InfoBarSeverity::Warning);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the playback channel.")
    }
}
