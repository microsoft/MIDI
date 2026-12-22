// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Hearing chords in the Chords window (chord-editor-proposal.md, section 7). Pointing at a
// chord plays it after a short pause, pressing holds it, and In context plays the chords around
// it, one beat each. One chord at a time, on Default output, softer than the tracks, and never
// while the song plays or records.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"

#include "Harmony.h"

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;

    namespace
    {
        // A little softer than the tracks, the way Play chords is.
        constexpr uint16_t ChordsPreviewVelocity = 0x6000;

        // How long a chord plays when nothing holds it.
        constexpr std::chrono::milliseconds ChordsPreviewLength{ 1000 };
    }

    bool MainWindow::ChordsMayPlay() const noexcept
    {
        try
        {
            if (m_closing || !m_chords || !m_chords->Root || !m_chords->Root.IsLoaded() ||
                m_recording.load() || m_slotTake || (m_engine && m_engine->IsPlaying()))
            {
                return false;
            }

            DWORD process{};
            ::GetWindowThreadProcessId(::GetForegroundWindow(), &process);
            return process == ::GetCurrentProcessId() && !m_chords->Target.Covered();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check whether chord previews can play.")
        return false;
    }

    // The preview's notes on Default output. A chord that
    // shares notes with the one before keeps those sounding. Nothing stops everything.
    _Use_decl_annotations_
    void MainWindow::SoundChord(std::vector<uint8_t> const& notes) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane)
            {
                return;
            }

            auto const send = [this](seq::PreviewVoice const& voice, bool on) { SendPreviewVoice(voice, on); };
            auto const output = notes.empty() ? seq::EndpointRef{} : DefaultOutput();

            if (notes.empty() || output.IsEmpty())
            {
                pane->Voices.StopAll(send);
                return;
            }

            seq::TrackDestination destination{};
            destination.Endpoint = output;

            std::vector<seq::PreviewVoice> wanted{};

            for (auto const note : notes)
            {
                wanted.push_back(seq::PreviewVoice{ .Destination = destination, .Number = note, .Velocity = ChordsPreviewVelocity });
            }

            pane->Voices.Play(wanted, seq::MaximumClipPreviewNotes, send);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play a chord from the Chords window.")
    }

    // Plays a chord for about a second, or with In context on, the chord before it in the song,
    // then it, then the chord after, one beat each at the song's tempo there.
    _Use_decl_annotations_
    void MainWindow::HearChord(seq::ChordEvent const& chord) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->StepTimer || !ChordsMayPlay())
            {
                return;
            }

            std::vector<seq::ChordEvent> steps{};
            auto length = ChordsPreviewLength;

            if (pane->PlayInContext && m_doc.Harmony)
            {
                auto const& chords = m_doc.Harmony->Chords;
                auto const target = pane->Target;

                // The chords either side of the one being edited, or of where a pick would add one.
                std::optional<size_t> before{};
                std::optional<size_t> after{};

                if (target.Shows == seq::ChordsShows::Chord && target.Index < chords.size())
                {
                    if (target.Index > 0) { before = target.Index - 1; }
                    if (target.Index + 1 < chords.size()) { after = target.Index + 1; }
                }
                else
                {
                    auto const place = ChordsPanePlace();

                    for (size_t i = 0; i < chords.size(); ++i)
                    {
                        if (chords[i].Tick < place)
                        {
                            before = i;
                        }
                        else if (!after)
                        {
                            after = i;
                        }
                    }
                }

                if (before) { steps.push_back(chords[*before]); }
                steps.push_back(chord);
                if (after) { steps.push_back(chords[*after]); }

                auto const bpm = TempoNow(chord.Tick);
                auto const beat = bpm > 0.0 ? 60000.0 / bpm : 500.0;
                length = std::chrono::milliseconds{ static_cast<int64_t>(std::clamp(beat, 150.0, 2000.0)) };
            }
            else
            {
                steps.push_back(chord);
            }

            PlayChordSteps(std::move(steps), length);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hear a chord in the Chords window.")
    }

    // Chords one after another, each for length, stopping whatever was playing first.
    _Use_decl_annotations_
    void MainWindow::PlayChordSteps(std::vector<seq::ChordEvent> steps, std::chrono::milliseconds length, bool fromPointing) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->StepTimer || steps.empty() || !ChordsMayPlay())
            {
                return;
            }

            auto voiced = seq::ChordPreviewSteps(steps, pane->SmoothVoiceLeading);
            pane->HoverTimer.Stop();
            pane->Pointed.reset();
            pane->PointedSteps.clear();
            pane->StepTimer.Stop();
            pane->Holding = false;
            pane->StepsFromPointing = fromPointing;
            pane->Steps = std::move(voiced);
            pane->Step = 0;
            SoundChord(pane->Steps.front());
            pane->StepTimer.Interval(length);
            pane->StepTimer.Start();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play chords in the Chords window.")
    }

    _Use_decl_annotations_
    void MainWindow::HearProgression(std::vector<seq::ChordEvent> const& chords, bool fromPointing) noexcept
    {
        try
        {
            if (chords.empty())
            {
                return;
            }

            auto const bpm = TempoNow(chords.front().Tick);
            auto const beat = bpm > 0.0 ? 60000.0 / bpm : 500.0;
            PlayChordSteps(chords, std::chrono::milliseconds{ static_cast<int64_t>(std::clamp(beat, 150.0, 2000.0)) }, fromPointing);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hear a progression in the Chords window.")
    }

    // Pressing a chord, or Space on it, sounds it until it's let go. Nothing lets it go.
    _Use_decl_annotations_
    void MainWindow::HoldChord(std::optional<seq::ChordEvent> const& chord) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->StepTimer)
            {
                return;
            }

            if (chord)
            {
                if (!ChordsMayPlay())
                {
                    return;
                }

                pane->HoverTimer.Stop();
                pane->Pointed.reset();
                pane->PointedSteps.clear();
                pane->StepTimer.Stop();
                pane->Steps.clear();
                pane->StepsFromPointing = false;
                pane->Holding = true;
                SoundChord(seq::ChordNotes(*chord));
            }
            else if (std::exchange(pane->Holding, false) && pane->Steps.empty())
            {
                SoundChord({});
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hold a chord in the Chords window.")
    }

    // Pointing at a chord, or moving to it with the keyboard, plays it after a short pause, so a
    // sweep across the window doesn't play everything on the way. Only with On hover on.
    _Use_decl_annotations_
    void MainWindow::PointAtChord(std::optional<seq::ChordEvent> const& chord) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->HoverTimer)
            {
                return;
            }

            pane->HoverTimer.Stop();
            pane->Pointed.reset();
            pane->PointedSteps.clear();

            // Leaving a progression that pointing started stops it.
            if (!chord && pane->StepsFromPointing)
            {
                pane->StepsFromPointing = false;
                pane->StepTimer.Stop();
                pane->Steps.clear();

                if (!pane->Holding)
                {
                    SoundChord({});
                }
            }

            if (chord && !pane->Holding && seq::AppSettings::Current().PlayChordsOnHover() && ChordsMayPlay())
            {
                pane->Pointed = chord;
                pane->HoverTimer.Start();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to point at a chord in the Chords window.")
    }

    // Pointing at a progression plays it once, after the same short pause.
    _Use_decl_annotations_
    void MainWindow::PointAtProgression(std::vector<seq::ChordEvent> const& chords) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->HoverTimer)
            {
                return;
            }

            PointAtChord(std::nullopt);

            if (!chords.empty() && !pane->Holding && seq::AppSettings::Current().PlayChordsOnHover() && ChordsMayPlay())
            {
                pane->PointedSteps = chords;
                pane->HoverTimer.Start();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to point at a progression in the Chords window.")
    }

    void MainWindow::StopChordsPreview() noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || (!pane->Pointed && pane->PointedSteps.empty() && pane->Steps.empty() &&
                !pane->Holding && !pane->Voices.IsSounding()))
            {
                return;
            }

            if (pane->HoverTimer) { pane->HoverTimer.Stop(); }
            if (pane->StepTimer) { pane->StepTimer.Stop(); }

            pane->Pointed.reset();
            pane->PointedSteps.clear();
            pane->Steps.clear();
            pane->Holding = false;
            pane->StepsFromPointing = false;
            SoundChord({});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the Chords window's preview.")
    }

    // Pointing, pressing and the keyboard, for a control that stands for a chord: a pad, a chip,
    // a card. chordOf gives the chord it would make now, or nothing.
    _Use_decl_annotations_
    void MainWindow::WireChordHearing(controls::Control const& control, std::function<std::optional<seq::ChordEvent>()> const& chordOf)
    {
        auto const generation = m_chords ? m_chords->Generation : 0;

        // Runs action on the window while this pane is still the one shown.
        auto const on = [weak = get_weak(), generation](auto action)
        {
            return [weak, generation, action](auto&&...)
            {
                try
                {
                    auto const window = weak.get();

                    if (window && window->m_chords && window->m_chords->Generation == generation)
                    {
                        action(*window);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to hear a chord in the Chords window.")
            };
        };

        control.PointerEntered(on([chordOf](MainWindow& window) { window.PointAtChord(chordOf()); }));
        control.PointerExited(on([](MainWindow& window) { window.PointAtChord(std::nullopt); }));
        control.LostFocus(on([](MainWindow& window) { window.PointAtChord(std::nullopt); }));

        control.GotFocus([weak = get_weak(), generation, chordOf, weakControl = winrt::make_weak(control)](auto&&, auto&&)
        {
            try
            {
                auto const window = weak.get();
                auto const focused = weakControl.get();

                if (window && focused && window->m_chords && window->m_chords->Generation == generation &&
                    focused.FocusState() == xaml::FocusState::Keyboard)
                {
                    window->PointAtChord(chordOf());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to hear a chord in the Chords window.")
        });

        // A button handles its own presses, so these see them anyway.
        auto const press = on([chordOf](MainWindow& window) { window.HoldChord(chordOf()); });
        auto const release = on([](MainWindow& window) { window.HoldChord(std::nullopt); });

        control.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler(
            [press, weakControl = winrt::make_weak(control)](foundation::IInspectable const&, input::PointerRoutedEventArgs const& args)
            {
                try
                {
                    auto const pressed = weakControl.get();

                    if (pressed && args.GetCurrentPoint(pressed).Properties().IsLeftButtonPressed())
                    {
                        press();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to hold a chord in the Chords window.")
            })), true);

        for (auto const& routed : { xaml::UIElement::PointerReleasedEvent(), xaml::UIElement::PointerCaptureLostEvent(), xaml::UIElement::PointerCanceledEvent() })
        {
            control.AddHandler(routed, winrt::box_value(input::PointerEventHandler(
                [release](foundation::IInspectable const&, input::PointerRoutedEventArgs const&) { release(); })), true);
        }

        // Space holds the chord like a press. The button still clicks when it's let go.
        control.PreviewKeyDown([press](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            if (args.Key() == winrt::Windows::System::VirtualKey::Space && !args.KeyStatus().WasKeyDown)
            {
                press();
            }
        });

        control.PreviewKeyUp([release](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            if (args.Key() == winrt::Windows::System::VirtualKey::Space)
            {
                release();
            }
        });
    }

    // Each frame while the song plays, and when the playhead moves: the ring on the pad of the
    // chord playing, and the card when it follows playback.
    _Use_decl_annotations_
    void MainWindow::ShowChordsPlaying(int64_t tick) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->Root || !pane->Root.IsLoaded())
            {
                return;
            }

            std::optional<size_t> playing{};

            if (m_doc.Harmony && m_engine != nullptr && m_engine->IsPlaying())
            {
                auto const& chords = m_doc.Harmony->Chords;

                for (size_t i = 0; i < chords.size(); ++i)
                {
                    if (chords[i].Tick <= tick && tick < chords[i].Tick + chords[i].Length)
                    {
                        playing = i;
                        break;
                    }
                }
            }

            pane->PlayingTick = tick;

            if (playing != pane->PlayingIndex)
            {
                pane->PlayingIndex = playing;
                UpdateChordsPads();
                ShowChordsMapPlaying();

                if (m_chordsFollowPlayback)
                {
                    QueueChordsPaneUpdate();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the chord playing in the Chords window.")
    }
}
