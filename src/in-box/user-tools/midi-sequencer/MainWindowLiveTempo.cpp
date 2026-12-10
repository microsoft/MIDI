// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Live tempo (design section 77, idea 10 of section 66.3): Tempo to…, Back to song tempo, Half
// tempo and Double tempo, for DJ-style changes while the music plays. LiveTempo.h has the
// arithmetic and PlaybackEngineLiveTempo.cpp plays it.
//
// - The controls are in the tempo display's flyout and in a card in the stage view's side panel.
// - Tempo to… asks for a tempo and a number of bars. While playing, the tempo ramps there from the
//   next bar line and stays, until Stop or Back to song tempo; it isn't saved. With Write it into
//   the song ticked, or while stopped, it's a ramp in the Tempo and meter row instead, one undo step.
// - Half tempo and Double tempo play the whole song at half or twice its tempo from the next beat.
//   They are the 50% and 200% speeds; any other speed comes from the Speed button
//   (MainWindowTransportSpeed.cpp). They aren't saved and aren't undone, and they stay on through
//   Stop until they're turned off. They're named so they can't be taken for the Half time effect
//   (section 74).
// - The tempo display shows the tempo as heard, with ×½, ×2, a speed such as 75% or the tempo a
//   ramp is going to beside the meter. While following another device's clock, its tempo rules
//   and these do nothing.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "LiveTempo.h"
#include "StringResources.h"

