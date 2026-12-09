// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Momentary mute and solo, and mute groups (design section 76, idea 8 of section 66.3). The rules
// are in MuteGroups.h; this is the window's part.
//
// - M and S on a track's header and on its mixer strip click as before when pressed briefly. Held
//   longer than MomentaryHoldMilliseconds, by the pointer, a finger, or Enter while it has the focus,
//   the switch flips only while it's held. Space plays and stops there, as everywhere (KeyRouting.h). The button's own click at the end of a hold
//   is put back, so a hold is never an undo step. A screen reader's Invoke is a click.
// - Remote control controllers 26 and 27 hold them too (MainWindowRemote.cpp). A switch held from
//   two places is let go when both let go.
// - A hold changes only the copy the engine plays (PlayableSequence) and how M and S look, so the
//   engine's own mute ends sounding notes as a click does.
// - The mute group is a letter in Track setup and on the mixer strip. Changing it is an undo step.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ChoiceList.h"
#include "MuteGroups.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Only Enter: Space is the window's play and stop (FocusedPart::TrackFlag).
        bool IsHoldKey(_In_ winrt::Windows::System::VirtualKey key) noexcept
        {
            return key == winrt::Windows::System::VirtualKey::Enter;
        }

        // One M or S button's press. The button's Click handler owns it.
        struct FlagPress
        {
            seq::MomentaryPress Press{};
            bool ByKey{ false };

            // The button clicks itself when the pointer lets go of a hold; that click is put back.
            bool SwallowClick{ false };

            winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer Timer{ nullptr };
        };
    }

    _Use_decl_annotations_
    void MainWindow::PassSpaceToTransport(primitives::ToggleButton const& toggle)
    {
        // A ToggleButton clicks itself on Space before the window's Space shortcut gets the key,
        // so the switch takes Space first and plays or stops, as Space does everywhere else.
        // Enter isn't touched: it still clicks the switch (or holds M and S).
        toggle.PreviewKeyDown([weak = get_weak()](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                using winrt::Windows::System::VirtualKey;
                using winrt::Windows::UI::Core::CoreVirtualKeyStates;

                if (args.Key() != VirtualKey::Space)
                {
                    return;
                }

                for (auto const modifier : { VirtualKey::Control, VirtualKey::Shift, VirtualKey::Menu })
                {
                    auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(modifier);

                    if ((state & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down)
                    {
                        return;
                    }
                }

                args.Handled(true);

                auto strong = weak.get();

                if (!strong || args.KeyStatus().WasKeyDown)
                {
                    return;
                }

                if (strong->m_engine != nullptr && strong->m_engine->IsPlaying())
                {
                    strong->Stop();
                }
                else
                {
                    strong->Play(strong->m_position);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to play or stop from a track switch.")
        });

        // The button's own click comes on the key going up.
        toggle.PreviewKeyUp([](auto&&, input::KeyRoutedEventArgs const& args)
        {
            if (args.Key() == winrt::Windows::System::VirtualKey::Space)
            {
                args.Handled(true);
            }
        });
    }

    _Use_decl_annotations_
    void MainWindow::AttachMomentaryFlag(primitives::ToggleButton const& toggle, std::wstring const& trackId, wchar_t flag, seq::MomentarySource source)
    {
        std::erase_if(m_momentaryButtons, [](MomentaryButton const& entry) { return entry.Button.get() == nullptr; });

        // Space plays and stops while it has the focus (FocusedPart::TrackFlag, MainWindowKeyRouting.cpp).
        toggle.Tag(winrt::box_value(L"MomentaryFlag"));
        PassSpaceToTransport(toggle);

        auto const help = res::GetString(flag == L'M' ? L"MomentaryMuteHelp" : L"MomentarySoloHelp");
        automation::AutomationProperties::SetHelpText(toggle, help);
        controls::ToolTipService::SetToolTip(toggle, winrt::box_value(automation::AutomationProperties::GetName(toggle) + L"\n" + help));

        // A track already held from somewhere else shows as it plays.
        if (!m_heldMutes.Empty() || !m_heldSolos.Empty())
        {
            auto const held = seq::HeldMuteSolo(m_doc, m_heldMutes, m_heldSolos);

            if (auto const found = held.find(trackId); found != held.end())
            {
                toggle.IsChecked(flag == L'M' ? found->second.Muted : found->second.Soloed);
            }
        }

        auto state = std::make_shared<FlagPress>();
        std::weak_ptr<FlagPress> weakState{ state };
        auto weak = get_weak();

        // How the press ended. The end of a hold lets go of it.
        auto const end = [weak, weakState, trackId, flag, source](bool cancel)
        {
            auto const press = weakState.lock();

            if (press == nullptr)
            {
                return seq::PressEnd::Nothing;
            }

            if (press->Timer != nullptr)
            {
                press->Timer.Stop();
            }

            auto const how = cancel ? press->Press.Cancel() : press->Press.Release();

            if (how == seq::PressEnd::LetGo)
            {
                press->SwallowClick = true;

                if (auto strong = weak.get())
                {
                    strong->HoldTrackFlag(trackId, flag, source, false);

                    // The button's own click from this release comes before this runs, or not at
                    // all. After it, a click is a click again.
                    strong->DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weakState]()
                    {
                        if (auto const later = weakState.lock())
                        {
                            later->SwallowClick = false;
                        }
                    });
                }
            }

            return how;
        };

        // The timer that turns a press into a hold, made on the first press.
        auto const weakButton = winrt::make_weak(toggle);
        m_momentaryButtons.push_back(MomentaryButton{ weakButton, trackId, flag, source, [weakState, weakButton]()
        {
            if (auto press = weakState.lock(); press && press->Press.IsDown())
            {
                if (press->Timer) { press->Timer.Stop(); }
                press->Press.Cancel();
                press->SwallowClick = true;
                try
                {
                    if (auto button = weakButton.get())
                    {
                        button.ReleasePointerCaptures();
                        // The button may emit Click as capture is released. Don't suppress a later Invoke.
                        if (!button.DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weakState]()
                        {
                            if (auto later = weakState.lock(); later && !later->Press.IsDown()) { later->SwallowClick = false; }
                        }))
                        {
                            press->SwallowClick = false;
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to release a momentary button's capture.")
            }
        } });
        auto const begin = [weak, weakState, trackId, flag, source, end](bool byKey)
        {
            auto const press = weakState.lock();
            auto strong = weak.get();

            if (press == nullptr || !strong)
            {
                return;
            }

            // A press whose end never came (a key let go in another window) ends first.
            if (press->Press.IsDown())
            {
                end(true);
            }

            if (press->Timer == nullptr)
            {
                press->Timer = strong->DispatcherQueue().CreateTimer();
                press->Timer.IsRepeating(false);
                press->Timer.Tick([weak, weakState, trackId, flag, source](winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer const& timer, auto&&)
                {
                    try
                    {
                        auto const held = weakState.lock();
                        auto window = weak.get();

                        if (!held || !window)
                        {
                            return;
                        }

                        timer.Stop();
                        auto const now = ::GetTickCount64();

                        if (held->Press.HoldIfDue(now))
                        {
                            window->HoldTrackFlag(trackId, flag, source, true);
                        }
                        else if (auto const wait = held->Press.MillisecondsUntilHold(now); wait > 0)
                        {
                            // A timer can come a little early.
                            timer.Interval(std::chrono::milliseconds(wait));
                            timer.Start();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to hold a track's mute or solo.")
                });
            }

            press->Press.Press(::GetTickCount64());
            press->ByKey = byKey;
            press->SwallowClick = false;
            press->Timer.Interval(std::chrono::milliseconds(seq::MomentaryHoldMilliseconds));
            press->Timer.Start();
        };

        // The button handles the pointer itself, so these listen to what it handled too.
        auto const pressed = winrt::box_value(input::PointerEventHandler([begin](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto const element = sender.try_as<xaml::UIElement>();

                if (element == nullptr)
                {
                    return;
                }

                // A right-click doesn't press it.
                if (args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Mouse &&
                    !args.GetCurrentPoint(element).Properties().IsLeftButtonPressed())
                {
                    return;
                }

                begin(false);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to press a track's mute or solo.")
        }));

        auto const letGo = winrt::box_value(input::PointerEventHandler([end, weakState](auto&&, auto&&)
        {
            try
            {
                if (auto const press = weakState.lock(); press != nullptr && press->Press.IsDown() && !press->ByKey)
                {
                    end(false);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to let go of a track's mute or solo.")
        }));

        toggle.AddHandler(xaml::UIElement::PointerPressedEvent(), pressed, true);
        toggle.AddHandler(xaml::UIElement::PointerReleasedEvent(), letGo, true);
        toggle.AddHandler(xaml::UIElement::PointerCanceledEvent(), letGo, true);
        toggle.AddHandler(xaml::UIElement::PointerCaptureLostEvent(), letGo, true);

        // Enter: a short press clicks, a long one holds. Handled here, so the button
        // doesn't click as well, and a key held down doesn't click it over and over.
        toggle.PreviewKeyDown([begin](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                if (IsHoldKey(args.Key()))
                {
                    args.Handled(true);

                    if (!args.KeyStatus().WasKeyDown)
                    {
                        begin(true);
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to press a track's mute or solo.")
        });

        toggle.PreviewKeyUp([weak, end, weakState, trackId, flag](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                if (!IsHoldKey(args.Key()))
                {
                    return;
                }

                args.Handled(true);

                if (auto const press = weakState.lock(); press != nullptr && press->Press.IsDown() && press->ByKey)
                {
                    if (end(false) == seq::PressEnd::Click)
                    {
                        if (auto strong = weak.get())
                        {
                            strong->ClickTrackFlag(trackId, flag);
                        }
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to let go of a track's mute or solo.")
        });

        // Focus leaving lets a key's hold go. A finger's doesn't, so two fingers can hold two.
        toggle.LostFocus([end, weakState](auto&&, auto&&)
        {
            try
            {
                if (auto const press = weakState.lock(); press != nullptr && press->Press.IsDown() && press->ByKey)
                {
                    end(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to let go of a track's mute or solo.")
        });

        // Rebuilt while held (the header row or the mixer made again), the button lets go.
        toggle.Unloaded([end, weakState](auto&&, auto&&)
        {
            try
            {
                if (auto const press = weakState.lock(); press != nullptr && press->Press.IsDown())
                {
                    end(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to let go of a track's mute or solo.")
        });

        // The Click handler owns the press's state, so it lives as long as the button.
        toggle.Click([weak, state, trackId, flag](auto&&, auto&&)
        {
            try
            {
                auto strong = weak.get();

                if (!strong)
                {
                    return;
                }

                if (state->Press.IsHeld() || state->SwallowClick)
                {
                    state->SwallowClick = false;
                    strong->ShowHeldMuteSolo();
                    return;
                }

                strong->ClickTrackFlag(trackId, flag);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change a track's mute or solo.")
        });
    }

    _Use_decl_annotations_
    void MainWindow::ClickTrackFlag(std::wstring const& trackId, wchar_t flag) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr)
            {
                return;
            }

            // A click turns over what's saved, whatever a hold shows meanwhile.
            ToggleTrackFlag(trackId, flag, !(flag == L'M' ? track->Muted : track->Soloed));
            ShowHeldMuteSolo();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change a track's mute or solo.")
    }

    _Use_decl_annotations_
    void MainWindow::HoldTrackFlag(std::wstring const& trackId, wchar_t flag, seq::MomentarySource source, bool held) noexcept
    {
        try
        {
            auto& switches = flag == L'M' ? m_heldMutes : m_heldSolos;

            if (!(held ? switches.Press(trackId, source) : switches.Release(trackId, source)))
            {
                return;
            }

            if (m_engine != nullptr)
            {
                m_engine->SetSequence(PlayableSequence());
            }

            ShowHeldMuteSolo();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hold or let go of a track's mute or solo.")
    }

    _Use_decl_annotations_
    void MainWindow::ReleaseHeldMuteSolo(seq::MomentarySource source) noexcept
    {
        try
        {
            // Stop even a short press that hasn't reached its hold timer yet. Otherwise it can
            // mute a track after its pane or document has gone away.
            // Releasing capture can raise a button Click and prune expired buttons.
            std::vector<std::function<void()>> cancel;
            for (auto const& entry : m_momentaryButtons)
            {
                if (entry.Source == source && entry.CancelPress) { cancel.push_back(entry.CancelPress); }
            }
            for (auto const& stop : cancel) { stop(); }
            auto const mutes = m_heldMutes.ReleaseAll(source);
            auto const solos = m_heldSolos.ReleaseAll(source);

            if (!mutes && !solos)
            {
                return;
            }

            if (m_engine != nullptr)
            {
                m_engine->SetSequence(PlayableSequence());
            }

            ShowHeldMuteSolo();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to let go of the held mutes and solos.")
    }

    void MainWindow::ShowHeldMuteSolo() noexcept
    {
        try
        {
            std::erase_if(m_momentaryButtons, [](MomentaryButton const& entry) { return entry.Button.get() == nullptr; });

            if (m_momentaryButtons.empty())
            {
                return;
            }

            std::unordered_map<std::wstring, seq::MuteSoloShown> shown{};

            seq::ForEachTrack(m_doc, [&shown](seq::Track const& track, size_t)
            {
                shown[track.Id] = seq::MuteSoloShown{ track.Muted, track.Soloed };
                return true;
            });

            for (auto const& [id, now] : seq::HeldMuteSolo(m_doc, m_heldMutes, m_heldSolos))
            {
                shown[id] = now;
            }

            winrt::hstring const heldText = res::GetString(L"MomentaryHeldStatus");

            for (auto const& entry : m_momentaryButtons)
            {
                auto const button = entry.Button.get();
                auto const found = shown.find(entry.TrackId);

                if (button == nullptr || found == shown.end())
                {
                    continue;
                }

                auto const mute = entry.Flag == L'M';
                auto const on = mute ? found->second.Muted : found->second.Soloed;
                auto const checked = button.IsChecked() != nullptr && button.IsChecked().GetBoolean();

                if (checked != on)
                {
                    button.IsChecked(on);
                }

                auto const held = (mute ? m_heldMutes : m_heldSolos).IsHeld(entry.TrackId);
                automation::AutomationProperties::SetItemStatus(button, held ? heldText : winrt::hstring{});
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the held mutes and solos.")
    }

    // ---------------------------------------------------------------- mute groups

    _Use_decl_annotations_
    void MainWindow::FillMuteGroupChoices(controls::ComboBox const& combo, uint8_t selected)
    {
        auto const items = combo.Items();

        if (items.Size() != static_cast<uint32_t>(seq::MuteGroupCount) + 1)
        {
            items.Clear();
            midiapp::AppendChoice(items, res::GetString(L"MuteGroupNone"), 0);

            for (uint8_t group = 1; group <= seq::MuteGroupCount; ++group)
            {
                midiapp::AppendChoice(items, seq::MuteGroupLetter(group), group);
            }
        }

        if (!midiapp::SelectChoiceByValue(combo, selected))
        {
            midiapp::SelectChoiceByValue(combo, 0);
        }
    }

    _Use_decl_annotations_
    void MainWindow::SetTrackMuteGroup(std::wstring const& trackId, uint8_t group) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder || group > seq::MuteGroupCount || track->MuteGroup == group)
            {
                return;
            }

            EditTracks(std::wstring{ res::GetString(L"UndoMuteGroup") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, trackId); t != nullptr)
                {
                    t->MuteGroup = group;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the track's mute group.")
    }

    _Use_decl_annotations_
    void MainWindow::OnMuteGroupChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            auto const value = midiapp::SelectedChoiceValue(MuteGroupCombo(), -1);

            if (value >= 0 && value <= seq::MuteGroupCount)
            {
                SetTrackMuteGroup(m_inspectorTrackId, static_cast<uint8_t>(value));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the track's mute group.")
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MainWindow::MakeMixerMuteGroup(seq::Track const& track, MixerStripView& view)
    {
        // "Group" over the list, so the list has the strip's whole width: beside it, the list was
        // too narrow to show None ("N..." and then "No...").
        controls::Grid row{};
        row.Margin(xaml::Thickness{ 6, 4, 6, 0 });
        row.RowSpacing(1);

        for (int32_t i = 0; i < 2; ++i)
        {
            controls::RowDefinition line{};
            line.Height(xaml::GridLengthHelper::Auto());
            row.RowDefinitions().Append(line);
        }

        controls::TextBlock label{};
        label.Text(res::GetString(L"MixerMuteGroupShort"));
        label.FontSize(10);
        label.Foreground(BrushFor(m_palette.Text3));
        label.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.Children().Append(label);

        controls::ComboBox box{};
        box.FontSize(11);
        box.MinWidth(0);
        box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        box.VerticalAlignment(xaml::VerticalAlignment::Center);
        box.Padding(xaml::Thickness{ 4, 2, 0, 2 });
        box.Resources().Insert(winrt::box_value(L"ComboBoxThemeMinWidth"), winrt::box_value(0.0));
        box.ItemTemplate(RootGrid().Resources().Lookup(winrt::box_value(L"NamedChoiceTemplate")).as<xaml::DataTemplate>());

        automation::AutomationProperties::SetName(box, res::FormatString(L"MixerMuteGroupNameFormat", track.Name));
        controls::ToolTipService::SetToolTip(box, winrt::box_value(res::GetString(L"MixerMuteGroupTip")));

        // Filled before the handler is added, so building the strip isn't taken as a change.
        FillMuteGroupChoices(box, track.MuteGroup);

        box.SelectionChanged([weak = get_weak(), trackId = track.Id](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto strong = weak.get();
                auto const combo = sender.try_as<controls::ComboBox>();

                if (!strong || combo == nullptr || strong->m_mixerUpdating)
                {
                    return;
                }

                auto const value = midiapp::SelectedChoiceValue(combo, -1);

                if (value >= 0 && value <= seq::MuteGroupCount)
                {
                    strong->SetTrackMuteGroup(trackId, static_cast<uint8_t>(value));
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the track's mute group from the mixer.")
        });

        controls::Grid::SetRow(box, 1);
        row.Children().Append(box);

        view.MuteGroup = box;
        return row;
    }

    _Use_decl_annotations_
    void MainWindow::ShowMixerMuteGroup(MixerStripView const& view, seq::Track const& track) noexcept
    {
        auto const wasUpdating = m_mixerUpdating;

        try
        {
            if (view.MuteGroup != nullptr && midiapp::SelectedChoiceValue(view.MuteGroup, -1) != track.MuteGroup)
            {
                m_mixerUpdating = true;
                FillMuteGroupChoices(view.MuteGroup, track.MuteGroup);
            }
        }
        catch (...)
        {
        }

        m_mixerUpdating = wasUpdating;
    }
}
