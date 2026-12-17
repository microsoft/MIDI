// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The transport keys: End and Ctrl+End go to the end of the song, where its last clip stops, and
// Num - and Num + go to the previous and next bar line, following the meter. The Previous bar,
// Next bar and Go to end buttons run the same commands.
// The timeline's scroll bar keeps its own Home, End and Page keys, with Ctrl too, while it has
// focus, and a list or a slider keeps them too (MainWindowKeyRouting.cpp).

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
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::GoToTick(int64_t tick) noexcept
    {
        try
        {
            auto moved = SetPosition(tick);
            if (!moved.IsDone()) { return moved; }

            // The timeline follows only when the playhead would be out of sight.
            auto const x = static_cast<double>(m_position) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

            if (x < 0 || x > LaneWidth())
            {
                ScrollToTick(m_position);
            }
            return moved;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the playhead.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Moving to the position threw.");
    }

    seq::CommandResult MainWindow::GoToSongEnd() noexcept
    {
        return GoToTick(seq::SequenceEndTick(m_doc));
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::StepBar(bool forward) noexcept
    {
        return GoToTick(forward ? seq::NextBarTick(m_doc.Meter, m_position) : seq::PreviousBarTick(m_doc.Meter, m_position));
    }

    // The transport buttons run the same commands as the keys and the Transport menu.
    _Use_decl_annotations_
    void MainWindow::OnPreviousBarClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"transport.stepBarBack", commandkit::Source::Button);
    }

    _Use_decl_annotations_
    void MainWindow::OnNextBarClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"transport.stepBarForward", commandkit::Source::Button);
    }

    _Use_decl_annotations_
    void MainWindow::OnGoToEndClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"transport.goToSongEnd", commandkit::Source::Button);
    }

    // Each transport button's tip names what it does and the first key now assigned to its command,
    // which changes when a person changes the keyboard shortcuts. The four buttons that only have
    // a name put it in a shared format; Play, Stop, Record and Loop have a sentence of their own.
    // The stage view's Play button gets the same tip as the transport's.
    void MainWindow::RefreshTransportShortcutTips() noexcept
    {
        try
        {
            if (m_closing) { return; }

            auto const tip = [this](xaml::FrameworkElement const& button, wchar_t const* id, wchar_t const* nameKey)
            {
                auto const name = res::GetString(nameKey);
                auto const keys = m_commandRegistry.Effective(id);
                auto const text = keys.empty() ? name :
                    res::FormatString(L"TransportTipWithKeyFormat", name, commandkit::DisplayText(keys.front()));
                controls::ToolTipService::SetToolTip(button, winrt::box_value(text));
            };

            auto const sentence = [this](xaml::FrameworkElement const& button, wchar_t const* id, wchar_t const* withKey, wchar_t const* withoutKey)
            {
                auto const keys = m_commandRegistry.Effective(id);
                auto const text = keys.empty() ? res::GetString(withoutKey) :
                    res::FormatString(withKey, commandkit::DisplayText(keys.front()));
                controls::ToolTipService::SetToolTip(button, winrt::box_value(text));
            };

            tip(GoToStartButton(), L"transport.goToStart", L"CommandNameGoToStart");
            tip(PreviousBarButton(), L"transport.stepBarBack", L"CommandNameStepBarBack");
            tip(NextBarButton(), L"transport.stepBarForward", L"CommandNameStepBarForward");
            tip(GoToEndButton(), L"transport.goToSongEnd", L"CommandNameGoToSongEnd");

            sentence(PlayButton(), L"transport.playStop", L"TransportTipPlayFormat", L"TransportTipPlayNoKey");
            sentence(StopButton(), L"transport.stop", L"TransportTipStopFormat", L"TransportTipStopNoKey");
            sentence(RecordButton(), L"record.record", L"TransportTipRecordFormat", L"TransportTipRecordNoKey");
            sentence(LoopToggle(), L"tempo.loop", L"TransportTipLoopFormat", L"TransportTipLoopNoKey");

            // The stage view is built the first time it opens, and its Play button shows the same key.
            if (m_stagePlay)
            {
                sentence(m_stagePlay, L"transport.playStop", L"TransportTipPlayFormat", L"TransportTipPlayNoKey");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the transport buttons' keys.")
    }
}
