// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The transpose source (design section 67): Set transpose source…, its Learn buttons and Try it
// line, and the keys from that keyboard on their way to the engine. TransposeSource.h has the
// rules for which keys are taken; the engine moves the music (PlaybackEngine's
// SetTransposeAmount).

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogParts.h"
#include "MiddleC.h"
#include "StringResources.h"
#include "TransposeSource.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace dialogparts;

    namespace
    {
        // Learn stops by itself if no key comes.
        constexpr auto TransposeLearnTime = std::chrono::seconds{ 30 };

        // Enough for any studio. Learn with no device chosen listens to all of them.
        constexpr size_t MaximumLearnSources = 64;

        constexpr double TransposeDialogWidth = 520.0;

        // A note's name, with middle C in the octave the Middle C setting gives it.
        std::wstring KeyName(uint8_t const key)
        {
            auto const number = static_cast<uint8_t>(std::min<int32_t>(key, 127));
            return seq::PlainNoteName(static_cast<uint8_t>(number % 12)) + std::to_wstring(midiapp::middlec::NoteOctave(number));
        }

        void FillKeyCombo(controls::ComboBox const& combo, uint8_t const selected)
        {
            auto const items = winrt::single_threaded_observable_vector<foundation::IInspectable>();

            for (int32_t key = 0; key < 128; ++key)
            {
                items.Append(midiapp::MakeChoice(winrt::hstring{ std::format(L"{} ({})", KeyName(static_cast<uint8_t>(key)), key) }, key));
            }

            combo.ItemsSource(items);
            combo.SelectedIndex(std::min<int32_t>(selected, 127));
        }

        void FillTransposeChannelCombo(controls::ComboBox const& combo, int32_t const selected)
        {
            auto const items = winrt::single_threaded_observable_vector<foundation::IInspectable>();
            items.Append(midiapp::MakeChoice(res::GetString(L"AnyChannel"), -1));

            for (int32_t channel = 0; channel < 16; ++channel)
            {
                items.Append(midiapp::MakeChoice(res::FormatString(L"ChannelChoiceFormat", channel + 1), channel));
            }

            combo.ItemsSource(items);
            combo.SelectedIndex(selected >= 0 && selected < 16 ? selected + 1 : 0);
        }

        int32_t ChosenValue(controls::ComboBox const& combo, int32_t const fallback)
        {
            return combo == nullptr ? fallback : midiapp::SelectedChoiceValue(combo, fallback);
        }

        // Selects the choice with a value, if the list has one.
        void SelectValue(controls::ComboBox const& combo, int32_t const value)
        {
            midiapp::SelectChoiceByValue(combo, value);
        }

        // What a key would do: "F3: up 5", "C3: no transpose", or "C5: plays as usual" outside
        // the keys that set the transpose. By scale steps, "E3: up 2 steps in C major", counted
        // in the scale at the playhead.
        std::wstring TriedText(seq::TransposeSourceSettings const& settings, uint8_t const key, seq::KeyChange const& scale, std::wstring const& scaleName)
        {
            auto const name = KeyName(key);

            if (!seq::IsTransposeKey(settings, key))
            {
                return std::wstring{ res::FormatString(L"TransposeTriedOutsideFormat", name) };
            }

            // Chords from the keyboard (design section 69): every key takes part in the chord.
            if (settings.KeysDo == seq::TransposeKeysDo::Chords)
            {
                return std::wstring{ res::FormatString(L"TransposeTriedChordFormat", name) };
            }

            auto const amount = seq::TransposeAmountForKey(key, settings.Playing.NoTransposeKey);

            if (settings.Playing.Mode == seq::TransposeMode::ScaleSteps)
            {
                auto const steps = seq::TransposeStepsForAmount(scale, settings.Playing.NoTransposeKey, amount);

                if (steps == 0)
                {
                    return std::wstring{ res::FormatString(L"TransposeTriedNoneFormat", name) };
                }

                auto const count = std::abs(steps);
                auto const counted = std::wstring{ res::FormatString(count == 1 ? L"LiveTransposeOneStepFormat" : L"LiveTransposeStepsFormat", std::to_wstring(count)) };
                return std::wstring{ res::FormatString(steps > 0 ? L"TransposeTriedUpStepsFormat" : L"TransposeTriedDownStepsFormat", name, counted, scaleName) };
            }

            if (amount == 0)
            {
                return std::wstring{ res::FormatString(L"TransposeTriedNoneFormat", name) };
            }

            return std::wstring{ res::FormatString(amount > 0 ? L"TransposeTriedUpFormat" : L"TransposeTriedDownFormat", name, std::abs(amount)) };
        }

        bool IdsMatch(std::wstring const& a, std::wstring const& b)
        {
            if (a == b)
            {
                return true;
            }

            try
            {
                return midiapp::EndpointIdsMatch(winrt::hstring{ a }, winrt::hstring{ b });
            }
            catch (...)
            {
                return false;
            }
        }

        // The controls of Set transpose source…, held by the dialog's coroutine. Handlers hold it
        // weakly, so the controls don't keep themselves alive.
        struct TransposeDialogState
        {
            seq::EndpointRef Saved{};
            bool DeviceChanged{ false };
            bool Filling{ false };

            controls::ComboBox Device{ nullptr };
            controls::ComboBox Group{ nullptr };
            controls::ComboBox Channel{ nullptr };
            controls::RadioButtons KeysDo{ nullptr };
            controls::ComboBox NoTranspose{ nullptr };
            controls::RadioButtons MoveBy{ nullptr };
            controls::CheckBox OnlyKeys{ nullptr };
            controls::ComboBox Lowest{ nullptr };
            controls::ComboBox Highest{ nullptr };
            controls::RadioButtons When{ nullptr };
            controls::RadioButtons Hold{ nullptr };

            controls::Button LearnDevice{ nullptr };
            controls::Button LearnRoot{ nullptr };
            controls::Button LearnLowest{ nullptr };
            controls::Button LearnHighest{ nullptr };

            // The Learn button listening now, if any.
            controls::Button Learning{ nullptr };

            controls::TextBlock Listening{ nullptr };
            controls::TextBlock RecordOff{ nullptr };
            controls::TextBlock Shared{ nullptr };
            controls::TextBlock Tried{ nullptr };
        };

        seq::TransposeSourceSettings WorkingSettings(TransposeDialogState const& state)
        {
            seq::TransposeSourceSettings settings{};
            settings.Endpoint = ChosenEndpoint(state.Device, state.Saved, state.DeviceChanged);
            settings.Group = static_cast<int8_t>(std::clamp(ChosenValue(state.Group, -1), -1, 15));
            settings.Channel = static_cast<int8_t>(std::clamp(ChosenValue(state.Channel, -1), -1, 15));
            settings.Playing.NoTransposeKey = static_cast<uint8_t>(std::clamp(ChosenValue(state.NoTranspose, 60), 0, 127));
            settings.OnlyKeysInRange = IsChecked(state.OnlyKeys);
            settings.LowestKey = static_cast<uint8_t>(std::clamp(ChosenValue(state.Lowest, 36), 0, 127));
            settings.HighestKey = static_cast<uint8_t>(std::clamp(ChosenValue(state.Highest, 47), 0, 127));
            settings.Playing.TakesEffect = static_cast<seq::TransposeTakesEffect>(std::clamp(state.When.SelectedIndex(), 0, 2));
            settings.Playing.WhileHeld = state.Hold.SelectedIndex() == 1;
            settings.KeysDo = state.KeysDo != nullptr && state.KeysDo.SelectedIndex() == 1 ? seq::TransposeKeysDo::Chords : seq::TransposeKeysDo::Transpose;
            settings.Playing.Mode = state.MoveBy != nullptr && state.MoveBy.SelectedIndex() == 1 ? seq::TransposeMode::ScaleSteps : seq::TransposeMode::Semitones;
            return settings;
        }

        controls::Button LearnButton(wchar_t const* nameKey)
        {
            controls::Button button{};
            button.Content(winrt::box_value(res::GetString(L"TransposeLearn")));
            button.VerticalAlignment(xaml::VerticalAlignment::Bottom);
            button.MinWidth(72);
            automation::AutomationProperties::SetName(button, res::GetString(nameKey));
            controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(nameKey)));
            return button;
        }

        // A list with a Learn button after it.
        controls::Grid WithLearn(controls::ComboBox const& combo, controls::Button const& learn)
        {
            controls::Grid row{};
            row.ColumnSpacing(8);

            for (auto const width : { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 1, xaml::GridUnitType::Auto } })
            {
                controls::ColumnDefinition column{};
                column.Width(width);
                row.ColumnDefinitions().Append(column);
            }

            combo.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            PlaceIn(row, combo, 0);
            PlaceIn(row, learn, 1);
            return row;
        }

        controls::ComboBox HeaderedCombo(wchar_t const* headerKey, xaml::DataTemplate const& itemTemplate)
        {
            controls::ComboBox combo{};
            combo.Header(winrt::box_value(res::GetString(headerKey)));
            automation::AutomationProperties::SetName(combo, res::GetString(headerKey));
            combo.ItemTemplate(itemTemplate);
            combo.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            return combo;
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnSetTransposeSourceClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            ShowSetTransposeSource(false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show Set transpose source.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowSetTransposeSource(bool backToStudio)
    {
        try
        {
            auto const root = Content() != nullptr ? Content().XamlRoot() : nullptr;
            auto context = ReadApplicationCommandContext(root);

            // The menu item predates command results. Its choices belong to the PC, not to the
            // song.
            context.Document = seq::NoDocument;
            ShowSetTransposeSource(root, std::move(context), backToStudio, seq::CommandCompletion{});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show Set transpose source.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowSetTransposeSource(xaml::XamlRoot const& root, seq::CommandContext context, bool backToStudio, seq::CommandCompletion complete) noexcept
    {
        // The choices belong to the PC, so a song opened while the dialog is up doesn't make them
        // stale. Only the host the command came from has to still be there.
        auto const show = [](winrt::weak_ref<MainWindow> weak, xaml::XamlRoot root, seq::CommandContext context, bool backToStudio, seq::CommandCompletion complete) -> winrt::fire_and_forget
        {
            try
            {
                auto strong = weak.get();

                if (strong == nullptr || strong->m_closing)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (root == nullptr || root.Content() == nullptr)
                {
                    complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
                    co_return;
                }

                // The window or floating host the command came from has closed since.
                if (!strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                auto& settings = seq::AppSettings::Current();
                auto const saved = settings.TransposeSource();

                auto const secondary = strong->BrushFor(strong->m_palette.Text2);
                auto const warning = strong->ThemeBrush(L"SeqWarnTextBrush");
                auto const endpointTemplate = strong->RootGrid().Resources().Lookup(winrt::box_value(L"EndpointChoiceTemplate")).as<xaml::DataTemplate>();
                auto const namedTemplate = strong->RootGrid().Resources().Lookup(winrt::box_value(L"NamedChoiceTemplate")).as<xaml::DataTemplate>();

                auto const state = std::make_shared<TransposeDialogState>();
                std::weak_ptr<TransposeDialogState> const weakState{ state };
                state->Saved = saved.Endpoint;

                controls::StackPanel panel{};
                panel.Spacing(8);
                panel.Padding(xaml::Thickness{ 0, 0, 16, 0 });

                panel.Children().Append(Note(res::GetString(L"TransposeSourceIntro"), secondary));

                // ---- the keyboard ----

                panel.Children().Append(Heading(res::GetString(L"TransposeSourceKeyboardHeading")));

                state->Device = HeaderedCombo(L"TransposeSourceDeviceHeader", endpointTemplate);
                state->LearnDevice = LearnButton(L"TransposeLearnDeviceName");
                panel.Children().Append(WithLearn(state->Device, state->LearnDevice));

                state->Listening = Note(L"", secondary);
                state->Listening.Visibility(xaml::Visibility::Collapsed);
                automation::AutomationProperties::SetLiveSetting(state->Listening, automation::Peers::AutomationLiveSetting::Polite);
                panel.Children().Append(state->Listening);

                {
                    controls::Grid row{};
                    row.ColumnSpacing(8);

                    for (int32_t i = 0; i < 2; ++i)
                    {
                        controls::ColumnDefinition column{};
                        column.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
                        row.ColumnDefinitions().Append(column);
                    }

                    state->Group = HeaderedCombo(L"TransposeSourceGroupHeader", namedTemplate);
                    state->Channel = HeaderedCombo(L"TransposeSourceChannelHeader", namedTemplate);
                    PlaceIn(row, state->Group, 0);
                    PlaceIn(row, state->Channel, 1);
                    panel.Children().Append(row);
                }

                state->RecordOff = Note(res::GetString(L"TransposeSourceRecordFromOff"), warning);
                state->RecordOff.Visibility(xaml::Visibility::Collapsed);
                panel.Children().Append(state->RecordOff);

                // ---- the keys ----

                panel.Children().Append(Heading(res::GetString(L"TransposeSourceKeysHeading")));

                // What the keys do: move the music, or make chords (design section 69).
                state->KeysDo = controls::RadioButtons{};
                state->KeysDo.Header(winrt::box_value(res::GetString(L"TransposeSourceKeysDoHeader")));
                automation::AutomationProperties::SetName(state->KeysDo, res::GetString(L"TransposeSourceKeysDoHeader"));
                midiapp::AppendChoice(state->KeysDo.Items(), res::GetString(L"TransposeSourceKeysTranspose"));
                midiapp::AppendChoice(state->KeysDo.Items(), res::GetString(L"TransposeSourceKeysChords"));
                state->KeysDo.SelectedIndex(saved.KeysDo == seq::TransposeKeysDo::Chords ? 1 : 0);
                controls::ToolTipService::SetToolTip(state->KeysDo, winrt::box_value(res::GetString(L"TransposeSourceKeysChordsHelp")));
                panel.Children().Append(state->KeysDo);
                panel.Children().Append(Note(res::GetString(L"TransposeSourceKeysChordsHelp"), secondary));

                state->NoTranspose = HeaderedCombo(L"TransposeSourceNoTransposeHeader", namedTemplate);
                state->LearnRoot = LearnButton(L"TransposeLearnRootName");
                panel.Children().Append(WithLearn(state->NoTranspose, state->LearnRoot));

                // Semitones, or steps of the song's scale (design section 70).
                state->MoveBy = controls::RadioButtons{};
                state->MoveBy.Header(winrt::box_value(res::GetString(L"MenuTransposeMoveBy")));
                automation::AutomationProperties::SetName(state->MoveBy, res::GetString(L"MenuTransposeMoveBy"));
                midiapp::AppendChoice(state->MoveBy.Items(), res::GetString(L"MenuTransposeBySemitones"));
                midiapp::AppendChoice(state->MoveBy.Items(), res::GetString(L"MenuTransposeByScaleSteps"));
                state->MoveBy.SelectedIndex(saved.Playing.Mode == seq::TransposeMode::ScaleSteps ? 1 : 0);
                controls::ToolTipService::SetToolTip(state->MoveBy, winrt::box_value(res::GetString(L"TransposeSourceMoveByHelp")));
                panel.Children().Append(state->MoveBy);
                panel.Children().Append(Note(res::GetString(L"TransposeSourceMoveByHelp"), secondary));

                state->OnlyKeys = controls::CheckBox{};
                state->OnlyKeys.Content(winrt::box_value(res::GetString(L"TransposeSourceOnlyKeys")));
                state->OnlyKeys.IsChecked(saved.OnlyKeysInRange);
                controls::ToolTipService::SetToolTip(state->OnlyKeys, winrt::box_value(res::GetString(L"TransposeSourceOnlyKeysHelp")));
                panel.Children().Append(state->OnlyKeys);

                {
                    controls::Grid row{};
                    row.ColumnSpacing(12);

                    for (int32_t i = 0; i < 2; ++i)
                    {
                        controls::ColumnDefinition column{};
                        column.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
                        row.ColumnDefinitions().Append(column);
                    }

                    state->Lowest = HeaderedCombo(L"TransposeSourceLowestHeader", namedTemplate);
                    state->LearnLowest = LearnButton(L"TransposeLearnLowestName");
                    state->Highest = HeaderedCombo(L"TransposeSourceHighestHeader", namedTemplate);
                    state->LearnHighest = LearnButton(L"TransposeLearnHighestName");
                    PlaceIn(row, WithLearn(state->Lowest, state->LearnLowest), 0);
                    PlaceIn(row, WithLearn(state->Highest, state->LearnHighest), 1);
                    panel.Children().Append(row);
                }

                state->Shared = Note(L"", secondary);
                state->Shared.Visibility(xaml::Visibility::Collapsed);
                panel.Children().Append(state->Shared);

                // ---- how it plays ----

                panel.Children().Append(Heading(res::GetString(L"TransposeSourcePlayingHeading")));

                state->When = controls::RadioButtons{};
                state->When.Header(winrt::box_value(res::GetString(L"MenuTransposeTakesEffect")));
                automation::AutomationProperties::SetName(state->When, res::GetString(L"MenuTransposeTakesEffect"));

                for (auto const key : { L"MenuTransposeRightAway", L"MenuTransposeNextBeat", L"MenuTransposeNextBar" })
                {
                    midiapp::AppendChoice(state->When.Items(), res::GetString(key));
                }

                state->When.SelectedIndex(static_cast<int32_t>(saved.Playing.TakesEffect));
                panel.Children().Append(state->When);
                panel.Children().Append(Note(res::GetString(L"TransposeSourceLookAheadHelp"), secondary));

                state->Hold = controls::RadioButtons{};
                state->Hold.Header(winrt::box_value(res::GetString(L"TransposeSourceHoldHeader")));
                automation::AutomationProperties::SetName(state->Hold, res::GetString(L"TransposeSourceHoldHeader"));
                midiapp::AppendChoice(state->Hold.Items(), res::GetString(L"TransposeSourceStays"));
                midiapp::AppendChoice(state->Hold.Items(), res::GetString(L"TransposeSourceWhileHeld"));
                state->Hold.SelectedIndex(saved.Playing.WhileHeld ? 1 : 0);
                panel.Children().Append(state->Hold);

                // ---- try it ----

                panel.Children().Append(Heading(res::GetString(L"TransposeSourceTryHeading")));
                state->Tried = Note(res::GetString(L"TransposeTryPrompt"), secondary);
                state->Tried.FontSize(14);
                automation::AutomationProperties::SetLiveSetting(state->Tried, automation::Peers::AutomationLiveSetting::Polite);
                panel.Children().Append(state->Tried);

                // ---- filling the lists ----

                // The device list is Studio setup's, with No source first.
                auto const fillDevices = [weak, weakState](seq::EndpointRef const& selected)
                {
                    auto const window = weak.get();
                    auto const current = weakState.lock();

                    if (!window || !current)
                    {
                        return;
                    }

                    current->Filling = true;
                    window->FillEndpointCombo(current->Device, true, selected);

                    if (auto const items = current->Device.ItemsSource().try_as<collections::IVector<foundation::IInspectable>>(); items != nullptr && items.Size() > 0)
                    {
                        auto const index = current->Device.SelectedIndex();
                        items.SetAt(0, midiapp::MakeChoice(res::GetString(L"TransposeNoSource"), seq::NoEndpointChoice));
                        current->Device.SelectedIndex(index);
                    }

                    current->Filling = false;
                };

                auto const fillGroups = [weak, weakState](int32_t const group)
                {
                    auto const window = weak.get();
                    auto const current = weakState.lock();

                    if (!window || !current)
                    {
                        return;
                    }

                    current->Filling = true;
                    window->FillGroupCombo(current->Group, true, WorkingSettings(*current).Endpoint, group, true);
                    current->Filling = false;
                };

                fillDevices(saved.Endpoint);
                fillGroups(saved.Group);
                FillTransposeChannelCombo(state->Channel, saved.Channel);
                FillKeyCombo(state->NoTranspose, saved.Playing.NoTransposeKey);
                FillKeyCombo(state->Lowest, saved.LowestKey);
                FillKeyCombo(state->Highest, saved.HighestKey);

                // ---- keeping it all in step ----

                // What a key played on the keyboard now would do.
                auto const tried = [weak, weakState](uint8_t const key)
                {
                    auto const window = weak.get();

                    if (auto const current = weakState.lock(); window && current && current->Tried != nullptr)
                    {
                        // By scale steps, counted in the scale at the playhead.
                        auto const tick = window->m_engine != nullptr && window->m_engine->IsPlaying() ? window->m_engine->PositionTick() : window->m_position;
                        auto const scale = seq::TransposeScaleAt(window->m_doc, tick);
                        current->Tried.Text(winrt::hstring{ TriedText(WorkingSettings(*current), key, scale, std::wstring{ window->KeyDisplayName(scale) }) });
                    }
                };

                auto const refresh = [weak, weakState, tried]()
                {
                    auto const window = weak.get();
                    auto const current = weakState.lock();

                    if (!window || !current || current->Filling)
                    {
                        return;
                    }

                    auto const working = WorkingSettings(*current);
                    auto const on = working.IsOn();
                    auto const range = on && working.OnlyKeysInRange;

                    // What No source means, where the list's item used to say it (design section 81).
                    controls::ToolTipService::SetToolTip(current->Device, working.Endpoint.IsEmpty() ? winrt::box_value(res::GetString(L"TransposeNoSourceHelp")) : nullptr);

                    current->Group.IsEnabled(on);
                    current->Channel.IsEnabled(on);
                    // Chords need no no-transpose key.
                    auto const transposes = on && working.KeysDo == seq::TransposeKeysDo::Transpose;
                    current->KeysDo.IsEnabled(on);
                    current->NoTranspose.IsEnabled(transposes);
                    current->MoveBy.IsEnabled(transposes);
                    current->LearnRoot.IsEnabled(transposes);
                    current->OnlyKeys.IsEnabled(on);
                    current->Lowest.IsEnabled(range);
                    current->LearnLowest.IsEnabled(range);
                    current->Highest.IsEnabled(range);
                    current->LearnHighest.IsEnabled(range);
                    current->When.IsEnabled(on);
                    current->Hold.IsEnabled(on);

                    // Record from off in Studio setup: the keyboard isn't even opened.
                    auto recordOff{ false };

                    if (on)
                    {
                        auto const off = window->GroupsTurnedOff(working.Endpoint, false);
                        auto const groups = working.Group >= 0 ? static_cast<uint16_t>(1u << (working.Group & 0x0F)) : window->AnySourceGroups(working.Endpoint);
                        recordOff = groups != 0 && (off & groups) == groups;
                    }

                    current->RecordOff.Visibility(recordOff ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                    // An armed track playing from the same keyboard doesn't hear the keys taken.
                    std::wstring shared{};

                    if (on)
                    {
                        auto const wanted = window->EndpointKeyOf(working.Endpoint);

                        seq::ForEachTrack(window->m_doc, [&](seq::Track const& track, size_t)
                        {
                            if (track.IsFolder || !window->m_armed.contains(track.Id) || track.Source.Endpoint.IsEmpty() ||
                                window->EndpointKeyOf(track.Source.Endpoint) != wanted || !seq::TransposeSourceShares(working, track.Source.Group, track.Source.Channels))
                            {
                                return true;
                            }

                            shared = range ?
                                std::wstring{ res::FormatString(L"TransposeSharedRangeFormat", KeyName(std::min(working.LowestKey, working.HighestKey)), KeyName(std::max(working.LowestKey, working.HighestKey)), track.Name) } :
                                std::wstring{ res::FormatString(L"TransposeSharedAllFormat", track.Name) };
                            return false;
                        });
                    }

                    current->Shared.Text(winrt::hstring{ shared });
                    current->Shared.Visibility(shared.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

                    if (!on)
                    {
                        current->Tried.Text(res::GetString(L"TransposeTryNoSource"));
                    }

                    window->TryTransposeSource(working, tried);
                };

                // ---- Learn ----

                auto const endLearn = [weakState]()
                {
                    if (auto const current = weakState.lock())
                    {
                        if (current->Learning != nullptr)
                        {
                            current->Learning.Content(winrt::box_value(res::GetString(L"TransposeLearn")));
                            current->Learning = nullptr;
                        }

                        current->Listening.Visibility(xaml::Visibility::Collapsed);
                    }
                };

                // Starts listening for the button, or stops when it's already listening. A key
                // fills in what the button is for.
                auto const learn = [weak, weakState, endLearn](controls::Button const& button, wchar_t const* prompt, std::function<void(std::wstring const&, seq::HeardNote const&)> heard)
                {
                    auto const window = weak.get();
                    auto const current = weakState.lock();

                    if (!window || !current)
                    {
                        return;
                    }

                    auto const same = current->Learning == button;
                    window->StopTransposeLearn();

                    if (same)
                    {
                        return;
                    }

                    // Learning the keyboard listens to every device; a key, to the one chosen.
                    std::wstring id{};
                    int8_t group{ -1 };
                    int8_t channel{ -1 };

                    if (button != current->LearnDevice)
                    {
                        auto const working = WorkingSettings(*current);
                        id = working.IsOn() ? window->m_directory->ResolveId(working.Endpoint) : std::wstring{};
                        group = id.empty() ? int8_t{ -1 } : working.Group;
                        channel = id.empty() ? int8_t{ -1 } : working.Channel;
                    }

                    current->Learning = button;
                    button.Content(winrt::box_value(res::GetString(L"TransposeLearnStop")));
                    current->Listening.Text(res::GetString(prompt));
                    current->Listening.Visibility(xaml::Visibility::Visible);

                    window->StartTransposeLearn(id, group, channel, std::move(heard), endLearn);
                };

                state->LearnDevice.Click([learn, weak, weakState, fillDevices, fillGroups, refresh](auto&&, auto&&)
                {
                    auto const current = weakState.lock();

                    if (!current)
                    {
                        return;
                    }

                    learn(current->LearnDevice, L"TransposeLearnDevicePrompt", [weak, weakState, fillDevices, fillGroups, refresh](std::wstring const& endpointId, seq::HeardNote const& note)
                    {
                        auto const window = weak.get();
                        auto const now = weakState.lock();

                        if (!window || !now)
                        {
                            return;
                        }

                        seq::EndpointRef endpoint{ std::wstring{}, endpointId };

                        if (auto const summary = window->m_directory->Resolve(endpoint); summary.has_value())
                        {
                            endpoint.Name = summary->Live.Name;
                        }

                        now->DeviceChanged = true;
                        fillDevices(endpoint);
                        fillGroups(note.Group);

                        now->Filling = true;
                        SelectValue(now->Channel, note.Channel);
                        now->Filling = false;

                        refresh();
                    });
                });

                // A key Learn puts the key into its list.
                auto const learnKey = [learn, weakState, refresh](controls::Button const& button, wchar_t const* prompt, int32_t const which)
                {
                    learn(button, prompt, [weakState, refresh, which](std::wstring const&, seq::HeardNote const& note)
                    {
                        if (auto const now = weakState.lock())
                        {
                            auto const combo = which == 0 ? now->NoTranspose : which == 1 ? now->Lowest : now->Highest;
                            now->Filling = true;
                            SelectValue(combo, note.Number);
                            now->Filling = false;
                            refresh();
                        }
                    });
                };

                state->LearnRoot.Click([learnKey, weakState](auto&&, auto&&)
                {
                    if (auto const current = weakState.lock())
                    {
                        learnKey(current->LearnRoot, L"TransposeLearnRootPrompt", 0);
                    }
                });

                state->LearnLowest.Click([learnKey, weakState](auto&&, auto&&)
                {
                    if (auto const current = weakState.lock())
                    {
                        learnKey(current->LearnLowest, L"TransposeLearnLowestPrompt", 1);
                    }
                });

                state->LearnHighest.Click([learnKey, weakState](auto&&, auto&&)
                {
                    if (auto const current = weakState.lock())
                    {
                        learnKey(current->LearnHighest, L"TransposeLearnHighestPrompt", 2);
                    }
                });

                // ---- changes ----

                state->Device.SelectionChanged([weakState, fillGroups, refresh](auto&&, auto&&)
                {
                    auto const current = weakState.lock();

                    if (!current || current->Filling)
                    {
                        return;
                    }

                    current->DeviceChanged = true;
                    fillGroups(-1);
                    refresh();
                });

                for (auto const& combo : { state->Group, state->Channel, state->NoTranspose, state->Lowest, state->Highest })
                {
                    combo.SelectionChanged([refresh](auto&&, auto&&) { refresh(); });
                }

                state->OnlyKeys.Checked([refresh](auto&&, auto&&) { refresh(); });
                state->OnlyKeys.Unchecked([refresh](auto&&, auto&&) { refresh(); });
                state->When.SelectionChanged([refresh](auto&&, auto&&) { refresh(); });
                state->Hold.SelectionChanged([refresh](auto&&, auto&&) { refresh(); });
                state->KeysDo.SelectionChanged([refresh](auto&&, auto&&) { refresh(); });
                state->MoveBy.SelectionChanged([refresh](auto&&, auto&&) { refresh(); });

                controls::ScrollViewer scroller{};
                scroller.Content(panel);
                scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
                scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

                controls::ContentDialog dialog{};
                dialog.XamlRoot(root);
                dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(TransposeDialogWidth + 64.0));
                panel.Width(TransposeDialogWidth);
                dialog.Title(winrt::box_value(res::GetString(L"TransposeSourceDialogTitle")));
                dialog.Content(scroller);
                dialog.PrimaryButtonText(res::GetString(L"DialogDone"));
                dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(strong->RootGrid().ActualTheme());

                // Esc while Learn listens stops listening and leaves the dialog open.
                dialog.PreviewKeyDown([weak, weakState](auto&&, input::KeyRoutedEventArgs const& args)
                {
                    auto const window = weak.get();
                    auto const current = weakState.lock();

                    if (window && current && current->Learning != nullptr && args.Key() == winrt::Windows::System::VirtualKey::Escape)
                    {
                        window->StopTransposeLearn();
                        args.Handled(true);
                    }
                });

                // Opens the keyboard so Try it hears it. However the dialog ends, the keyboard goes
                // back to setting the transpose, and Learn stops.
                struct TryingGuard
                {
                    winrt::weak_ref<MainWindow> Window{};

                    void Done() noexcept
                    {
                        if (auto const window = std::exchange(Window, nullptr).get(); window && !window->m_closing)
                        {
                            window->StopTransposeLearn();
                            window->TryTransposeSource(std::nullopt, nullptr);
                        }
                    }

                    ~TryingGuard() { Done(); }
                };

                TryingGuard trying{ weak };
                refresh();

                // A host that closes under the dialog takes the dialog with it, so the command still
                // gets its answer.
                xaml::FrameworkElement::Unloaded_revoker hostUnloaded{};

                if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
                {
                    hostUnloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
                    {
                        try
                        {
                            if (auto const shown = weakDialog.get())
                            {
                                shown.Hide();
                            }
                        }
                        CATCH_LOG()
                    });
                }

                // The window can close while the dialog is up. The dialog doesn't keep it open.
                strong = nullptr;

                auto const result = co_await dialog.ShowAsync();
                hostUnloaded.revoke();

                strong = weak.get();

                if (strong == nullptr || !strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                auto const working = WorkingSettings(*state);
                auto const chosen = result == controls::ContentDialogResult::Primary;

                strong->StopTransposeLearn();

                if (chosen)
                {
                    auto kept = working;

                    // Kept by name too, so the keyboard is found again on another port.
                    if (kept.IsOn() && kept.Endpoint.Name.empty())
                    {
                        if (auto const summary = strong->m_directory->Resolve(kept.Endpoint); summary.has_value())
                        {
                            kept.Endpoint.Name = summary->Live.Name;
                        }
                    }

                    settings.TransposeSource(kept);

                    if (strong->m_engine != nullptr)
                    {
                        strong->m_engine->SetTransposeSettings(kept.Playing);
                    }

                    // Semitones or scale steps changes what the button says.
                    strong->UpdateLiveTransposeButton();

                    // No keyboard means no way back from an amount: go back now.
                    if (!kept.IsOn() && saved.IsOn())
                    {
                        strong->BackToNoTranspose();
                    }

                    // The keys stop making chords: back to the Key and chords row.
                    if (saved.KeysDo == seq::TransposeKeysDo::Chords && (!kept.IsOn() || kept.KeysDo != seq::TransposeKeysDo::Chords))
                    {
                        strong->BackToRowChords();
                    }
                }

                trying.Done();

                complete(chosen ? seq::CommandDone() : seq::CommandCanceled(seq::CanceledReason::Person));

                if (backToStudio)
                {
                    // The answer above is for the transpose source. Studio setup answers for itself
                    // in the same host, so a failure to show it isn't lost.
                    strong->ShowStudioSetup(root, context, seq::CommandCompletion{ [weak](seq::CommandResult result) noexcept
                    {
                        try
                        {
                            if (result.IsDone() || result.Status == seq::CommandStatus::Canceled)
                            {
                                return;
                            }

                            MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"studio.studioSetup", result).c_str());

                            if (auto const window = weak.get(); window != nullptr && !window->m_closing)
                            {
                                window->ShowMessage(res::GetString(result.MessageKey));
                            }
                        }
                        CATCH_LOG()
                    } });
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show Set transpose source.")

            // Every other way out has answered already, so a completion still waiting here means
            // something threw.
            if (complete)
            {
                try
                {
                    auto const window = weak.get();
                    complete(window == nullptr || window->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Showing Set transpose source failed."));
                }
                CATCH_LOG()
            }
        };

        try
        {
            show(get_weak(), root, std::move(context), backToStudio, complete);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting Set transpose source failed."));
            }
            CATCH_LOG()
        }
    }

    seq::TransposeSourceSettings MainWindow::TransposeSourceInUse() const
    {
        return m_transposeTrying.has_value() ? *m_transposeTrying : seq::AppSettings::Current().TransposeSource();
    }

    _Use_decl_annotations_
    void MainWindow::TryTransposeSource(std::optional<seq::TransposeSourceSettings> const& trying, std::function<void(uint8_t)> tried) noexcept
    {
        try
        {
            auto const before = TransposeSourceInUse();
            m_transposeTrying = trying;
            m_transposeTried = std::move(tried);
            auto const after = TransposeSourceInUse();

            // Another device or group opens or closes a connection; anything else is just the route.
            if (before.Endpoint != after.Endpoint || before.Group != after.Group)
            {
                PrepareConnectionsAsync();
            }

            UpdateTransposeRoute();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to try the transpose source.")
    }

    void MainWindow::UpdateTransposeRoute() noexcept
    {
        try
        {
            auto const settings = TransposeSourceInUse();
            auto const id = settings.IsOn() && m_directory != nullptr ? m_directory->ResolveId(settings.Endpoint) : std::wstring{};

            std::scoped_lock guard{ m_inputLock };

            // Keys held on another keyboard are forgotten with it, and so are keys held when what
            // they do changes.
            if (!IdsMatch(id, m_transposeSourceId) || settings.KeysDo != m_transposeRoute.KeysDo)
            {
                m_transposeInput.Clear();
            }

            m_transposeSourceId = id;
            m_transposeRoute = settings;
            m_transposeTryOnly = m_transposeTrying.has_value();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the transpose source.")
    }

    _Use_decl_annotations_
    bool MainWindow::HearTransposeSource(std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the service's thread. Quick, and nothing here touches XAML.
        try
        {
            seq::TransposeHeard heard{};
            std::optional<uint8_t> tried{};
            auto tryOnly{ false };

            {
                std::scoped_lock guard{ m_inputLock };

                if (m_transposeSourceId.empty() || !IdsMatch(m_transposeSourceId, endpointId))
                {
                    return false;
                }

                heard = m_transposeInput.Hear(m_transposeRoute, words, wordCount);
                tryOnly = m_transposeTryOnly;

                // Try it shows any key played on the group and channel, even one left alone.
                if (tryOnly)
                {
                    if (auto const note = seq::NoteOnIn(words, wordCount); note.has_value() && seq::IsTransposeGroupAndChannel(m_transposeRoute, note->Group, note->Channel))
                    {
                        tried = note->Number;
                    }
                }
            }

            if (tryOnly)
            {
                if (tried.has_value() && m_uiQueue != nullptr)
                {
                    m_uiQueue.TryEnqueue([weak = get_weak(), key = *tried]()
                    {
                        try
                        {
                            if (auto s = weak.get(); s && s->m_transposeTried)
                            {
                                s->m_transposeTried(key);
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to show the key tried.")
                    });
                }

                return heard.Consumed;
            }

            if (heard.Amount.has_value() && m_engine != nullptr)
            {
                m_engine->SetTransposeAmount(timestamp, *heard.Amount);

                if (m_uiQueue != nullptr)
                {
                    m_uiQueue.TryEnqueue([weak = get_weak()]()
                    {
                        if (auto s = weak.get())
                        {
                            s->UpdateLiveTransposeButton();
                        }
                    });
                }
            }

            // Chords from the keyboard (design section 69). The header follows on the next frame.
            if (heard.ChordChanged && m_engine != nullptr)
            {
                m_engine->SetLiveChord(timestamp, heard.Chord);

                if (m_uiQueue != nullptr)
                {
                    m_uiQueue.TryEnqueue([weak = get_weak()]()
                    {
                        if (auto s = weak.get())
                        {
                            s->UpdateLiveChordShown();
                        }
                    });
                }
            }

            return heard.Consumed;
        }
        catch (...)
        {
            return false;
        }
    }

    // ---------------------------------------------------------------- Learn

    _Use_decl_annotations_
    void MainWindow::StartTransposeLearn(std::wstring const& endpointId, int8_t group, int8_t channel,
        std::function<void(std::wstring const&, seq::HeardNote const&)> heard, std::function<void()> ended) noexcept
    {
        try
        {
            StopTransposeLearn();

            std::vector<std::wstring> ids{};

            if (!endpointId.empty())
            {
                ids.push_back(endpointId);
            }
            else if (m_directory != nullptr)
            {
                for (auto const& endpoint : m_directory->Snapshot())
                {
                    if (endpoint.Live.SourceGroupCount() > 0 && !endpoint.Live.EndpointDeviceId.empty() && ids.size() < MaximumLearnSources)
                    {
                        ids.push_back(endpoint.Live.EndpointDeviceId);
                    }
                }
            }

            {
                std::scoped_lock guard{ m_inputLock };
                m_transposeLearnIds = std::move(ids);
                m_transposeLearnGroup = group;
                m_transposeLearnChannel = channel;
                ++m_transposeLearnToken;
            }

            m_transposeLearnHeard = std::move(heard);
            m_transposeLearnEnded = std::move(ended);

            if (m_transposeLearnTimer == nullptr)
            {
                m_transposeLearnTimer = DispatcherQueue().CreateTimer();
                m_transposeLearnTimer.IsRepeating(false);
                m_transposeLearnTimer.Interval(TransposeLearnTime);
                m_transposeLearnTimer.Tick([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->StopTransposeLearn();
                    }
                });
            }

            m_transposeLearnTimer.Stop();
            m_transposeLearnTimer.Start();
            PrepareConnectionsAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to listen for a key.")
    }

    void MainWindow::StopTransposeLearn() noexcept
    {
        try
        {
            auto listening{ false };

            {
                std::scoped_lock guard{ m_inputLock };
                listening = !m_transposeLearnIds.empty() || m_transposeLearnEnded != nullptr;
                m_transposeLearnIds.clear();
                ++m_transposeLearnToken;
            }

            if (m_transposeLearnTimer != nullptr)
            {
                m_transposeLearnTimer.Stop();
            }

            m_transposeLearnHeard = nullptr;
            auto const ended = std::exchange(m_transposeLearnEnded, nullptr);

            if (ended)
            {
                ended();
            }

            if (listening)
            {
                PrepareConnectionsAsync();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop listening for a key.")
    }

    _Use_decl_annotations_
    void MainWindow::TransposeLearnHeard(uint64_t token, std::wstring const& endpointId, seq::HeardNote note) noexcept
    {
        try
        {
            {
                std::scoped_lock guard{ m_inputLock };

                if (token != m_transposeLearnToken)
                {
                    return;
                }

                m_transposeLearnIds.clear();
                ++m_transposeLearnToken;
            }

            if (m_transposeLearnTimer != nullptr)
            {
                m_transposeLearnTimer.Stop();
            }

            auto const heard = std::exchange(m_transposeLearnHeard, nullptr);
            auto const ended = std::exchange(m_transposeLearnEnded, nullptr);

            if (ended)
            {
                ended();
            }

            if (heard)
            {
                heard(endpointId, note);
            }

            PrepareConnectionsAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the key played.")
    }

    _Use_decl_annotations_
    bool MainWindow::HearTransposeLearn(std::wstring const& endpointId, uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the service's thread. Quick, and nothing here touches XAML.
        try
        {
            auto const heard = seq::NoteOnIn(words, wordCount);

            // A key going down, not one with no velocity.
            if (!heard.has_value() || ((words[0] >> 28) == 0x4 && (words[1] >> 16) == 0))
            {
                return false;
            }

            uint64_t token{ 0 };

            {
                std::scoped_lock guard{ m_inputLock };

                if (m_transposeLearnIds.empty() ||
                    (m_transposeLearnGroup >= 0 && heard->Group != static_cast<uint8_t>(m_transposeLearnGroup)) ||
                    (m_transposeLearnChannel >= 0 && heard->Channel != static_cast<uint8_t>(m_transposeLearnChannel)))
                {
                    return false;
                }

                auto const matches = std::any_of(m_transposeLearnIds.begin(), m_transposeLearnIds.end(), [&endpointId](std::wstring const& id)
                {
                    return IdsMatch(id, endpointId);
                });

                if (!matches)
                {
                    return false;
                }

                // Only the first key counts.
                m_transposeLearnIds.clear();
                token = m_transposeLearnToken;
            }

            if (m_uiQueue != nullptr)
            {
                m_uiQueue.TryEnqueue([weak = get_weak(), token, endpointId, note = *heard]()
                {
                    if (auto s = weak.get())
                    {
                        s->TransposeLearnHeard(token, endpointId, note);
                    }
                });
            }

            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::vector<std::wstring> MainWindow::TransposeLearnSources()
    {
        std::scoped_lock guard{ m_inputLock };
        return m_transposeLearnIds;
    }

    // ---------------------------------------------------------------- Studio setup's column

    _Use_decl_annotations_
    xaml::FrameworkElement MainWindow::TransposeSourceCell(std::function<void()> open)
    {
        auto const& source = TransposeSourceInUse();

        controls::Grid cell{};
        cell.ColumnSpacing(4);
        cell.VerticalAlignment(xaml::VerticalAlignment::Center);

        for (auto const width : { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 32, xaml::GridUnitType::Pixel } })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            cell.ColumnDefinitions().Append(column);
        }

        auto const channel = source.Channel >= 0 ? res::FormatString(L"ChannelShortFormat", source.Channel + 1) : res::GetString(L"AnyChannel");
        auto const key = source.KeysDo == seq::TransposeKeysDo::Chords ? res::GetString(L"TransposeSourceKeysChords") : res::FormatString(L"StudioTransposeKeyFormat", KeyName(source.Playing.NoTransposeKey));

        controls::StackPanel words{};
        words.VerticalAlignment(xaml::VerticalAlignment::Center);

        for (auto const& text : { channel, key })
        {
            controls::TextBlock line{};
            line.Text(text);
            line.FontSize(12);
            line.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            words.Children().Append(line);
        }

        auto const summary = res::FormatString(L"StudioTransposeSummaryFormat", channel, KeyName(source.Playing.NoTransposeKey));
        controls::ToolTipService::SetToolTip(words, winrt::box_value(summary));
        PlaceIn(cell, words, 0);

        controls::Button change{};
        change.Width(32);
        change.Height(32);
        change.MinWidth(0);
        change.MinHeight(0);
        change.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        change.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });
        change.BorderThickness(xaml::Thickness{ 0, 0, 0, 0 });
        change.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::FontIcon icon{};
        icon.Glyph(L"\uE8CB");
        icon.FontSize(13);
        change.Content(icon);

        auto const name = res::GetString(L"MenuSetTransposeSource");
        automation::AutomationProperties::SetName(change, name);
        automation::AutomationProperties::SetHelpText(change, summary);
        controls::ToolTipService::SetToolTip(change, winrt::box_value(name));

        change.Click([open](auto&&, auto&&)
        {
            try
            {
                if (open)
                {
                    open();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open Set transpose source.")
        });

        PlaceIn(cell, change, 1);
        return cell;
    }
}
