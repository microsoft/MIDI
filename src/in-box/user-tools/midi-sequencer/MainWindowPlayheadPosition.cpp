// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Moving the playhead (#1376). Its handle on the ruler drags it, snapped to the snap grid, or
// freely with Alt held. Stopped, the playhead moves as it's dragged; playing, the music jumps there
// when it's let go, and what was sounding is turned off first, as for any jump. Ctrl+Left and
// Ctrl+Right on the timeline step it by the grid. Clicking the position display, or Ctrl+G, takes
// a typed bar.beat.tick. And with Stop at the end of the song on (Clock and sync), playback stops
// where the last clip ends, unless the loop takes it back first.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "SequenceRender.h"
#include "StringResources.h"
#include "TransportSteps.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double TicksPerFourFourBar = static_cast<double>(seq::TicksPerQuarterNote * 4);

        // How far either side of the playhead line its handle can be grabbed.
        constexpr double HandleReach = 6.0;

        // Longer than any position, and short enough to show in a message.
        constexpr int32_t MostPositionCharacters = 32;
    }

    _Use_decl_annotations_
    bool MainWindow::HitTestPlayheadHandle(foundation::Point point) const noexcept
    {
        try
        {
            if (m_rulerCanvas == nullptr || m_barWidth <= 0)
            {
                return false;
            }

            auto const x = static_cast<double>(m_position) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

            if (std::abs(static_cast<double>(point.X) - x) > HandleReach)
            {
                return false;
            }

            // The loop's band along the bottom of the ruler keeps its own ends and middle.
            return HitTestLoop(point) == LoopGrab::None;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::DragPlayhead(double x) noexcept
    {
        try
        {
            auto const tick = std::max<int64_t>(0, std::llround((x + m_scrollX) / (m_barWidth / TicksPerFourFourBar)));
            auto const grid = DragSnapGrid();
            auto const at = std::max<int64_t>(0, grid > 0 ? seq::SnapTick(tick, grid) : tick);

            if (at == m_position)
            {
                return;
            }

            if (m_engine != nullptr && m_engine->IsPlaying())
            {
                // The music jumps once, when the handle is let go (FinishPlayheadDrag).
                m_position = at;
                UpdateDisplays(m_position);
                UpdatePlayhead();
                return;
            }

            SetPosition(at);
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to drag the playhead.")
    }

    void MainWindow::FinishPlayheadDrag() noexcept
    {
        try
        {
            m_playheadDragging = false;

            if (m_rulerMoved)
            {
                SetPosition(m_position);
            }
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to finish dragging the playhead.")
    }

    _Use_decl_annotations_
    void MainWindow::StepPlayhead(bool forward) noexcept
    {
        try
        {
            GoToTick(seq::StepTick(m_doc.Meter, m_position, SnapGrid(), forward));

            auto const label = seq::PositionLabel(m_doc.Meter, m_position);
            ShowMessage(res::FormatString(L"PositionEntryMovedFormat", label));
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to step the playhead.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPositionDisplayClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        ShowPositionEntry();
    }

    void MainWindow::ShowPositionEntry() noexcept
    {
        try
        {
            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Width(300);

            controls::TextBlock title{};
            title.Text(res::GetString(L"PositionEntryTitle"));
            title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            panel.Children().Append(title);

            controls::TextBox box{};
            automation::AutomationProperties::SetName(box, res::GetString(L"PositionEntryBoxName"));
            box.MaxLength(MostPositionCharacters);
            box.Text(winrt::hstring{ seq::PositionLabel(m_doc.Meter, m_position) });
            panel.Children().Append(box);

            controls::TextBlock help{};
            help.Text(res::GetString(L"PositionEntryHelp"));
            help.TextWrapping(xaml::TextWrapping::Wrap);
            help.Foreground(BrushFor(m_palette.Text2));
            panel.Children().Append(help);

            controls::TextBlock error{};
            error.TextWrapping(xaml::TextWrapping::Wrap);
            error.Foreground(ThemeBrush(L"SeqWarnTextBrush"));
            error.Visibility(xaml::Visibility::Collapsed);
            panel.Children().Append(error);

            controls::Button go{};
            go.Content(winrt::box_value(res::GetString(L"PositionEntryGo")));
            go.HorizontalAlignment(xaml::HorizontalAlignment::Right);
            go.Style(RootGrid().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
            panel.Children().Append(go);

            controls::Flyout flyout{};

            // A place that isn't in the song leaves the playhead where it is and says so.
            auto const goThere = [weak = get_weak(), weakFlyout = winrt::make_weak(flyout), weakBox = winrt::make_weak(box), weakError = winrt::make_weak(error)]()
            {
                try
                {
                    auto const strong = weak.get();
                    auto const shown = weakBox.get();
                    auto const message = weakError.get();

                    if (!strong || shown == nullptr || message == nullptr)
                    {
                        return;
                    }

                    std::wstring const text{ shown.Text() };
                    auto const tick = seq::ParsePosition(strong->m_doc.Meter, text);

                    if (!tick.has_value())
                    {
                        auto const bad = res::FormatString(L"PositionEntryBadFormat", text);
                        message.Text(bad);
                        message.Visibility(xaml::Visibility::Visible);
                        strong->ShowMessage(bad);
                        shown.SelectAll();
                        return;
                    }

                    if (auto const open = weakFlyout.get())
                    {
                        open.Hide();
                    }

                    strong->GoToTick(*tick);

                    auto const label = seq::PositionLabel(strong->m_doc.Meter, strong->m_position);
                    strong->ShowMessage(res::FormatString(L"PositionEntryMovedFormat", label));
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to go to the position.")
            };

            box.KeyDown([goThere](auto&&, input::KeyRoutedEventArgs const& args)
            {
                if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                {
                    args.Handled(true);
                    goThere();
                }
            });

            go.Click([goThere](auto&&, auto&&)
            {
                goThere();
            });

            flyout.Opened([weakBox = winrt::make_weak(box)](auto&&, auto&&)
            {
                try
                {
                    if (auto const shown = weakBox.get())
                    {
                        shown.Focus(xaml::FocusState::Programmatic);
                        shown.SelectAll();
                    }
                }
                catch (...)
                {
                }
            });

            flyout.Content(panel);
            midiapp::UseMenuBackdrop(flyout);
            flyout.ShowAt(PositionDisplay());
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to show Go to position.")
    }

    _Use_decl_annotations_
    void MainWindow::StopAtSongEndIfDue(int64_t previous) noexcept
    {
        try
        {
            if (!seq::AppSettings::Current().StopAtSongEnd() || m_engine == nullptr || !m_engine->IsPlaying() ||
                m_engine->IsFollowing() || m_recording || m_slotTake.has_value())
            {
                return;
            }

            // A clip playing from the launcher plays on, on its own clock.
            auto const launched = std::any_of(m_launchViews.begin(), m_launchViews.end(), [](auto const& entry)
            {
                return entry.second.Mode != seq::TrackPlayMode::Timeline;
            });

            auto const end = seq::SequenceEndTick(m_doc);

            // Only crossing the end stops playback: started past it, playback runs on.
            if (launched || end <= 0 || previous >= end || m_position < end)
            {
                return;
            }

            // A loop that playback is inside of goes round instead.
            if (LoopToggle().IsChecked().GetBoolean() && m_loopEnd > m_loopStart && previous < m_loopEnd)
            {
                return;
            }

            Stop();
            SetPosition(end);
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to stop at the end of the song.")
    }
}
