// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The middle of the status bar says what the toolbar button under the pointer does, with its keys:
// "Click or Space: Play or stop". The text and the rules come from CommandKit's ActionHints, and
// the pointer tracking from the docking library's ActionHintAttachment.
//
// Only buttons whose click runs the same command as its keys say so. A button that opens a list
// or a panel by itself doesn't claim the command's keys do the same.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"

#include <utility>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    void MainWindow::InitializeStatusHints() noexcept
    {
        try
        {
            if (m_actionHints) { return; }
            auto const hints = std::make_shared<commandkit::ActionHints>(m_commandRegistry);
            hints->SetSink([weak = get_weak()](std::wstring const& text)
            {
                if (auto const window = weak.get())
                {
                    window->ActionHintText().Text(text);
                }
            });
            m_actionHints = hints;

            auto const click = std::wstring{ res::GetString(L"ActionHintClick") };
            auto const runs = [&](xaml::UIElement const& element, std::wstring id)
            {
                m_actionHintAttachments.emplace_back(hints, element, [click, id = std::move(id)]()
                {
                    return std::vector<commandkit::ActionHint>{ { id, click, {} } };
                });
            };

            runs(GoToStartButton(), L"transport.goToStart");
            runs(PreviousBarButton(), L"transport.stepBarBack");
            runs(PlayButton(), L"transport.playStop");
            runs(StopButton(), L"transport.stop");
            runs(NextBarButton(), L"transport.stepBarForward");
            runs(GoToEndButton(), L"transport.goToSongEnd");
            runs(RecordButton(), L"record.record");
            runs(PerformanceToggle(), L"record.recordPerformance");
            runs(CaptureButton(), L"record.capture");
            runs(LoopToggle(), L"tempo.loop");
            runs(TapTempoButton(), L"tempo.tapTempo");
            runs(UndoButton(), L"edit.undo");
            runs(RedoButton(), L"edit.redo");
            runs(AddTrackButton(), L"track.addTrack");
            runs(LauncherToggle(), L"arrange.launcher");

            // The Speed button opens a list. Its keys change the speed without the list.
            m_actionHintAttachments.emplace_back(hints, SpeedButton(), []()
            {
                return std::vector<commandkit::ActionHint>{
                    { L"transport.speedSlower", {}, {} },
                    { L"transport.speedFaster", {}, {} },
                    { L"transport.speedNormal", {}, {} },
                };
            });
        }
        catch (...)
        {
            // The status bar line is help, not a feature the window needs: carry on without it.
            LOG_CAUGHT_EXCEPTION();
            CloseStatusHints();
        }
    }

    void MainWindow::CloseStatusHints() noexcept
    {
        // The attachments go first, so no pointer event reaches the hints while they close.
        m_actionHintAttachments.clear();
        if (auto const hints = std::exchange(m_actionHints, nullptr))
        {
            hints->Close();
        }
    }
}
