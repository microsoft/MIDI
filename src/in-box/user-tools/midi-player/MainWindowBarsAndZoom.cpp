// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Going to the start or end of the song, moving a bar at a time, and zooming the note views.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BarNavigation.h"
#include "RollZoom.h"
#include "StringResources.h"

namespace native = ::midiplayer;
namespace res = ::midiplayer::resources;

namespace winrt::midiplayer::implementation
{
    namespace
    {
        // Back a bar pressed this soon after a bar line, while the music plays, goes to the bar
        // before rather than back to the start of the one just begun. Real time, so it feels the
        // same at any speed.
        constexpr double BarBackGraceSeconds = 0.5;

        constexpr double MicrosecondsPerSecond = 1000000.0;

        // One notch of a mouse wheel.
        constexpr int32_t WheelDeltaPerStep = 120;

        bool IsKeyDown(_In_ int virtualKey) noexcept
        {
            return (::GetKeyState(virtualKey) & 0x8000) != 0;
        }
    }

    // ------------------------------------------------------------------------------------
    // Start, end and bars
    // ------------------------------------------------------------------------------------

    void MainWindow::GoToStart() noexcept
    {
        try
        {
            if (m_currentSequence == nullptr || m_engine.Position().DurationMicroseconds == 0)
            {
                return;
            }

            m_engine.SeekToMicroseconds(0);

            UpdatePositionDisplay();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to go to the start.")
    }

    // While playing, this finishes the file, so the queue moves on just as it does at the end of
    // the music. Paused, it waits at the end, and Play starts the file again from the top.
    void MainWindow::GoToEnd() noexcept
    {
        try
        {
            auto const duration = m_engine.Position().DurationMicroseconds;

            if (m_currentSequence == nullptr || duration == 0)
            {
                return;
            }

            m_engine.SeekToMicroseconds(duration);

            UpdatePositionDisplay();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to go to the end.")
    }

    _Use_decl_annotations_
    void MainWindow::StepBar(bool forward) noexcept
    {
        try
        {
            auto const sequence = m_currentSequence;

            if (sequence == nullptr || !native::SequenceHasBars(*sequence))
            {
                return;
            }

            auto const position = m_engine.Position();

            if (position.DurationMicroseconds == 0)
            {
                return;
            }

            uint64_t target{ 0 };

            if (forward)
            {
                target = native::BarForwardTarget(*sequence, position.Microseconds);
            }
            else
            {
                auto const playing = m_engine.State() == native::PlaybackState::Playing;

                // The grace is real time, and the position is the file's own time.
                auto const grace = playing
                    ? static_cast<uint64_t>(BarBackGraceSeconds * MicrosecondsPerSecond * m_engine.PlaybackRate())
                    : uint64_t{ 0 };

                target = native::BarBackTarget(*sequence, position.Microseconds, grace);
            }

            m_engine.SeekToMicroseconds(target);

            UpdatePositionDisplay();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to move by a bar.")
    }

    void MainWindow::UpdateBarButtons() noexcept
    {
        try
        {
            auto const state = m_engine.State();

            auto const hasFile = m_currentSequence != nullptr &&
                state != native::PlaybackState::Empty &&
                m_engine.Position().DurationMicroseconds > 0 &&
                !m_busy;

            auto const hasBars = hasFile && native::SequenceHasBars(*m_currentSequence);

            GoToStartButton().IsEnabled(hasFile);
            GoToEndButton().IsEnabled(hasFile);
            BarBackButton().IsEnabled(hasBars);
            BarForwardButton().IsEnabled(hasBars);
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to update the bar buttons.")
    }

    _Use_decl_annotations_
    void MainWindow::OnGoToStartClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        GoToStart();
    }

    _Use_decl_annotations_
    void MainWindow::OnGoToEndClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        GoToEnd();
    }

    _Use_decl_annotations_
    void MainWindow::OnBarBackClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        StepBar(false);
    }

    _Use_decl_annotations_
    void MainWindow::OnBarForwardClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        StepBar(true);
    }

    _Use_decl_annotations_
    void MainWindow::OnGoToStartShortcut(input::KeyboardAccelerator const&, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            args.Handled(true);

            GoToStart();
            AnnouncePosition();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to go to the start from the keyboard.")
    }

    _Use_decl_annotations_
    void MainWindow::OnGoToEndShortcut(input::KeyboardAccelerator const&, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            args.Handled(true);

            GoToEnd();
            AnnouncePosition();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to go to the end from the keyboard.")
    }