#include <cmath>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        bool IsChecked(_In_ primitives::ToggleButton const& toggle)
        {
            auto const checked = toggle.IsChecked();
            return checked != nullptr && checked.Value();
        }

        void SetChecked(_In_ primitives::ToggleButton const& toggle, _In_ bool on)
        {
            if (toggle != nullptr && IsChecked(toggle) != on)
            {
                toggle.IsChecked(on);
            }
        }

        // 140, or 140.5 when it isn't a whole number.
        std::wstring TempoWords(_In_ double beatsPerMinute)
        {
            auto const rounded = std::round(beatsPerMinute * 10.0) / 10.0;
            return std::abs(rounded - std::round(rounded)) < 0.05 ? std::format(L"{:.0f}", rounded) : std::format(L"{:.1f}", rounded);
        }

        template <typename T>
        void Describe(_In_ T const& control, _In_ wchar_t const* nameKey, _In_ wchar_t const* tipKey)
        {
            automation::AutomationProperties::SetName(control, res::GetString(nameKey));
            automation::AutomationProperties::SetHelpText(control, res::GetString(tipKey));
            controls::ToolTipService::SetToolTip(control, winrt::box_value(res::GetString(tipKey)));
        }
    }

    // ---------------------------------------------------------------- the controls

    _Use_decl_annotations_
    void MainWindow::AppendLiveTempoControls(controls::StackPanel const& panel, controls::Flyout const& flyout)
    {
        auto const following = m_engine != nullptr && m_engine->IsFollowing();
        auto const playing = m_engine != nullptr && m_engine->IsPlaying();
        auto const state = m_engine != nullptr ? m_engine->LiveTempoState() : seq::LiveTempoView{};
        auto const small = RootGrid().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();

        auto weak = get_weak();
        auto const weakFlyout = winrt::make_weak(flyout);

        controls::TextBlock header{};
        header.Text(res::GetString(L"LiveTempoHeader"));
        header.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        header.Margin(xaml::Thickness{ 0, 6, 0, 0 });
        panel.Children().Append(header);

        controls::StackPanel scales{};
        scales.Orientation(controls::Orientation::Horizontal);
        scales.Spacing(6);

        primitives::ToggleButton half{};
        half.Content(winrt::box_value(res::GetString(L"HalfTempoButton")));
        half.IsChecked(state.Scale == seq::TempoScale::Half);
        half.IsEnabled(!following);
        Describe(half, L"HalfTempoButton", L"HalfTempoTip");
        scales.Children().Append(half);

        primitives::ToggleButton twice{};
        twice.Content(winrt::box_value(res::GetString(L"DoubleTempoButton")));
        twice.IsChecked(state.Scale == seq::TempoScale::Double);
        twice.IsEnabled(!following);
        Describe(twice, L"DoubleTempoButton", L"DoubleTempoTip");
        scales.Children().Append(twice);

        // Only one at a time; turning the one that's on off goes back to the song's tempo.
        half.Click([weak, weakTwice = winrt::make_weak(twice)](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto const on = IsChecked(sender.as<primitives::ToggleButton>());

                if (auto other = weakTwice.get(); other != nullptr && on)
                {
                    other.IsChecked(false);
                }

                if (auto strong = weak.get()) { strong->SetTempoScale(on ? seq::TempoScale::Half : seq::TempoScale::Normal); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn Half tempo on or off.")
        });

        twice.Click([weak, weakHalf = winrt::make_weak(half)](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto const on = IsChecked(sender.as<primitives::ToggleButton>());

                if (auto other = weakHalf.get(); other != nullptr && on)
                {
                    other.IsChecked(false);
                }

                if (auto strong = weak.get()) { strong->SetTempoScale(on ? seq::TempoScale::Double : seq::TempoScale::Normal); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn Double tempo on or off.")
        });

        panel.Children().Append(scales);

        controls::StackPanel ramps{};
        ramps.Orientation(controls::Orientation::Horizontal);
        ramps.Spacing(6);

        controls::Button tempoTo{};
        tempoTo.Style(small);
        tempoTo.Content(winrt::box_value(res::GetString(L"TempoToButton")));
        tempoTo.IsEnabled(!following);
        Describe(tempoTo, L"TempoToButton", L"TempoToTip");
        tempoTo.Click([weak, weakFlyout](auto&&, auto&&)
        {
            try
            {
                if (auto f = weakFlyout.get())
                {
                    auto const origin = f.Target();
                    f.Hide();
                    if (auto strong = weak.get()) { strong->PromptForTempoRamp(origin); }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open the live tempo dialog.")
        });
        ramps.Children().Append(tempoTo);

        controls::Button songTempo{};
        songTempo.Style(small);
        songTempo.Content(winrt::box_value(res::GetString(L"SongTempoButton")));
        songTempo.IsEnabled(playing && !following && state.Live);
        Describe(songTempo, L"SongTempoButton", L"SongTempoTip");
        songTempo.Click([weak, weakFlyout](auto&&, auto&&)
        {
            if (auto f = weakFlyout.get()) { f.Hide(); }
            if (auto strong = weak.get()) { strong->BackToSongTempo(); }
        });
        ramps.Children().Append(songTempo);

        panel.Children().Append(ramps);

        controls::TextBlock help{};
        help.Text(res::GetString(following ? L"LiveTempoFollowing" : L"LiveTempoHelp"));
        help.TextWrapping(xaml::TextWrapping::Wrap);
        help.FontSize(12);
        help.Foreground(BrushFor(m_palette.Text2));
        panel.Children().Append(help);
    }

    void MainWindow::FillStageLiveTempo()
    {
        auto const side = StageSidePanel();
        auto weak = get_weak();

        // Big enough to read from a few feet away and to press with a finger.
        auto const bigButton = [](auto const& button, wchar_t const* textKey, wchar_t const* tipKey)
        {
            // Two buttons share a row of the 280 pixel side panel, so the words wrap rather than
            // being cut off (Double tempo, Back to song tempo).
            controls::TextBlock words{};
            words.Text(res::GetString(textKey));
            words.TextWrapping(xaml::TextWrapping::Wrap);
            words.TextAlignment(xaml::TextAlignment::Center);
            button.Content(words);
            button.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);
            button.Padding(xaml::Thickness{ 6, 6, 6, 6 });
            button.MinHeight(56);
            button.FontSize(16);
            button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            Describe(button, textKey, tipKey);
        };

        controls::StackPanel panel{};
        panel.Spacing(8);

        controls::TextBlock caption{};
        caption.Text(res::GetString(L"LiveTempoHeader"));
        caption.FontSize(18);
        automation::AutomationProperties::SetAccessibilityView(caption, automation::Peers::AccessibilityView::Raw);
        panel.Children().Append(caption);

        m_stageLiveTempoText = controls::TextBlock{};
        m_stageLiveTempoText.FontSize(20);
        m_stageLiveTempoText.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        m_stageLiveTempoText.TextWrapping(xaml::TextWrapping::Wrap);
        midiapp::MakeLiveStatusRegion(m_stageLiveTempoText);
        panel.Children().Append(m_stageLiveTempoText);

        controls::Grid grid{};
        grid.ColumnSpacing(8);
        grid.RowSpacing(8);

        for (int32_t i = 0; i < 2; ++i)
        {
            controls::ColumnDefinition column{};
            column.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
            grid.ColumnDefinitions().Append(column);

            controls::RowDefinition row{};
            row.Height(xaml::GridLengthHelper::Auto());
            grid.RowDefinitions().Append(row);
        }

        m_stageHalfTempo = primitives::ToggleButton{};
        bigButton(m_stageHalfTempo, L"HalfTempoButton", L"HalfTempoTip");
        m_stageHalfTempo.Click([weak](auto&&, auto&&)
        {
            try
            {
                if (auto strong = weak.get())
                {
                    strong->SetTempoScale(IsChecked(strong->m_stageHalfTempo) ? seq::TempoScale::Half : seq::TempoScale::Normal);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn Half tempo on or off.")
        });
        grid.Children().Append(m_stageHalfTempo);

        m_stageDoubleTempo = primitives::ToggleButton{};
        bigButton(m_stageDoubleTempo, L"DoubleTempoButton", L"DoubleTempoTip");
        controls::Grid::SetColumn(m_stageDoubleTempo, 1);
        m_stageDoubleTempo.Click([weak](auto&&, auto&&)
        {
            try
            {
                if (auto strong = weak.get())
                {
                    strong->SetTempoScale(IsChecked(strong->m_stageDoubleTempo) ? seq::TempoScale::Double : seq::TempoScale::Normal);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn Double tempo on or off.")
        });
        grid.Children().Append(m_stageDoubleTempo);

        m_stageTempoTo = controls::Button{};
        bigButton(m_stageTempoTo, L"TempoToButton", L"TempoToTip");
        controls::Grid::SetRow(m_stageTempoTo, 1);
        m_stageTempoTo.Click([weak](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->PromptForTempoRamp(strong->m_stageTempoTo); }
        });
        grid.Children().Append(m_stageTempoTo);

        m_stageSongTempo = controls::Button{};
        bigButton(m_stageSongTempo, L"SongTempoButton", L"SongTempoTip");
        controls::Grid::SetRow(m_stageSongTempo, 1);
        controls::Grid::SetColumn(m_stageSongTempo, 1);
        m_stageSongTempo.Click([weak](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->BackToSongTempo(); }
        });
        grid.Children().Append(m_stageSongTempo);

        panel.Children().Append(grid);

        controls::Border card{};
        card.Padding(xaml::Thickness{ 16, 12, 16, 12 });
        card.CornerRadius(xaml::CornerRadius{ 8, 8, 8, 8 });
        card.BorderThickness(xaml::Thickness{ 1, 1, 1, 1 });
        card.BorderBrush(BrushFor(m_palette.Divider));
        card.Child(panel);
        automation::AutomationProperties::SetName(card, res::GetString(L"StageLiveTempoName"));

        side.Children().Append(card);
        UpdateStageSlots();
        UpdateLiveTempoDisplay();
    }

    // ---------------------------------------------------------------- Tempo to…

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::PromptForTempoRamp(xaml::FrameworkElement origin)
    {
        auto strong = get_strong();

        try
        {
            if (m_engine == nullptr)
            {
                co_return;
            }

            auto const root = origin ? origin.XamlRoot() : nullptr;
            auto const context = ReadApplicationCommandContext(root);
            auto check = [&]()
            {
                if (!origin || !origin.IsLoaded() || !root || origin.XamlRoot() != root ||
                    (origin == m_stageTempoTo && ShellPanesReady() && !IsShellPaneOpen(L"pane.stage")))
                {
                    return seq::CommandStale(seq::StaleReason::ObjectGone);
                }
                return CheckDialogCommandContext(context, root, seq::DialogContextScope::Document);
            };
            if (auto const ready = check(); !ready.IsDone())
            {
                if (!m_closing) { ShowMessage(res::GetString(ready.MessageKey)); }
                co_return;
            }

            if (m_engine->IsFollowing())
            {
                ShowMessage(res::GetString(L"LiveTempoFollowing"));
                co_return;
            }

            auto const playing = m_engine->IsPlaying();

            controls::StackPanel panel{};
            panel.Spacing(12);
            panel.MinWidth(320);

            auto const setUp = [](controls::NumberBox const& box, wchar_t const* headerKey, double minimum, double maximum, double value)
            {
                box.Header(winrt::box_value(res::GetString(headerKey)));
                automation::AutomationProperties::SetName(box, res::GetString(headerKey));
                box.Minimum(minimum);
                box.Maximum(maximum);
                box.SmallChange(1);
                box.LargeChange(10);
                box.Value(value);
                box.Width(180);
                box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
                midiapp::UseTouchSpinButtons(box);
            };

            controls::NumberBox target{};
            setUp(target, L"TempoToTarget", seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute, std::round(TempoNow(m_position)));
            panel.Children().Append(target);

            controls::NumberBox bars{};
            setUp(bars, L"TempoToBars", seq::MinimumTempoRampBars, seq::MaximumTempoRampBars, m_tempoRampBars);
            panel.Children().Append(bars);

            // Stopped, there's nothing live to change, so it can only be written.
            controls::CheckBox write{};
            write.Content(winrt::box_value(res::GetString(L"TempoToWrite")));
            automation::AutomationProperties::SetName(write, res::GetString(L"TempoToWrite"));
            write.IsChecked(!playing);
            write.IsEnabled(playing);
            panel.Children().Append(write);

            controls::TextBlock help{};
            help.Text(res::GetString(playing ? L"TempoToPlayingHelp" : L"TempoToStoppedHelp"));
            help.TextWrapping(xaml::TextWrapping::Wrap);
            help.FontSize(12);
            help.MaxWidth(360);
            help.Foreground(BrushFor(m_palette.Text2));
            panel.Children().Append(help);

            controls::ContentDialog dialog{};
            dialog.XamlRoot(root);
            dialog.RequestedTheme(origin.ActualTheme());
            dialog.Title(winrt::box_value(res::GetString(L"TempoToTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"TempoToStart"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            if (co_await dialog.ShowAsync() != controls::ContentDialogResult::Primary || m_engine == nullptr)
            {
                co_return;
            }

            if (auto const ready = check(); !ready.IsDone())
            {
                if (!m_closing) { ShowMessage(res::GetString(ready.MessageKey)); }
                co_return;
            }
            if (m_engine->IsFollowing())
            {
                ShowMessage(res::GetString(L"LiveTempoFollowing"));
                co_return;
            }

            if (!std::isfinite(target.Value()))
            {
                co_return;
            }

            auto const bpm = std::clamp(target.Value(), seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute);

            if (std::isfinite(bars.Value()))
            {
                m_tempoRampBars = std::clamp(static_cast<int32_t>(std::lround(bars.Value())), seq::MinimumTempoRampBars, seq::MaximumTempoRampBars);
            }

            auto const writeIt = write.IsChecked() != nullptr && write.IsChecked().Value();

            // Playback may have stopped while the dialog was open: then it's written.
            if (writeIt || !m_engine->IsPlaying())
            {
                WriteTempoRampIntoSong(bpm, m_tempoRampBars);
            }
            else if (m_engine->RampTempo(bpm, m_tempoRampBars))
            {
                ShowMessage(res::FormatString(L"TempoToStartedFormat", TempoWords(bpm), m_tempoRampBars));
            }

            UpdateDisplays(m_position);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the tempo.")
    }

    _Use_decl_annotations_
    void MainWindow::WriteTempoRampIntoSong(double beatsPerMinute, int32_t bars) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            auto const plan = m_engine->PlanTempoRamp(bars);

            if (!plan.has_value())
            {
                ShowMessage(res::GetString(L"LiveTempoFollowing"));
                return;
            }

            // A live tempo gives way where the written ramp starts, so the ramp is what's heard.
            if (m_engine->IsPlaying())
            {
                m_engine->ReturnToSongTempo();
            }

            auto before = m_doc.Tempo;
            seq::WriteTempoRamp(m_doc.Tempo, plan->StartTick, plan->EndTick, plan->FromBeatsPerMinute, beatsPerMinute / plan->Factor);

            seq::ChangeList changes{};
            changes.push_back(seq::MakeTempoChange(std::move(before), m_doc.Tempo));
            Commit(std::wstring{ res::GetString(L"UndoTempoRamp") }, std::move(changes));

            ShowMessage(res::FormatString(L"TempoToWrittenFormat", TempoWords(beatsPerMinute), seq::BarPositionAtTick(m_doc.Meter, plan->StartTick).Bar));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to write the tempo ramp into the song.")
    }

    // ---------------------------------------------------------------- the rest

    _Use_decl_annotations_
    void MainWindow::SetTempoScale(seq::TempoScale scale) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            if (m_engine->IsFollowing())
            {
                ShowMessage(res::GetString(L"LiveTempoFollowing"));
                UpdateLiveTempoDisplay();
                return;
            }

            m_engine->SetTempoScale(scale);
            UpdateDisplays(m_position);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the tempo.")
    }

    void MainWindow::BackToSongTempo() noexcept
    {
        try
        {
            if (m_engine != nullptr && m_engine->ReturnToSongTempo())
            {
                UpdateDisplays(m_position);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go back to the song's tempo.")
    }

    _Use_decl_annotations_
    double MainWindow::TempoNow(int64_t tick) noexcept
    {
        try
        {
            auto const song = (m_doc.Tempo.empty() ? 120.0 : seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(tick)) *
                seq::SetlistTempoFactor(m_doc, m_setlistTempo);

            if (m_engine == nullptr || m_engine->IsFollowing())
            {
                return song;
            }

            auto const state = m_engine->LiveTempoState();

            if (m_engine->IsPlaying())
            {
                return state.BeatsPerMinute;
            }

            return std::clamp(song * seq::TempoScaleFactor(state.Scale), seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return 120.0;
        }
    }

    void MainWindow::UpdateLiveTempoDisplay() noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            auto const following = m_engine->IsFollowing();
            auto const playing = m_engine->IsPlaying();
            auto const state = following ? seq::LiveTempoView{} : m_engine->LiveTempoState();

            UpdateSpeedDisplay();

            std::wstring tag{};
            std::wstring status{};
            auto const separator = std::wstring{ res::GetString(L"LiveTempoStatusSeparator") };

            auto const add = [](std::wstring& text, std::wstring const& part, std::wstring const& between)
            {
                text += text.empty() ? part : between + part;
            };

            if (state.Scale == seq::TempoScale::Half)
            {
                add(tag, std::wstring{ res::GetString(L"LiveTempoTagHalf") }, L" ");
                add(status, std::wstring{ res::GetString(L"HalfTempoButton") }, separator);
            }
            else if (state.Scale == seq::TempoScale::Double)
            {
                add(tag, std::wstring{ res::GetString(L"LiveTempoTagDouble") }, L" ");
                add(status, std::wstring{ res::GetString(L"DoubleTempoButton") }, separator);
            }
            else if (state.Scale != seq::TempoScale::Normal)
            {
                add(tag, std::wstring{ res::FormatString(L"LiveTempoTagSpeedFormat", state.Scale.Percent) }, L" ");
                add(status, std::wstring{ res::FormatString(L"LiveTempoStatusSpeedFormat", state.Scale.Percent) }, separator);
            }

            if (playing && state.Ramping)
            {
                auto const target = TempoWords(state.TargetBeatsPerMinute);
                add(tag, std::wstring{ res::FormatString(L"LiveTempoTagRampFormat", target) }, L" ");
                add(status, std::wstring{ res::FormatString(L"LiveTempoStatusRampFormat", target) }, separator);
            }
            else if (playing && state.Live)
            {
                add(tag, std::wstring{ res::GetString(L"LiveTempoTagLive") }, L" ");
                add(status, std::wstring{ res::GetString(L"LiveTempoStatusLive") }, separator);
            }

            auto const tagText = winrt::hstring{ tag };

            if (LiveTempoTagText().Text() != tagText)
            {
                LiveTempoTagText().Text(tagText);
                LiveTempoTagText().Visibility(tag.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                automation::AutomationProperties::SetHelpText(TempoEditButton(), winrt::hstring{ status });
            }

            if (m_stageLiveTempoText == nullptr)
            {
                return;
            }

            auto const stageText = winrt::hstring{ status.empty() ? std::wstring{ res::GetString(L"LiveTempoStatusSong") } : status };

            if (m_stageLiveTempoText.Text() != stageText)
            {
                m_stageLiveTempoText.Text(stageText);
            }

            SetChecked(m_stageHalfTempo, state.Scale == seq::TempoScale::Half);
            SetChecked(m_stageDoubleTempo, state.Scale == seq::TempoScale::Double);
            m_stageHalfTempo.IsEnabled(!following);
            m_stageDoubleTempo.IsEnabled(!following);
            m_stageTempoTo.IsEnabled(!following);
            m_stageSongTempo.IsEnabled(!following && playing && state.Live);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the live tempo.")
    }
}
