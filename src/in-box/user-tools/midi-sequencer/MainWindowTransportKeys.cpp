// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The transport keys beside Home (#1354): End goes to the end of the song, where its last clip
// stops, and Page Up and Page Down go to the previous and next bar line, following the meter.
// The timeline's scroll bar keeps its own Home, End and Page keys while it has focus, and a list
// or a slider keeps them too.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "SequenceRender.h"
#include "TransportSteps.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double TicksPerFourFourBar = static_cast<double>(seq::TicksPerQuarterNote * 4);
    }

    bool MainWindow::FocusTakesPageKeys() noexcept
    {
        try
        {
            auto const root = Content().XamlRoot();

            if (root == nullptr)
            {
                return false;
            }

            auto const focused = input::FocusManager::GetFocusedElement(root);

            if (focused == nullptr)
            {
                return false;
            }

            if (auto const host = m_timelineBar.Host(); host != nullptr && focused == host)
            {
                return true;
            }

            return focused.try_as<controls::ListViewBase>() != nullptr ||
                focused.try_as<controls::ListViewItem>() != nullptr ||
                focused.try_as<controls::ScrollViewer>() != nullptr ||
                focused.try_as<controls::Slider>() != nullptr;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::GoToTick(int64_t tick) noexcept
    {
        try
        {
            SetPosition(tick);

            // The timeline follows only when the playhead would be out of sight.
            auto const x = static_cast<double>(m_position) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

            if (x < 0 || x > LaneWidth())
            {
                ScrollToTick(m_position);
            }
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to move the playhead.")
    }

    void MainWindow::GoToSongEnd() noexcept
    {
        GoToTick(seq::SequenceEndTick(m_doc));
    }

    _Use_decl_annotations_
    void MainWindow::StepBar(bool forward) noexcept
    {
        GoToTick(forward ? seq::NextBarTick(m_doc.Meter, m_position) : seq::PreviousBarTick(m_doc.Meter, m_position));
    }
}