    void MainWindow::AnnounceBar() noexcept
    {
        try
        {
            auto const sequence = m_currentSequence;

            if (sequence == nullptr || PositionSliderHasFocus())
            {
                return;
            }

            auto const position = m_engine.Position();

            // From the last bar, forward goes to the end, which has no bar of its own to name.
            if (position.Microseconds >= position.DurationMicroseconds)
            {
                AnnouncePosition();
                return;
            }

            auto const tick = native::TickHeardAt(*sequence, position.Microseconds);

            AnnounceShortcutResult(res::FormatString(L"AnnounceBarFormat", sequence->BarPositionAtTick(tick).Bar));
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to announce the bar.")
    }

    _Use_decl_annotations_
    void MainWindow::OnBarBackShortcut(input::KeyboardAccelerator const&, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            args.Handled(true);

            StepBar(false);
            AnnounceBar();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to go back a bar from the keyboard.")
    }

    _Use_decl_annotations_
    void MainWindow::OnBarForwardShortcut(input::KeyboardAccelerator const&, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            args.Handled(true);

            StepBar(true);
            AnnounceBar();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to go forward a bar from the keyboard.")
    }

    // ------------------------------------------------------------------------------------
    // Zoom
    // ------------------------------------------------------------------------------------

    void MainWindow::ApplyRollZoom() noexcept
    {
        try
        {
            if (m_rollZoomStep >= native::RollZoomScales.size())
            {
                m_rollZoomStep = native::DefaultRollZoomStep;
            }

            auto const scale = native::RollZoomScales[m_rollZoomStep];

            m_noteRoll.SetTimeScale(scale);
            m_keyboardRoll.SetTimeScale(scale);

            RollZoomInButton().IsEnabled(m_rollZoomStep > 0);
            RollZoomOutButton().IsEnabled(m_rollZoomStep + 1 < native::RollZoomScales.size());

            RenderNoteRoll();
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to zoom the notes.")
    }

    _Use_decl_annotations_
    void MainWindow::StepRollZoom(int32_t steps, bool announce) noexcept
    {
        try
        {
            auto const last = static_cast<int32_t>(native::RollZoomScales.size()) - 1;
            auto const step = std::clamp(static_cast<int32_t>(m_rollZoomStep) + steps, 0, last);

            if (static_cast<uint32_t>(step) == m_rollZoomStep)
            {
                return;
            }

            m_rollZoomStep = static_cast<uint32_t>(step);
            native::AppSettings::Current().RollZoomStep(m_rollZoomStep);

            ApplyRollZoom();

            if (announce)
            {
                // Says how much music is on screen, which means more than a zoom percentage.
                auto const scale = native::RollZoomScales[m_rollZoomStep];
                auto const seconds = m_keyboardView
                    ? native::KeyboardRollRenderer::SecondsAhead * scale
                    : (native::NoteRollRenderer::SecondsBehind + native::NoteRollRenderer::SecondsAhead) * scale;

                auto const rounded = std::round(seconds * 10.0) / 10.0;

                AnnounceShortcutResult(res::FormatString(L"AnnounceZoomFormat", std::format(L"{:g}", rounded)));
            }
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to change the zoom.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRollZoomInClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        StepRollZoom(-1, true);
    }

    _Use_decl_annotations_
    void MainWindow::OnRollZoomOutClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        StepRollZoom(1, true);
    }

    _Use_decl_annotations_
    void MainWindow::OnRollPointerWheelChanged(foundation::IInspectable const&, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const properties = args.GetCurrentPoint(nullptr).Properties();

            if (properties.IsHorizontalMouseWheel())
            {
                return;
            }

            args.Handled(true);

            m_rollWheelDelta += properties.MouseWheelDelta();

            auto const notches = m_rollWheelDelta / WheelDeltaPerStep;

            if (notches == 0)
            {
                return;
            }

            m_rollWheelDelta -= notches * WheelDeltaPerStep;

            // Rolling the wheel away zooms in, as it does in a map or a photo.
            StepRollZoom(-notches, false);
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to zoom the notes with the wheel.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRootKeyDown(foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
    {
        try
        {
            auto const key = args.Key();

            if (key != winrt::Windows::System::VirtualKey::PageUp && key != winrt::Windows::System::VirtualKey::PageDown)
            {
                return;
            }

            // A slider or a list with focus has already used the key by the time it gets here.
            // A modified Page Up or Page Down is left for whatever else wants it.
            if (m_currentSequence == nullptr || IsKeyDown(VK_CONTROL) || IsKeyDown(VK_SHIFT) || IsKeyDown(VK_MENU))
            {
                return;
            }

            args.Handled(true);

            StepRollZoom(key == winrt::Windows::System::VirtualKey::PageUp ? -1 : 1, true);
        }
        MIDI_PLAYER_CATCH_AND_LOG(L"Unable to zoom the notes from the keyboard.")
    }
}
