// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Performance states (design section 80, idea 13 of section 66.3): a named snapshot of the mix,
// recalled with one press. PerformanceStates.h has the part with no XAML.
//
// - A state keeps each track's mute, solo, T, I and the mixer's six controllers (volume, pan,
//   expression, reverb, chorus and delay, the ones the track set), the sequence's live transpose
//   button and amount, and Intensity and Variation. Not the live tempo: a state is the mix, and a
//   tempo change is a move with its own timing (Tempo to…, Half tempo, Double tempo).
// - Saved mute and solo only. A momentary hold is never kept, and one held while a state is
//   recalled still holds.
// - Recalling one changes the tracks as one undo step and sends each controller that changed to
//   its device, unless an automation lane plays it. The live values aren't undone: transpose,
//   Intensity and Variation are set as their own controls set them.
// - While playing, a recall waits for the next bar line (or happens now, by the setting in the
//   list). A scene can name a state: launched by hand, by a remote control or by its Then, the
//   scene recalls it where it takes over. A Then's is put in as soon as the Then is counting
//   toward its scene, so it's in before the music at that bar is handed over.
// - The list is in a flyout from States in the MIDI Mixer's header, and in a card in the stage
//   view's side panel. Right-click a state for Recall now, Update to what's set now, Rename… and
//   Delete. Remote control notes 110 to 117 on the sequence's channel recall states 1 to 8.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "PerformanceStates.h"
#include "StringResources.h"

#include <algorithm>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Recalls waiting at once, at most. The oldest goes first.
        constexpr size_t MaximumWaitingRecalls = 16;

        // How many states the remote control reaches, and the list numbers.
        constexpr size_t NumberedStates = seq::RemoteStateCount;
    }

    // ---------------------------------------------------------------- names

    _Use_decl_annotations_
    std::wstring MainWindow::StateDisplayName(seq::PerformanceState const& state) const
    {
        if (!state.Name.empty())
        {
            return state.Name;
        }

        auto const found = std::find_if(m_doc.States.begin(), m_doc.States.end(), [&state](seq::PerformanceState const& candidate) { return candidate.Id == state.Id; });
        return std::wstring{ res::FormatString(L"StateDefaultNameFormat", static_cast<size_t>(found - m_doc.States.begin()) + 1) };
    }

    // ---------------------------------------------------------------- the list

    _Use_decl_annotations_
    void MainWindow::OnMixerStatesClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            controls::Flyout flyout{};
            flyout.Content(MakeStatesPanel(false));
            flyout.Closed([weak = get_weak()](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->m_statesFlyout = nullptr;
                }
            });

            m_statesFlyout = flyout;
            flyout.ShowAt(MixerStatesButton());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance states.")
    }

    _Use_decl_annotations_
    controls::StackPanel MainWindow::MakeStatesPanel(bool forStage)
    {
        auto weak = get_weak();
        auto const promptRoot = [forStage](MainWindow& window, seq::CommandContext origin) -> xaml::XamlRoot
        {
            auto const resolve = [&]() -> xaml::XamlRoot
            {
                if (window.m_closing) { return nullptr; }
                if (origin.Document != window.m_document.Id())
                {
                    window.ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::DocumentChanged)));
                    return nullptr;
                }
                auto root = window.m_shellCommandTargets.Resolve(origin.ShellTarget);
                if (!window.IsShellCommandTargetCurrent(origin, root))
                {
                    window.ShowMessage(res::GetString(L"ShellHostUnavailable"));
                    return nullptr;
                }
                return root;
            };
            auto root = resolve();
            if (root && !forStage)
            {
                if (auto flyout = window.m_statesFlyout; flyout && flyout.IsOpen() && flyout.Target() && flyout.Target().XamlRoot() == root)
                {
                    flyout.Hide();
                    return resolve();
                }
            }
            return root;
        };

        controls::StackPanel panel{};
        panel.Spacing(forStage ? 8 : 4);

        if (!forStage)
        {
            panel.Width(300);

            controls::TextBlock heading{};
            heading.Text(res::GetString(L"StatesHeader"));
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            heading.Margin(xaml::Thickness{ 0, 0, 0, 4 });
            automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level2);
            panel.Children().Append(heading);
        }

        if (m_doc.States.empty())
        {
            controls::TextBlock empty{};
            empty.Text(res::GetString(L"StatesEmpty"));
            empty.TextWrapping(xaml::TextWrapping::Wrap);
            empty.FontSize(forStage ? 16 : 13);
            empty.Foreground(BrushFor(m_palette.Text3));
            panel.Children().Append(empty);
        }

        for (size_t i = 0; i < m_doc.States.size(); ++i)
        {
            auto const& state = m_doc.States[i];
            auto const id = state.Id;
            auto const name = StateDisplayName(state);
            auto const numbered = i < NumberedStates;

            controls::Button button{};
            button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            button.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);

            controls::TextBlock text{};
            text.Text(numbered ? res::FormatString(L"StateNumberedFormat", i + 1, name) : winrt::hstring{ name });
            text.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            button.Content(text);

            if (forStage)
            {
                // Big enough to read from a few feet away and to press with a finger.
                button.MinHeight(56);
                button.FontSize(18);
            }

            auto const spoken = numbered ? res::FormatString(L"StateRecallNameFormat", i + 1, name) : res::FormatString(L"StateRecallUnnumberedFormat", name);
            automation::AutomationProperties::SetName(button, spoken);
            automation::AutomationProperties::SetHelpText(button, res::GetString(L"StateRecallTip"));
            controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(L"StateRecallTip")));

            // The state recalled last has an accent edge, and says so to a screen reader.
            if (id == m_stateRecalledLast)
            {
                button.BorderBrush(BrushFor(m_palette.Accent));
                button.BorderThickness(xaml::Thickness{ 2, 2, 2, 2 });
                automation::AutomationProperties::SetItemStatus(button, res::GetString(L"StateRecalledLast"));
            }

            auto const waiting = std::any_of(m_stateRecalls.begin(), m_stateRecalls.end(), [&id](seq::PendingStateRecall const& pending) { return pending.StateId == id; });

            if (waiting)
            {
                automation::AutomationProperties::SetItemStatus(button, res::GetString(L"StateWaiting"));
            }

            button.Click([weak, id](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->RecallState(id, false);
                }
            });

            controls::MenuFlyout menu{};
            auto const origin = std::make_shared<seq::CommandContext>();
            menu.Opening([weak, anchor = winrt::make_weak(button), origin](auto&&, auto&&)
            {
                try
                {
                    *origin = {};
                    auto const window = weak.get();
                    auto const owner = anchor.get();
                    if (window && owner)
                    {
                        *origin = { .Document = window->m_document.Id(), .ShellTarget = window->m_shellCommandTargets.Capture(owner.XamlRoot()) };
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to capture the performance state menu's origin.")
            });

            controls::MenuFlyoutItem now{};
            now.Text(res::GetString(L"MenuStateRecallNow"));
            now.Click([weak, id](auto&&, auto&&) { if (auto s = weak.get()) { s->RecallState(id, true); } });
            menu.Items().Append(now);

            controls::MenuFlyoutItem update{};
            update.Text(res::GetString(L"MenuStateUpdate"));
            update.Click([weak, id](auto&&, auto&&) { if (auto s = weak.get()) { s->UpdateStateToNow(id); } });
            menu.Items().Append(update);

            controls::MenuFlyoutItem rename{};
            rename.Text(res::GetString(L"MenuStateRename"));
            rename.Click([weak, promptRoot, id, origin](auto&&, auto&&)
            {
                try
                {
                    if (auto window = weak.get())
                    {
                        if (auto root = promptRoot(*window.get(), *origin)) { window->RenameState(id, root); }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to open the performance state rename prompt.")
            });
            menu.Items().Append(rename);

            controls::MenuFlyoutItem remove{};
            remove.Text(res::GetString(L"MenuStateDelete"));
            remove.Click([weak, id](auto&&, auto&&) { if (auto s = weak.get()) { s->DeleteState(id); } });
            menu.Items().Append(remove);

            button.ContextFlyout(menu);
            panel.Children().Append(button);
        }

        controls::Button save{};
        save.Content(winrt::box_value(res::GetString(L"StatesSave")));
        save.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        save.Margin(xaml::Thickness{ 0, 6, 0, 0 });
        save.IsEnabled(m_doc.States.size() < seq::MaximumPerformanceStates);
        automation::AutomationProperties::SetName(save, res::GetString(L"StatesSave"));
        automation::AutomationProperties::SetHelpText(save, res::GetString(L"StatesSaveTip"));
        controls::ToolTipService::SetToolTip(save, winrt::box_value(res::GetString(L"StatesSaveTip")));

        if (forStage)
        {
            save.MinHeight(56);
            save.FontSize(18);
        }

        save.Click([weak, promptRoot](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto strong = weak.get())
                {
                    auto const root = sender.as<xaml::FrameworkElement>().XamlRoot();
                    if (auto current = promptRoot(*strong.get(), { .Document = strong->m_document.Id(), .ShellTarget = strong->m_shellCommandTargets.Capture(root) }))
                    {
                        strong->PromptToSaveState(current);
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open the performance state save prompt.")
        });
        panel.Children().Append(save);

        controls::CheckBox atBar{};
        atBar.Content(winrt::box_value(res::GetString(L"StatesAtNextBar")));
        atBar.IsChecked(seq::AppSettings::Current().RecallStatesAtNextBar());
        automation::AutomationProperties::SetHelpText(atBar, res::GetString(L"StatesAtNextBarTip"));
        controls::ToolTipService::SetToolTip(atBar, winrt::box_value(res::GetString(L"StatesAtNextBarTip")));
        atBar.Click([](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto const checked = sender.as<controls::CheckBox>().IsChecked();
                seq::AppSettings::Current().RecallStatesAtNextBar(checked != nullptr && checked.GetBoolean());
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change when a state is recalled.")
        });
        panel.Children().Append(atBar);

        return panel;
    }

    void MainWindow::FillStageStates()
    {
        controls::TextBlock caption{};
        caption.Text(res::GetString(L"StageStatesHeader"));
        caption.FontSize(18);
        automation::AutomationProperties::SetAccessibilityView(caption, automation::Peers::AccessibilityView::Raw);

        m_stageStates = controls::StackPanel{};
        m_stageStatesShown.clear();

        controls::StackPanel panel{};
        panel.Spacing(8);
        panel.Children().Append(caption);
        panel.Children().Append(m_stageStates);

        controls::Border card{};
        card.Padding(xaml::Thickness{ 16, 12, 16, 12 });
        card.CornerRadius(xaml::CornerRadius{ 8, 8, 8, 8 });
        card.BorderThickness(xaml::Thickness{ 1, 1, 1, 1 });
        card.BorderBrush(BrushFor(m_palette.Divider));
        card.Child(panel);
        automation::AutomationProperties::SetName(card, res::GetString(L"StatesHeader"));

        StageSidePanel().Children().Append(card);
        UpdateStageSlots();
        UpdateStateViews();
    }

    void MainWindow::UpdateStateViews() noexcept
    {
        try
        {
            // What the lists show: made again only when it changes.
            std::wstring shown{ m_stateRecalledLast };

            for (auto const& state : m_doc.States)
            {
                shown += L'\n';
                shown += state.Id;
                shown += L'\t';
                shown += state.Name;
            }

            for (auto const& pending : m_stateRecalls)
            {
                shown += L"\nwaiting ";
                shown += pending.StateId;
            }

            if (shown == m_stageStatesShown)
            {
                return;
            }

            m_stageStatesShown = shown;

            if (m_stageStates != nullptr)
            {
                // A button with the focus keeps it, as a stage pad does.
                std::optional<size_t> focused{};
                auto const children = m_stageStates.Children();
                auto const root = m_stageStates.XamlRoot();
                auto const focus = root != nullptr ? input::FocusManager::GetFocusedElement(root) : nullptr;

                if (focus != nullptr && children.Size() > 0)
                {
                    auto const list = children.GetAt(0).try_as<controls::StackPanel>();

                    for (uint32_t i = 0; list != nullptr && i < list.Children().Size(); ++i)
                    {
                        if (list.Children().GetAt(i) == focus)
                        {
                            focused = i;
                        }
                    }
                }

                children.Clear();
                auto const list = MakeStatesPanel(true);
                children.Append(list);

                if (focused.has_value() && *focused < list.Children().Size())
                {
                    if (auto const control = list.Children().GetAt(static_cast<uint32_t>(*focused)).try_as<controls::Control>())
                    {
                        control.Focus(xaml::FocusState::Programmatic);
                    }
                }
            }

            if (m_statesFlyout != nullptr && m_statesFlyout.IsOpen())
            {
                m_statesFlyout.Content(MakeStatesPanel(false));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the performance states.")
    }

    // ---------------------------------------------------------------- saving and editing them

    _Use_decl_annotations_
    void MainWindow::PromptToSaveState(xaml::XamlRoot const& root) noexcept
    {
        try
        {
            if (m_doc.States.size() >= seq::MaximumPerformanceStates)
            {
                ShowMessage(res::GetString(L"StatesFull"));
                return;
            }

            auto const suggested = res::FormatString(L"StateDefaultNameFormat", m_doc.States.size() + 1);

            ShowTextPromptInRoot(root, res::GetString(L"SaveStateTitle"), suggested, [weak = get_weak()](std::wstring const& text)
            {
                if (auto strong = weak.get())
                {
                    strong->SaveState(text);
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save a performance state.")
    }

    _Use_decl_annotations_
    void MainWindow::SaveState(std::wstring const& name) noexcept
    {
        try
        {
            if (m_doc.States.size() >= seq::MaximumPerformanceStates)
            {
                ShowMessage(res::GetString(L"StatesFull"));
                return;
            }

            auto const amount = m_engine != nullptr ? m_engine->TransposeAmount() : 0;
            auto states = m_doc.States;
            states.push_back(seq::CapturePerformanceState(m_doc, amount, seq::NewId(L"st"), name.substr(0, seq::MaximumPerformanceStateName)));

            seq::ChangeList changes{};
            changes.push_back(seq::MakePerformanceStatesChange(m_doc.States, states));
            m_doc.States = std::move(states);
            Commit(std::wstring{ res::GetString(L"UndoSaveState") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save a performance state.")
    }

    _Use_decl_annotations_
    void MainWindow::UpdateStateToNow(std::wstring const& id) noexcept
    {
        try
        {
            auto states = m_doc.States;
            auto const found = std::find_if(states.begin(), states.end(), [&id](seq::PerformanceState const& state) { return state.Id == id; });

            if (found == states.end())
            {
                return;
            }

            auto const amount = m_engine != nullptr ? m_engine->TransposeAmount() : 0;
            auto updated = seq::CapturePerformanceState(m_doc, amount, found->Id, found->Name);
            updated.Unknown = found->Unknown;
            *found = std::move(updated);

            auto const name = StateDisplayName(*found);

            seq::ChangeList changes{};
            changes.push_back(seq::MakePerformanceStatesChange(m_doc.States, states));
            m_doc.States = std::move(states);
            Commit(std::wstring{ res::FormatString(L"UndoUpdateStateFormat", name) }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update a performance state.")
    }

    _Use_decl_annotations_
    void MainWindow::RenameState(std::wstring const& id, xaml::XamlRoot const& root) noexcept
    {
        try
        {
            auto const state = seq::FindPerformanceState(m_doc, id);

            if (state == nullptr)
            {
                ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::ObjectGone)));
                return;
            }

            auto const initial = winrt::hstring{ StateDisplayName(*state) };
            ShowTextPromptInRoot(root, res::GetString(L"RenameStateTitle"), initial, [weak = get_weak(), id, before = state->Name](std::wstring const& text)
            {
                auto strong = weak.get();

                if (!strong)
                {
                    return;
                }

                auto states = strong->m_doc.States;
                auto const found = std::find_if(states.begin(), states.end(), [&id](seq::PerformanceState const& candidate) { return candidate.Id == id; });

                if (found == states.end())
                {
                    strong->ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::ObjectGone)));
                    return;
                }
                if (found->Name == text) { return; }
                if (found->Name != before)
                {
                    strong->ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::VersionChanged)));
                    return;
                }

                found->Name = text.substr(0, seq::MaximumPerformanceStateName);

                seq::ChangeList changes{};
                changes.push_back(seq::MakePerformanceStatesChange(strong->m_doc.States, states));
                strong->m_doc.States = std::move(states);
                strong->Commit(std::wstring{ res::GetString(L"UndoRenameState") }, std::move(changes));
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to rename a performance state.")
    }

    _Use_decl_annotations_
    void MainWindow::DeleteState(std::wstring const& id) noexcept
    {
        try
        {
            auto const state = seq::FindPerformanceState(m_doc, id);

            if (state == nullptr)
            {
                return;
            }

            auto const name = StateDisplayName(*state);
            auto states = m_doc.States;
            std::erase_if(states, [&id](seq::PerformanceState const& candidate) { return candidate.Id == id; });

            // Scenes that recalled it recall nothing now, in the same step.
            auto scenes = m_doc.Scenes;
            auto scenesChanged = false;

            for (auto& scene : scenes)
            {
                if (scene.State == id)
                {
                    scene.State.clear();
                    scenesChanged = true;
                }
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakePerformanceStatesChange(m_doc.States, states));

            if (scenesChanged)
            {
                changes.push_back(seq::MakeScenesChange(m_doc.Scenes, scenes));
                m_doc.Scenes = std::move(scenes);
            }

            m_doc.States = std::move(states);
            std::erase_if(m_stateRecalls, [&id](seq::PendingStateRecall const& pending) { return pending.StateId == id; });

            if (m_stateRecalledLast == id)
            {
                m_stateRecalledLast.clear();
            }

            Commit(std::wstring{ res::FormatString(L"UndoDeleteStateFormat", name) }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete a performance state.")
    }

    // ---------------------------------------------------------------- a scene's state

    _Use_decl_annotations_
    controls::MenuFlyoutSubItem MainWindow::MakeSceneStateMenu(size_t scene)
    {
        controls::MenuFlyoutSubItem menu{};
        menu.Text(res::GetString(L"MenuSceneState"));

        auto const current = scene < m_doc.Scenes.size() ? m_doc.Scenes[scene].State : std::wstring{};
        auto weak = get_weak();

        if (m_doc.States.empty())
        {
            controls::MenuFlyoutItem none{};
            none.Text(res::GetString(L"MenuSceneStateNoStates"));
            none.IsEnabled(false);
            menu.Items().Append(none);
            return menu;
        }

        auto const add = [&](std::wstring const& id, winrt::hstring const& text)
        {
            controls::RadioMenuFlyoutItem item{};
            item.Text(text);
            item.GroupName(L"SceneState");
            item.IsChecked(id == current);
            item.Click([weak, scene, id](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->SetSceneState(scene, id);
                }
            });
            menu.Items().Append(item);
        };

        add(std::wstring{}, res::GetString(L"MenuSceneStateNone"));

        for (auto const& state : m_doc.States)
        {
            add(state.Id, winrt::hstring{ StateDisplayName(state) });
        }

        return menu;
    }

    _Use_decl_annotations_
    void MainWindow::SetSceneState(size_t scene, std::wstring const& id) noexcept
    {
        try
        {
            if (scene >= m_doc.Scenes.size() || m_doc.Scenes[scene].State == id || (!id.empty() && seq::FindPerformanceState(m_doc, id) == nullptr))
            {
                return;
            }

            auto scenes = m_doc.Scenes;
            scenes[scene].State = id;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeScenesChange(m_doc.Scenes, scenes));
            m_doc.Scenes = std::move(scenes);
            Commit(std::wstring{ res::GetString(L"UndoSceneState") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set a scene's state.")
    }

    // ---------------------------------------------------------------- recalling one

    _Use_decl_annotations_
    void MainWindow::RecallStateByNumber(size_t index) noexcept
    {
        if (index < m_doc.States.size())
        {
            RecallState(m_doc.States[index].Id, false);
        }
    }

    _Use_decl_annotations_
    void MainWindow::RecallState(std::wstring const& id, bool now) noexcept
    {
        try
        {
            auto const state = seq::FindPerformanceState(m_doc, id);

            if (state == nullptr)
            {
                return;
            }

            auto const playing = m_engine != nullptr && m_engine->IsPlaying();

            if (!playing || now || !seq::AppSettings::Current().RecallStatesAtNextBar())
            {
                ApplyState(id);
                return;
            }

            // The newest pick wins over one still waiting for its bar.
            std::erase_if(m_stateRecalls, [](seq::PendingStateRecall const& pending) { return !pending.ForThen; });

            if (m_stateRecalls.size() >= MaximumWaitingRecalls)
            {
                m_stateRecalls.erase(m_stateRecalls.begin());
            }

            m_stateRecalls.push_back(seq::PendingStateRecall{ id, m_engine->NextUnplayedBar(), false });
            ShowMessage(res::FormatString(L"StateWaitingFormat", StateDisplayName(*state)));
            UpdateStateViews();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to recall a performance state.")
    }

    _Use_decl_annotations_
    void MainWindow::ApplyState(std::wstring const& id) noexcept
    {
        try
        {
            auto const found = seq::FindPerformanceState(m_doc, id);

            if (found == nullptr)
            {
                return;
            }

            // A copy: the edits below can move the states around.
            auto const state = *found;
            auto const name = StateDisplayName(state);

            std::vector<seq::StateSend> sends{};
            auto tracks = m_doc.Tracks;

            if (seq::ApplyPerformanceStateTracks(tracks, state, sends))
            {
                EditTracks(std::wstring{ res::FormatString(L"UndoRecallStateFormat", name) }, [&tracks](seq::Sequence& doc)
                {
                    doc.Tracks = std::move(tracks);
                });
            }

            // Heard straight away, at the device's own pace, as a move of the control would be.
            for (auto const& send : sends)
            {
                if (auto const track = seq::FindTrack(m_doc, send.TrackId); track != nullptr && !track->IsFolder)
                {
                    SendMixerValue(*track, send.Controller, send.Value);
                }
            }

            // The live values, as their own controls set them.
            SetLiveTransposeOn(state.LiveTranspose);

            if (m_engine != nullptr && m_engine->TransposeAmount() != state.TransposeAmount)
            {
                m_engine->SetTransposeAmount(0, state.TransposeAmount, true);
                UpdateLiveTransposeButton();
            }

            SetIntensity(state.Intensity);

            if (m_doc.Variation != state.Variation)
            {
                SetVariation(state.Variation);
                CatchUpVariation();
            }

            m_stateRecalledLast = id;

            // Record performance marks it ("State: Chorus lift").
            if (m_engine != nullptr)
            {
                m_engine->MarkPerformanceState(name);
            }

            ShowMessage(res::FormatString(L"StateRecalledFormat", name));
            RefreshMixer();
            UpdateStateViews();
            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to recall a performance state.")
    }

    void MainWindow::WatchStateRecalls() noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            auto const playing = m_engine->IsPlaying();

            // What the render has done, not what's heard yet: recalls are planned ahead of time.
            auto const step = m_sceneStates.Watch(m_doc, m_engine->RenderedSceneThenState());
            auto changed = false;

            if (step.CancelThen)
            {
                changed = std::erase_if(m_stateRecalls, [](seq::PendingStateRecall const& pending) { return pending.ForThen; }) > 0;
            }

            for (auto const& recall : step.Recalls)
            {
                if (!recall.AtUnwrapped.has_value() || !playing)
                {
                    ApplyState(recall.StateId);
                    continue;
                }

                if (m_stateRecalls.size() >= MaximumWaitingRecalls)
                {
                    m_stateRecalls.erase(m_stateRecalls.begin());
                }

                m_stateRecalls.push_back(seq::PendingStateRecall{ recall.StateId, *recall.AtUnwrapped, recall.ForThen });
                changed = true;
            }

            if (m_stateRecalls.empty())
            {
                if (changed)
                {
                    UpdateStateViews();
                }

                return;
            }

            std::vector<seq::PendingStateRecall> due{};

            if (!playing)
            {
                // Stopped: what was picked happens now, and a Then that won't come is dropped.
                for (auto& pending : m_stateRecalls)
                {
                    if (!pending.ForThen)
                    {
                        due.push_back(std::move(pending));
                    }
                }

                m_stateRecalls.clear();
            }
            else
            {
                auto const position = m_engine->UnwrappedPositionTick();
                auto const lead = m_engine->StateRecallLead();

                for (auto it = m_stateRecalls.begin(); it != m_stateRecalls.end();)
                {
                    if (seq::StateRecallDue(*it, position, lead))
                    {
                        due.push_back(std::move(*it));
                        it = m_stateRecalls.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }

                std::stable_sort(due.begin(), due.end(), [](seq::PendingStateRecall const& a, seq::PendingStateRecall const& b) { return a.AtUnwrapped < b.AtUnwrapped; });
            }

            for (auto const& pending : due)
            {
                ApplyState(pending.StateId);
            }

            if (changed || !due.empty())
            {
                UpdateStateViews();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to recall a scene's performance state.")
    }

    void MainWindow::ForgetStateRecalls() noexcept
    {
        m_stateRecalls.clear();
        m_sceneStates.Reset();
        m_stateRecalledLast.clear();
    }
}
