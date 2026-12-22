// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Chords window (src\prototypes\midi-sequencer\design\chord-editor-proposal.md, approved by
// Pete in December 2026): a floating pane that edits the chord or key change selected on the Key
// and chords row. It follows the row's selection and never changes it; with several things
// selected it covers itself and edits nothing. Every pick changes the song at once, as one undo
// step.
//
// This file makes the window and its top: the chord card, Entry, Preview and the chords in the
// key. Builder is in MainWindowChordsBuilder.cpp, the key view in MainWindowChordsKey.cpp, and
// hearing chords in MainWindowChordsHearing.cpp.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"

#include "Harmony.h"
#include "ChordWords.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;
    using winrt::Windows::System::VirtualKey;

    namespace
    {
        bool IsChecked(_In_ primitives::ToggleButton const& button)
        {
            auto const value = button.IsChecked();
            return value && value.Value();
        }

        bool FromTextBox(_In_ foundation::IInspectable const& source)
        {
            return source.try_as<controls::TextBox>() != nullptr;
        }

        bool ModifierDown(_In_ VirtualKey key) noexcept
        {
            try
            {
                auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key);
                return (state & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
            }
            catch (...)
            {
                return false;
            }
        }

        // 1 to 7 on the top row or the number pad, as a pad: 0 to 6.
        std::optional<size_t> PadOfKey(_In_ VirtualKey key) noexcept
        {
            auto const value = static_cast<int32_t>(key);

            if (value >= static_cast<int32_t>(VirtualKey::Number1) && value <= static_cast<int32_t>(VirtualKey::Number7))
            {
                return static_cast<size_t>(value - static_cast<int32_t>(VirtualKey::Number1));
            }

            if (value >= static_cast<int32_t>(VirtualKey::NumberPad1) && value <= static_cast<int32_t>(VirtualKey::NumberPad7))
            {
                return static_cast<size_t>(value - static_cast<int32_t>(VirtualKey::NumberPad1));
            }

            return std::nullopt;
        }

        // "1.5", or "2" for a whole number.
        std::wstring BeatsNumber(_In_ double beats)
        {
            auto text = std::format(L"{:.2f}", beats);

            while (!text.empty() && text.back() == L'0') { text.pop_back(); }
            if (!text.empty() && text.back() == L'.') { text.pop_back(); }

            return text;
        }

        // "1 bar", "2 beats", "1 bar and 2 beats".
        winrt::hstring LengthWords(_In_ seq::ChordSpan const& span)
        {
            winrt::hstring bars{};
            winrt::hstring beats{};

            if (span.Bars > 0)
            {
                bars = res::FormatCount(L"ChordsOneBar", L"ChordsBarsFormat", static_cast<uint32_t>(span.Bars));
            }

            if (span.Beats > 0.001)
            {
                beats = std::abs(span.Beats - 1.0) < 0.001 ? res::GetString(L"ChordsOneBeat") : res::FormatString(L"ChordsBeatsFormat", BeatsNumber(span.Beats));
            }

            if (!bars.empty() && !beats.empty())
            {
                return res::FormatString(L"ChordsBarsAndBeatsFormat", bars, beats);
            }

            return bars.empty() ? beats : bars;
        }

        // "Bar 3", or "Bar 3, beat 2" when it doesn't start on the bar.
        winrt::hstring BarWords(_In_ seq::ChordSpan const& span)
        {
            return span.Beat > 1 ? res::FormatString(L"ChordsBarBeatFormat", span.Bar, span.Beat) : res::FormatString(L"ChordsBarFormat", span.Bar);
        }
    }

    // ---------------------------------------------------------------- making the window

    _Use_decl_annotations_
    std::function<void()> MainWindow::ChordsHandler(std::function<void(MainWindow&)> action, ChordsPaneKind kind)
    {
        auto const& pane = ChordsPaneOf(kind);
        auto const generation = pane ? pane->Generation : 0;

        return [weak = get_weak(), kind, generation, action = std::move(action)]()
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing)
                {
                    return;
                }

                if (auto const& made = window->ChordsPaneOf(kind); made && made->Generation == generation)
                {
                    action(*window);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to handle a control in the Chords window.")
        };
    }

    _Use_decl_annotations_
    std::shared_ptr<ChordsPane> const& MainWindow::ChordsPaneOf(ChordsPaneKind kind) const noexcept
    {
        return kind == ChordsPaneKind::Key ? m_keyPane : m_chords;
    }

    xaml::UIElement MainWindow::CreateChordsPane()
    {
        StopChordsPreview();

        auto pane = std::make_shared<ChordsPane>();
        auto& settings = seq::AppSettings::Current();

        if (auto const previous = m_chords)
        {
            // Made again after docking or floating: the window keeps its choices.
            pane->Generation = previous->Generation + 1;
            pane->View = previous->View;
            pane->UseSevenths = previous->UseSevenths;
            pane->PlayInContext = previous->PlayInContext;
            pane->SmoothVoiceLeading = previous->SmoothVoiceLeading;
            pane->Picture = previous->Picture;
            pane->Family = previous->Family;
            pane->FamilyTick = previous->FamilyTick;
            pane->WheelRoom = previous->WheelRoom;
            pane->StepEntryOn = previous->StepEntryOn;
            pane->MidiInputOn = previous->MidiInputOn;
            pane->ProgressionFilter = previous->ProgressionFilter;
        }
        else
        {
            auto const view = settings.ReadNamedValue(ChordsViewSetting, static_cast<uint32_t>(ChordsView::Map));
            pane->View = view <= static_cast<uint32_t>(ChordsView::Progressions) ? static_cast<ChordsView>(view) : ChordsView::Map;
            pane->UseSevenths = settings.ReadNamedValue(ChordsSeventhsSetting, 0) != 0;
            pane->PlayInContext = settings.ReadNamedValue(ChordsInContextSetting, 0) != 0;
            pane->SmoothVoiceLeading = settings.ReadNamedValue(ChordsSmoothSetting, 0) != 0;

            auto const picture = settings.ReadNamedValue(ChordsPictureSetting, static_cast<uint32_t>(ChordsPicture::Keys));
            pane->Picture = picture <= static_cast<uint32_t>(ChordsPicture::Ukulele) ? static_cast<ChordsPicture>(picture) : ChordsPicture::Keys;
        }

        m_chords = pane;

        auto const queue = DispatcherQueue();
        pane->HoverTimer = queue.CreateTimer();
        pane->HoverTimer.IsRepeating(false);
        pane->HoverTimer.Interval(std::chrono::milliseconds{ 150 });
        pane->HoverTimer.Tick([handler = ChordsHandler([](MainWindow& window)
        {
            auto const pointed = std::exchange(window.m_chords->Pointed, std::nullopt);
            auto const steps = std::exchange(window.m_chords->PointedSteps, {});

            if (!seq::AppSettings::Current().PlayChordsOnHover() || !window.ChordsMayPlay()) { return; }

            if (!steps.empty())
            {
                window.HearProgression(steps, true);
            }
            else if (pointed)
            {
                window.HearChord(*pointed);
            }
        })](auto&&, auto&&) { handler(); });

        pane->StepTimer = queue.CreateTimer();
        pane->StepTimer.IsRepeating(true);
        pane->StepTimer.Tick([handler = ChordsHandler([](MainWindow& window)
        {
            auto const& chords = window.m_chords;

            if (!window.ChordsMayPlay())
            {
                window.StopChordsPreview();
                return;
            }

            if (++chords->Step < chords->Steps.size())
            {
                auto const next = chords->Steps[chords->Step];

                // The same chord again is struck again, so each block of a progression is heard.
                if (next == chords->Steps[chords->Step - 1])
                {
                    window.SoundChord({});
                }

                window.SoundChord(next);
                return;
            }

            chords->StepTimer.Stop();
            chords->Steps.clear();
            chords->StepsFromPointing = false;

            if (!chords->Holding)
            {
                window.SoundChord({});
            }
        })](auto&&, auto&&) { handler(); });

        // The top, the view names and the view, in a scroller so a short docked window still
        // reaches everything. The overlay sits over all of it.
        pane->Root = controls::Grid{};
        automation::AutomationProperties::SetAutomationId(pane->Root, L"ChordsPane");
        automation::AutomationProperties::SetName(pane->Root, res::GetString(L"ChordsPaneTitle"));

        BuildChordsContent();

        // The window's own keys (FocusRouting.h keeps them from the window's shortcuts while focus
        // is here): Alt+Left and Alt+Right go to the chord before and after, even from the type
        // box; 1 to 7 use the chords in the key; A to G start typing a chord; Esc closes.
        pane->Root.PreviewKeyDown([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing || !window->m_chords || window->m_chords->Generation != generation)
                {
                    return;
                }

                auto const key = args.Key();

                if ((key == VirtualKey::Left || key == VirtualKey::Right) && ModifierDown(VirtualKey::Menu) && !ModifierDown(VirtualKey::Control))
                {
                    window->StepChordsPane(key == VirtualKey::Right);
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to handle a key in the Chords window.")
        });

        pane->Root.KeyDown([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing || !window->m_chords || window->m_chords->Generation != generation)
                {
                    return;
                }

                auto const key = args.Key();

                if (key == VirtualKey::Escape)
                {
                    window->HideShellPane(ChordsPaneId);
                    args.Handled(true);
                    return;
                }

                if (ModifierDown(VirtualKey::Control) || ModifierDown(VirtualKey::Menu) || FromTextBox(args.OriginalSource()))
                {
                    return;
                }

                if (auto const pad = PadOfKey(key); pad)
                {
                    window->UseChordsPad(*pad);
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to handle a key in the Chords window.")
        });

        pane->Root.CharacterReceived([weak = get_weak(), generation = pane->Generation](xaml::UIElement const&, input::CharacterReceivedRoutedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing || !window->m_chords || window->m_chords->Generation != generation)
                {
                    return;
                }

                auto const& chords = *window->m_chords;
                auto const letter = static_cast<wchar_t>(std::towupper(args.Character()));
                auto const shows = chords.Target.Shows;

                if (letter < L'A' || letter > L'G' || FromTextBox(args.OriginalSource()) || ModifierDown(VirtualKey::Control) || ModifierDown(VirtualKey::Menu) ||
                    (shows != seq::ChordsShows::Chord && shows != seq::ChordsShows::NoChord) || !chords.TypeBox)
                {
                    return;
                }

                chords.TypeBox.Text(winrt::hstring{ std::wstring(1, letter) });
                chords.TypeBox.Select(1, 0);
                chords.TypeBox.Focus(xaml::FocusState::Keyboard);
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start typing a chord in the Chords window.")
        });

        pane->Root.Loaded([handler = ChordsHandler([](MainWindow& window)
        {
            window.QueueChordsPaneUpdate(true);

            if (window.m_chords->MidiInputOn)
            {
                window.StartChordListen();
            }
        })](auto&&, auto&&) { handler(); });

        // Closing the window, or moving it, stops whatever it's playing, and stops listening.
        pane->Root.Unloaded([handler = ChordsHandler([](MainWindow& window)
        {
            window.StopChordsPreview();
            window.StopChordListen();
        })](auto&&, auto&&) { handler(); });

        UpdateChordsPane(true);
        return pane->Root;
    }

    // Everything in the window, in its Root: made when the window is, and again when the theme
    // changes, since the boxes take their colors when they're made.
    void MainWindow::BuildChordsContent()
    {
        auto const pane = m_chords;
        pane->Root.Children().Clear();
        pane->Focusable.clear();
        pane->KeyWheel.reset();
        pane->WheelHost = nullptr;
        pane->WheelSide = nullptr;
        pane->MapExplain = nullptr;

        controls::StackPanel content{};
        content.Padding(xaml::Thickness{ 12, 10, 12, 12 });

        pane->Top = controls::StackPanel{};
        content.Children().Append(pane->Top);
        BuildChordsTop();
        BuildChordsPads();

        pane->ViewBar = controls::Grid{};
        pane->ViewBar.Margin(xaml::Thickness{ 0, 14, 0, 0 });
        pane->ViewBar.BorderBrush(media::SolidColorBrush{ m_palette.Divider });
        pane->ViewBar.BorderThickness(xaml::Thickness{ 0, 0, 0, 1 });
        pane->ViewBar.Padding(xaml::Thickness{ 0, 0, 0, 6 });
        AddColumn(pane->ViewBar, 0);
        AddColumn(pane->ViewBar, -1);
        AddColumn(pane->ViewBar, 0);

        controls::StackPanel views{};
        views.Orientation(controls::Orientation::Horizontal);
        views.Spacing(2);
        automation::AutomationProperties::SetName(views, res::GetString(L"ChordsViewsName"));
        views.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        views.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);

        std::pair<ChordsView, wchar_t const*> const viewNames[]{
            { ChordsView::Map, L"ChordsViewMap" },
            { ChordsView::Builder, L"ChordsViewBuilder" },
            { ChordsView::Progressions, L"ChordsViewProgressions" },
        };

        auto const segment = ResourceRoot().Resources().Lookup(winrt::box_value(L"SegmentStyle")).as<xaml::Style>();
        auto const group = winrt::hstring{ std::format(L"chords-views-{}", pane->Generation) };

        for (auto const& [view, nameKey] : viewNames)
        {
            controls::RadioButton tab{};
            tab.Style(segment);
            tab.GroupName(group);
            tab.Content(winrt::box_value(res::GetString(nameKey)));
            tab.FontSize(13);
            tab.IsChecked(view == pane->View);
            automation::AutomationProperties::SetName(tab, res::GetString(nameKey));
            tab.Checked([handler = ChordsHandler([view](MainWindow& window)
            {
                if (window.m_chords->View != view)
                {
                    window.m_chords->View = view;
                    seq::AppSettings::Current().WriteNamedValue(ChordsViewSetting, static_cast<uint32_t>(view));
                    window.ShowChordsView(ChordsPaneKind::Chords);
                }
            })](auto&&, auto&&) { handler(); });
            views.Children().Append(tab);
        }

        Place(pane->ViewBar, views, 0, 0);

        pane->Legend = controls::StackPanel{};
        pane->Legend.Orientation(controls::Orientation::Horizontal);
        pane->Legend.Spacing(14);
        pane->Legend.VerticalAlignment(xaml::VerticalAlignment::Center);
        Place(pane->ViewBar, pane->Legend, 0, 2);
        content.Children().Append(pane->ViewBar);

        pane->ViewHost = controls::Border{};
        pane->ViewHost.Margin(xaml::Thickness{ 0, 10, 0, 0 });
        content.Children().Append(pane->ViewHost);

        pane->Body = controls::ScrollViewer{};
        pane->Body.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        pane->Body.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        pane->Body.IsTabStop(false);
        pane->Body.Content(content);
        pane->Root.Children().Append(pane->Body);

        // The wheel grows and shrinks with the window, and with what's above it.
        pane->Body.SizeChanged([handler = ChordsHandler([](MainWindow& window) { window.FitChordsWheel(ChordsPaneKind::Chords); })](auto&&, auto&&) { handler(); });
        pane->Top.SizeChanged([handler = ChordsHandler([](MainWindow& window) { window.FitChordsWheel(ChordsPaneKind::Chords); })](auto&&, auto&&) { handler(); });

        BuildChordsOverlay(*pane);
    }

    // The Key window: the card for the key change, the key view, and the overlay. It plays nothing.
    xaml::UIElement MainWindow::CreateKeyPane()
    {
        auto pane = std::make_shared<ChordsPane>();
        pane->Kind = ChordsPaneKind::Key;

        if (auto const previous = m_keyPane)
        {
            // Made again after docking or floating: the window keeps its choices.
            pane->Generation = previous->Generation + 1;
            pane->TransposeChords = previous->TransposeChords;
            pane->WheelRoom = previous->WheelRoom;
        }

        m_keyPane = pane;

        pane->Root = controls::Grid{};
        automation::AutomationProperties::SetAutomationId(pane->Root, L"KeyPane");
        automation::AutomationProperties::SetName(pane->Root, res::GetString(L"KeyPaneTitle"));

        BuildKeyContent();

        // The window's own keys (FocusRouting.h keeps them from the window's shortcuts while focus
        // is here): Alt+Left and Alt+Right go to the key change before and after; Esc closes.
        pane->Root.PreviewKeyDown([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing || !window->m_keyPane || window->m_keyPane->Generation != generation)
                {
                    return;
                }

                auto const key = args.Key();

                if ((key == VirtualKey::Left || key == VirtualKey::Right) && ModifierDown(VirtualKey::Menu) && !ModifierDown(VirtualKey::Control))
                {
                    window->StepKeyPane(key == VirtualKey::Right);
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to handle a key in the Key window.")
        });

        pane->Root.KeyDown([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (window && !window->m_closing && window->m_keyPane && window->m_keyPane->Generation == generation && args.Key() == VirtualKey::Escape)
                {
                    window->HideShellPane(KeyPaneId);
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to handle a key in the Key window.")
        });

        pane->Root.Loaded([handler = ChordsHandler([](MainWindow& window) { window.QueueChordsPaneUpdate(true); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });

        UpdateKeyPane(true);
        return pane->Root;
    }

    // Everything in the Key window, made when the window is, and again when the theme changes.
    void MainWindow::BuildKeyContent()
    {
        auto const pane = m_keyPane;
        pane->Root.Children().Clear();
        pane->Focusable.clear();
        pane->KeyWheel.reset();
        pane->WheelHost = nullptr;
        pane->WheelSide = nullptr;
        pane->MapExplain = nullptr;

        controls::StackPanel content{};
        content.Padding(xaml::Thickness{ 12, 10, 12, 12 });

        pane->Top = controls::StackPanel{};
        content.Children().Append(pane->Top);
        BuildChordsCard(*pane);

        pane->ViewHost = controls::Border{};
        pane->ViewHost.Margin(xaml::Thickness{ 0, 10, 0, 0 });
        content.Children().Append(pane->ViewHost);

        pane->Body = controls::ScrollViewer{};
        pane->Body.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        pane->Body.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        pane->Body.IsTabStop(false);
        pane->Body.Content(content);
        pane->Root.Children().Append(pane->Body);

        // The wheel grows and shrinks with the window, and with what's above it.
        pane->Body.SizeChanged([handler = ChordsHandler([](MainWindow& window) { window.FitChordsWheel(ChordsPaneKind::Key); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });
        pane->Top.SizeChanged([handler = ChordsHandler([](MainWindow& window) { window.FitChordsWheel(ChordsPaneKind::Key); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });

        BuildChordsOverlay(*pane);
    }

    // Several things selected, or no row: a message over everything, and nothing under it can be
    // picked, typed or played. The pane's title bar still works.
    _Use_decl_annotations_
    void MainWindow::BuildChordsOverlay(ChordsPane& pane)
    {
        pane.Overlay = controls::Grid{};
        pane.Overlay.Background(media::SolidColorBrush{ m_palette.Light ? seq::Rgba(243, 243, 243, 0.86) : seq::Rgba(38, 38, 38, 0.86) });
        pane.Overlay.Visibility(xaml::Visibility::Collapsed);

        controls::Border message{};
        message.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        message.VerticalAlignment(xaml::VerticalAlignment::Center);
        message.MaxWidth(400);
        message.Margin(xaml::Thickness{ 16, 16, 16, 16 });
        message.Padding(xaml::Thickness{ 24, 20, 24, 20 });
        message.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
        message.Background(media::SolidColorBrush{ m_palette.Light ? seq::FromRgb(0xFFFFFF) : seq::FromRgb(0x2C2C2C) });
        message.BorderBrush(media::SolidColorBrush{ m_palette.StrokeStrong });
        message.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));

        controls::StackPanel words{};
        words.Spacing(6);
        words.HorizontalAlignment(xaml::HorizontalAlignment::Center);

        controls::FontIcon icon{};
        icon.Glyph(L"\uE762");
        icon.FontSize(26);
        icon.Foreground(media::SolidColorBrush{ m_palette.Accent });
        words.Children().Append(icon);

        pane.OverlayTitle = controls::TextBlock{};
        pane.OverlayTitle.FontSize(16);
        pane.OverlayTitle.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
        pane.OverlayTitle.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        pane.OverlayTitle.TextAlignment(xaml::TextAlignment::Center);
        pane.OverlayTitle.TextWrapping(xaml::TextWrapping::Wrap);
        words.Children().Append(pane.OverlayTitle);

        for (auto* block : { &pane.OverlayText, &pane.OverlayMore })
        {
            *block = controls::TextBlock{};
            block->FontSize(12);
            block->Foreground(media::SolidColorBrush{ m_palette.Text2 });
            block->TextAlignment(xaml::TextAlignment::Center);
            block->TextWrapping(xaml::TextWrapping::Wrap);
            words.Children().Append(*block);
        }

        pane.OverlayAction = controls::Button{};
        pane.OverlayAction.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
        pane.OverlayAction.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        pane.OverlayAction.Margin(xaml::Thickness{ 0, 6, 0, 0 });
        pane.OverlayAction.Content(winrt::box_value(res::GetString(L"ChordsShowRow")));
        pane.OverlayAction.Click([handler = ChordsHandler([](MainWindow& window)
        {
            window.InvokeApplicationCommand(L"harmony.keyAndChords", commandkit::Source::Menu, { .On = true });
        }, pane.Kind)](auto&&, auto&&) { handler(); });
        words.Children().Append(pane.OverlayAction);

        message.Child(words);
        pane.Overlay.Children().Append(message);
        pane.Root.Children().Append(pane.Overlay);
    }

    // A new theme: the windows made again from a later turn, the way the app's other restyles are.
    void MainWindow::RestyleChordsPane() noexcept
    {
        try
        {
            for (auto const kind : { ChordsPaneKind::Chords, ChordsPaneKind::Key })
            {
                auto const& pane = ChordsPaneOf(kind);

                if (!pane || !pane->Root)
                {
                    continue;
                }

                DispatcherQueue().TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak = get_weak(), kind, generation = pane->Generation]()
                {
                    try
                    {
                        auto const window = weak.get();

                        if (!window || window->m_closing)
                        {
                            return;
                        }

                        auto const made = window->ChordsPaneOf(kind);

                        if (!made || made->Generation != generation || !made->Root)
                        {
                            return;
                        }

                        made->Signature.clear();

                        if (kind == ChordsPaneKind::Key)
                        {
                            window->BuildKeyContent();
                            window->UpdateKeyPane(true);
                        }
                        else
                        {
                            window->BuildChordsContent();
                            window->UpdateChordsPane(true);
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to restyle the Chords window.")
                });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to restyle the Chords window.")
    }

    namespace
    {
        // The one chord or key change selected on the row, and where it starts; NoChord otherwise.
        std::pair<seq::ChordsShows, int64_t> RowPick(_In_opt_ seq::HarmonyTrack const* harmony, _In_ std::vector<size_t> const& chords, _In_ size_t key)
        {
            auto const target = seq::ChordsTargetFor(harmony, chords, key);

            if (target.Shows == seq::ChordsShows::Chord)
            {
                return { target.Shows, harmony->Chords[target.Index].Tick };
            }

            if (target.Shows == seq::ChordsShows::Key)
            {
                return { target.Shows, harmony->Keys[target.Index].Tick };
            }

            return { seq::ChordsShows::NoChord, -1 };
        }
    }

    seq::CommandResult MainWindow::OpenChordsPane() noexcept
    {
        return OpenHarmonyPane(ChordsPaneKind::Chords);
    }

    seq::CommandResult MainWindow::OpenKeyPane() noexcept
    {
        return OpenHarmonyPane(ChordsPaneKind::Key);
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::OpenHarmonyPane(ChordsPaneKind kind) noexcept
    {
        try
        {
            std::wstring const id{ kind == ChordsPaneKind::Key ? KeyPaneId : ChordsPaneId };
            std::wstring const other{ kind == ChordsPaneKind::Key ? ChordsPaneId : KeyPaneId };

            // The window asked for stays in front until the row's selection moves.
            m_harmonyFront = RowPick(m_doc.Harmony ? &*m_doc.Harmony : nullptr, SelectedChordIndices(), m_selectedKey);

            // With neither open, both open together as tabs, Chords first.
            auto const result = IsShellPaneOpen(id) || IsShellPaneOpen(other) ? OpenShellPane(id) : OpenShellPanesTogether(ChordsPaneId, KeyPaneId, id);
            QueueChordsPaneUpdate(true);
            return result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the Chords or Key window.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Opening the Chords or Key window threw.");
    }

    void MainWindow::BringHarmonyPaneForward() noexcept
    {
        try
        {
            auto const pick = RowPick(m_doc.Harmony ? &*m_doc.Harmony : nullptr, SelectedChordIndices(), m_selectedKey);

            if (std::exchange(m_harmonyFront, pick) == pick || (pick.first != seq::ChordsShows::Chord && pick.first != seq::ChordsShows::Key))
            {
                return;
            }

            // Only when they're tabs together: another pane in front somewhere else stays there.
            if (pick.first == seq::ChordsShows::Key)
            {
                BringShellTabForward(KeyPaneId, ChordsPaneId);
            }
            else
            {
                BringShellTabForward(ChordsPaneId, KeyPaneId);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the Chords or Key window to the front.")
    }

    // ---------------------------------------------------------------- the top

    // The card at the top: where you are, the name, four labeled fields that never move, and More.
    // A chord in the Chords window; a key change, with two of the fields, in the Key window.
    _Use_decl_annotations_
    void MainWindow::BuildChordsCard(ChordsPane& pane)
    {
        auto const& palette = m_palette;
        auto const kind = pane.Kind;
        auto const subtle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();

        controls::Grid card{};
        card.ColumnSpacing(14);
        AddColumn(card, 64);
        AddColumn(card, 148);
        AddColumn(card, -1);
        AddColumn(card, 30);

        controls::StackPanel step{};
        step.Spacing(5);
        step.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        step.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::StackPanel nav{};
        nav.Orientation(controls::Orientation::Horizontal);
        nav.Spacing(2);

        auto const navButton = [&](wchar_t const* glyph, bool forward)
        {
            controls::Button button{};
            button.Width(28);
            button.Height(28);
            button.MinWidth(0);
            button.MinHeight(0);
            button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
            controls::FontIcon arrow{};
            arrow.Glyph(glyph);
            arrow.FontSize(11);
            button.Content(arrow);
            button.Click([handler = ChordsHandler([forward, kind](MainWindow& window)
            {
                if (kind == ChordsPaneKind::Key) { window.StepKeyPane(forward); }
                else { window.StepChordsPane(forward); }
            }, kind)](auto&&, auto&&) { handler(); });
            nav.Children().Append(button);
            return button;
        };

        pane.Previous = navButton(L"\uE76B", false);
        pane.Next = navButton(L"\uE76C", true);
        step.Children().Append(nav);

        pane.Count = controls::TextBlock{};
        pane.Count.FontSize(11);
        pane.Count.Foreground(media::SolidColorBrush{ palette.Text3 });
        pane.Count.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        pane.Count.TextAlignment(xaml::TextAlignment::Center);
        pane.Count.TextWrapping(xaml::TextWrapping::Wrap);
        pane.Count.MaxWidth(64);
        step.Children().Append(pane.Count);
        Place(card, step, 0, 0);

        // The name, large, with its numeral under it. A long name gets smaller to fit; it never
        // wraps or pushes the fields over.
        controls::Border nameColumn{};
        nameColumn.BorderBrush(media::SolidColorBrush{ palette.Divider });
        nameColumn.BorderThickness(xaml::Thickness{ 1, 0, 0, 0 });
        nameColumn.Padding(xaml::Thickness{ 14, 0, 0, 0 });

        controls::StackPanel naming{};
        naming.Spacing(4);
        naming.VerticalAlignment(xaml::VerticalAlignment::Center);

        pane.Name = controls::TextBlock{};
        pane.Name.FontSize(30);
        pane.Name.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
        pane.Name.TextWrapping(xaml::TextWrapping::NoWrap);

        controls::Viewbox fit{};
        fit.Stretch(media::Stretch::Uniform);
        fit.StretchDirection(controls::StretchDirection::DownOnly);
        fit.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        fit.Height(36);
        fit.Child(pane.Name);
        naming.Children().Append(fit);

        pane.Numeral = controls::TextBlock{};
        pane.Numeral.FontSize(13);
        pane.Numeral.Height(18);
        pane.Numeral.Foreground(media::SolidColorBrush{ palette.Text2 });
        pane.Numeral.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        naming.Children().Append(pane.Numeral);
        nameColumn.Child(naming);
        Place(card, nameColumn, 0, 1);

        controls::Border fieldsColumn{};
        fieldsColumn.BorderBrush(media::SolidColorBrush{ palette.Divider });
        fieldsColumn.BorderThickness(xaml::Thickness{ 1, 0, 0, 0 });
        fieldsColumn.Padding(xaml::Thickness{ 14, 0, 0, 0 });

        controls::Grid fields{};
        fields.ColumnSpacing(8);
        fields.RowSpacing(8);
        fields.VerticalAlignment(xaml::VerticalAlignment::Center);
        AddColumn(fields, 58);
        AddColumn(fields, 128);
        AddColumn(fields, 56);
        AddColumn(fields, -1);
        AddRow(fields, 22);
        AddRow(fields, 22);

        for (size_t i = 0; i < pane.Labels.size(); ++i)
        {
            controls::TextBlock label{};
            label.FontSize(11);
            label.Foreground(media::SolidColorBrush{ palette.Text3 });
            label.VerticalAlignment(xaml::VerticalAlignment::Center);
            pane.Labels[i] = label;
            Place(fields, label, static_cast<int32_t>(i / 2), static_cast<int32_t>((i % 2) * 2));
        }

        auto const value = [&palette]()
        {
            controls::TextBlock block{};
            block.FontSize(12);
            block.Foreground(media::SolidColorBrush{ palette.Text });
            block.VerticalAlignment(xaml::VerticalAlignment::Center);
            block.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            block.TextWrapping(xaml::TextWrapping::NoWrap);
            return block;
        };

        // What the chord does, with its shape and color as well as the word.
        pane.FunctionBadge = controls::Border{};
        pane.FunctionBadge.Height(20);
        pane.FunctionBadge.Padding(xaml::Thickness{ 7, 0, 7, 0 });
        pane.FunctionBadge.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(10));
        pane.FunctionBadge.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
        pane.FunctionBadge.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        pane.FunctionBadge.VerticalAlignment(xaml::VerticalAlignment::Center);
        pane.FunctionText = value();
        pane.FunctionText.FontSize(11);
        pane.FunctionBadge.Child(pane.FunctionText);
        Place(fields, pane.FunctionBadge, 0, 1);

        pane.KeyPositionText = value();
        Place(fields, pane.KeyPositionText, 0, 1);

        pane.PositionText = value();
        Place(fields, pane.PositionText, 0, 3);

        pane.NotesText = value();
        Place(fields, pane.NotesText, 1, 1);

        pane.SignatureText = value();
        Place(fields, pane.SignatureText, 1, 1);

        // The key at this chord. It brings the Key window, which shows it, to the front.
        pane.KeyLink = controls::HyperlinkButton{};
        pane.KeyLink.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        pane.KeyLink.MinHeight(0);
        pane.KeyLink.VerticalAlignment(xaml::VerticalAlignment::Center);
        pane.KeyLinkText = value();
        pane.KeyLinkText.Foreground(media::SolidColorBrush{ palette.Accent });
        pane.KeyLink.Content(pane.KeyLinkText);
        controls::ToolTipService::SetToolTip(pane.KeyLink, winrt::box_value(res::GetString(L"ChordsKeyLinkHelp")));
        automation::AutomationProperties::SetHelpText(pane.KeyLink, res::GetString(L"ChordsKeyLinkHelp"));
        pane.KeyLink.Click([handler = ChordsHandler([](MainWindow& window) { window.OpenKeyPane(); }, kind)](auto&&, auto&&) { handler(); });
        Place(fields, pane.KeyLink, 1, 3);

        fieldsColumn.Child(fields);
        Place(card, fieldsColumn, 0, 2);

        // More: delete, split and Follow playback, built each time it opens so it fits what's shown.
        pane.More = controls::Button{};
        pane.More.Style(subtle);
        pane.More.Width(30);
        pane.More.MinWidth(0);
        pane.More.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        pane.More.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::FontIcon dots{};
        dots.Glyph(L"\uE712");
        dots.FontSize(12);
        pane.More.Content(dots);
        automation::AutomationProperties::SetName(pane.More, res::GetString(L"ChordsMore"));
        controls::ToolTipService::SetToolTip(pane.More, winrt::box_value(res::GetString(L"ChordsMore")));

        controls::MenuFlyout menu{};
        menu.Opening([weak = get_weak(), kind, generation = pane.Generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto const window = weak.get();
                auto const flyout = sender.as<controls::MenuFlyout>();
                flyout.Items().Clear();

                if (!window || window->m_closing || !window->ChordsPaneOf(kind) || window->ChordsPaneOf(kind)->Generation != generation)
                {
                    return;
                }

                auto const add = [&flyout, &window, kind](wchar_t const* textKey, wchar_t const* glyph, std::function<void(MainWindow&)> action, bool enabled)
                {
                    controls::MenuFlyoutItem item{};
                    item.Text(res::GetString(textKey));
                    controls::FontIcon icon{};
                    icon.Glyph(glyph);
                    item.Icon(icon);
                    item.IsEnabled(enabled);
                    item.Click([handler = window->ChordsHandler(std::move(action), kind)](auto&&, auto&&) { handler(); });
                    flyout.Items().Append(item);
                };

                if (kind == ChordsPaneKind::Key)
                {
                    if (window->KeyPaneTarget().Shows == seq::ChordsShows::Key)
                    {
                        add(L"MenuDeleteKey", L"\uE74D", [](MainWindow& w) { w.DeleteKeyFromPane(); }, true);
                    }
                    else
                    {
                        add(L"MenuAddKey", L"\uE710", [](MainWindow& w) { w.AddKeyAt(0); }, window->KeyPaneTarget().Shows == seq::ChordsShows::NoKey);
                    }

                    return;
                }

                auto const target = window->ChordsPaneTarget();

                if (target.Shows == seq::ChordsShows::Chord)
                {
                    auto const& chord = window->m_doc.Harmony->Chords[target.Index];
                    add(L"MenuDeleteChord", L"\uE74D", [](MainWindow& w) { w.DeleteFromChordsPane(); }, true);
                    add(L"ChordsSplitChord", L"\uE8C6", [](MainWindow& w) { w.SplitChordFromPane(); }, chord.Length >= 2 * seq::TicksPerQuarterNote);
                    flyout.Items().Append(controls::MenuFlyoutSeparator{});
                }

                controls::ToggleMenuFlyoutItem follow{};
                follow.Text(res::GetString(L"ChordsFollowPlayback"));
                follow.IsChecked(window->m_chordsFollowPlayback);
                controls::ToolTipService::SetToolTip(follow, winrt::box_value(res::GetString(L"ChordsFollowPlaybackHelp")));
                follow.Click([handler = window->ChordsHandler([](MainWindow& w)
                {
                    w.m_chordsFollowPlayback = !w.m_chordsFollowPlayback;
                    seq::AppSettings::Current().WriteNamedValue(ChordsFollowSetting, w.m_chordsFollowPlayback ? 1 : 0);
                    w.InvalidateArrange();
                })](auto&&, auto&&) { handler(); });
                flyout.Items().Append(follow);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to fill the Chords window's More menu.")
        });
        pane.More.Flyout(menu);
        Place(card, pane.More, 0, 3);

        auto cardBox = Box(palette, card);
        cardBox.Padding(xaml::Thickness{ 12, 10, 8, 10 });
        pane.Top.Children().Append(cardBox);
    }

    void MainWindow::BuildChordsTop()
    {
        auto const pane = m_chords;
        auto const& palette = m_palette;
        auto const small = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();
        auto const smallToggle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallToggleStyle")).as<xaml::Style>();

        BuildChordsCard(*pane);


        // ---- Entry, for a chord you already know, and Preview, for hearing ----
        pane->Groups = controls::Grid{};
        pane->Groups.ColumnSpacing(10);
        pane->Groups.Margin(xaml::Thickness{ 0, 10, 0, 0 });
        AddColumn(pane->Groups, -1);
        AddColumn(pane->Groups, 0);

        controls::StackPanel entry{};
        entry.Spacing(6);
        entry.Children().Append(Caption(palette, res::GetString(L"ChordsEntryCaption")));

        auto const makeToggle = [&](wchar_t const* glyph, wchar_t const* nameKey, wchar_t const* helpKey, bool on)
        {
            primitives::ToggleButton button{};
            button.Style(smallToggle);
            button.VerticalAlignment(xaml::VerticalAlignment::Center);
            button.Content(GlyphAndText(glyph, res::GetString(nameKey)));
            button.IsChecked(on);
            automation::AutomationProperties::SetName(button, res::GetString(nameKey));
            automation::AutomationProperties::SetHelpText(button, res::GetString(helpKey));
            controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(helpKey)));
            return button;
        };

        controls::StackPanel entryRow{};
        entryRow.Orientation(controls::Orientation::Horizontal);
        entryRow.Spacing(6);

        pane->TypeBox = controls::TextBox{};
        pane->TypeBox.Width(170);
        pane->TypeBox.VerticalAlignment(xaml::VerticalAlignment::Center);
        pane->TypeBox.PlaceholderText(res::GetString(L"ChordsTypeBoxPlaceholder"));
        pane->TypeBox.IsSpellCheckEnabled(false);
        pane->TypeBox.IsTextPredictionEnabled(false);
        automation::AutomationProperties::SetAutomationId(pane->TypeBox, L"ChordsTypeBox");
        automation::AutomationProperties::SetName(pane->TypeBox, res::GetString(L"ChordsTypeBoxName"));
        automation::AutomationProperties::SetHelpText(pane->TypeBox, res::GetString(L"ChordsTypeBoxHelp"));
        pane->TypeBox.TextChanged([handler = ChordsHandler([](MainWindow& window) { window.ReadChordsTypeBox(); })](auto&&, auto&&) { handler(); });
        pane->TypeBox.KeyDown([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                auto const window = weak.get();

                if (window && !window->m_closing && window->m_chords && window->m_chords->Generation == generation && args.Key() == VirtualKey::Enter)
                {
                    window->UseChordsTypeBox();
                    args.Handled(true);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to use the chord typed in the Chords window.")
        });
        entryRow.Children().Append(pane->TypeBox);

        // A chord played on a MIDI keyboard is named in the type box.
        pane->MidiInput = makeToggle(L"\uE765", L"ChordsMidiInput", L"ChordsMidiInputHelp", pane->MidiInputOn);
        automation::AutomationProperties::SetAutomationId(pane->MidiInput, L"ChordsMidiInput");
        pane->MidiInput.Click([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const window = weak.get(); window && !window->m_closing && window->m_chords && window->m_chords->Generation == generation)
                {
                    window->m_chords->MidiInputOn = IsChecked(sender.as<primitives::ToggleButton>());

                    if (window->m_chords->MidiInputOn)
                    {
                        window->StartChordListen();
                    }
                    else
                    {
                        window->StopChordListen();
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change MIDI input in the Chords window.")
        });
        entryRow.Children().Append(pane->MidiInput);

        // Each pick moves on to the next chord.
        pane->StepEntry = makeToggle(L"\uE72A", L"ChordsStepEntry", L"ChordsStepEntryHelp", pane->StepEntryOn);
        automation::AutomationProperties::SetAutomationId(pane->StepEntry, L"ChordsStepEntry");
        pane->StepEntry.Click([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const window = weak.get(); window && !window->m_closing && window->m_chords && window->m_chords->Generation == generation)
                {
                    window->m_chords->StepEntryOn = IsChecked(sender.as<primitives::ToggleButton>());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change Step entry in the Chords window.")
        });
        entryRow.Children().Append(pane->StepEntry);
        entry.Children().Append(entryRow);

        // What was read. The line always has room, so nothing jumps when it appears.
        controls::StackPanel reading{};
        reading.Orientation(controls::Orientation::Horizontal);
        reading.Spacing(6);
        reading.Height(18);

        pane->ReadingIcon = controls::FontIcon{};
        pane->ReadingIcon.FontSize(11);
        pane->ReadingIcon.VerticalAlignment(xaml::VerticalAlignment::Center);
        reading.Children().Append(pane->ReadingIcon);

        pane->Reading = Line(palette);
        automation::AutomationProperties::SetLiveSetting(pane->Reading, automation::Peers::AutomationLiveSetting::Polite);
        reading.Children().Append(pane->Reading);

        pane->UseNearest = controls::HyperlinkButton{};
        pane->UseNearest.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        pane->UseNearest.MinHeight(0);
        pane->UseNearest.FontSize(11);
        pane->UseNearest.VerticalAlignment(xaml::VerticalAlignment::Center);
        pane->UseNearest.Visibility(xaml::Visibility::Collapsed);
        pane->UseNearest.Click([handler = ChordsHandler([](MainWindow& window)
        {
            if (auto const nearest = window.m_chords->Nearest)
            {
                window.UseChordFromPane(nearest->Chord, nearest->NoChord);
            }
        })](auto&&, auto&&) { handler(); });
        reading.Children().Append(pane->UseNearest);

        // Other names for a chord played with MIDI input.
        pane->Offers = controls::StackPanel{};
        pane->Offers.Orientation(controls::Orientation::Horizontal);
        pane->Offers.Spacing(6);
        pane->Offers.VerticalAlignment(xaml::VerticalAlignment::Center);
        reading.Children().Append(pane->Offers);
        entry.Children().Append(reading);

        auto entryBox = Box(palette, entry);
        Place(pane->Groups, entryBox, 0, 0);

        controls::StackPanel preview{};
        preview.Spacing(6);
        controls::Grid previewHeader{};
        AddColumn(previewHeader, -1);
        AddColumn(previewHeader, 0);
        previewHeader.ColumnSpacing(8);
        Place(previewHeader, Caption(palette, res::GetString(L"ChordsPreviewCaption")), 0, 0);
        auto const smooth = makeToggle(L"\uE8AB", L"NoteMenuSmoothLeading", L"ChordsSmoothHelp", pane->SmoothVoiceLeading);
        automation::AutomationProperties::SetAutomationId(smooth, L"ChordsSmoothLeading");
        smooth.Click([handler = ChordsHandler([button = winrt::make_weak(smooth)](MainWindow& window)
        {
            if (auto const toggle = button.get())
            {
                window.StopChordsPreview();
                window.m_chords->SmoothVoiceLeading = IsChecked(toggle);
                seq::AppSettings::Current().WriteNamedValue(ChordsSmoothSetting, window.m_chords->SmoothVoiceLeading ? 1 : 0);
            }
        })](auto&&, auto&&) { handler(); });
        Place(previewHeader, smooth, 0, 1);
        preview.Children().Append(previewHeader);

        controls::StackPanel previewButtons{};
        previewButtons.Orientation(controls::Orientation::Horizontal);
        previewButtons.Spacing(6);
        previewButtons.Height(32);

        pane->Play = controls::Button{};
        pane->Play.Style(small);
        pane->Play.VerticalAlignment(xaml::VerticalAlignment::Center);
        pane->Play.Content(GlyphAndText(L"\uE768", res::GetString(L"ChordsPlay")));
        automation::AutomationProperties::SetName(pane->Play, res::GetString(L"ChordsPlay"));
        automation::AutomationProperties::SetHelpText(pane->Play, res::GetString(L"ChordsPlayHelp"));
        controls::ToolTipService::SetToolTip(pane->Play, winrt::box_value(res::GetString(L"ChordsPlayHelp")));
        pane->Play.Click([handler = ChordsHandler([](MainWindow& window)
        {
            if (auto const chord = window.ChordsPaneChord(); chord && window.ChordsPaneTarget().Shows == seq::ChordsShows::Chord)
            {
                window.HearChord(*chord);
            }
        })](auto&&, auto&&) { handler(); });
        previewButtons.Children().Append(pane->Play);

        auto const toggle = [&](wchar_t const* glyph, wchar_t const* nameKey, wchar_t const* helpKey, bool on)
        {
            auto button = makeToggle(glyph, nameKey, helpKey, on);
            previewButtons.Children().Append(button);
            return button;
        };

        pane->OnHover = toggle(L"\uE767", L"ChordsOnHover", L"PlayChordsOnHoverHelp", seq::AppSettings::Current().PlayChordsOnHover());
        pane->OnHover.Click([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const window = weak.get(); window && window->m_chords && window->m_chords->Generation == generation)
                {
                    seq::AppSettings::Current().PlayChordsOnHover(IsChecked(sender.as<primitives::ToggleButton>()));
                    window->PointAtChord(std::nullopt);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change Play chords on hover.")
        });

        pane->InContext = toggle(L"\uE8FD", L"ChordsInContext", L"ChordsInContextHelp", pane->PlayInContext);
        pane->InContext.Click([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const window = weak.get(); window && window->m_chords && window->m_chords->Generation == generation)
                {
                    window->m_chords->PlayInContext = IsChecked(sender.as<primitives::ToggleButton>());
                    seq::AppSettings::Current().WriteNamedValue(ChordsInContextSetting, window->m_chords->PlayInContext ? 1 : 0);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change In context.")
        });
        preview.Children().Append(previewButtons);

        pane->PlaysOn = Line(palette);
        pane->PlaysOn.MaxWidth(300);
        preview.Children().Append(pane->PlaysOn);

        auto previewBox = Box(palette, preview);
        Place(pane->Groups, previewBox, 0, 1);
        pane->Top.Children().Append(pane->Groups);
    }

    void MainWindow::BuildChordsPads()
    {
        auto const pane = m_chords;
        auto const& palette = m_palette;

        pane->PadsSection = controls::Grid{};
        pane->PadsSection.Margin(xaml::Thickness{ 0, 12, 0, 0 });
        pane->PadsSection.RowSpacing(8);
        AddRow(pane->PadsSection, 0);
        AddRow(pane->PadsSection, 0);

        // The heading, then Triads or Sevenths and Theory terms on the right.
        controls::Grid head{};
        head.ColumnSpacing(8);
        AddColumn(head, 0);
        AddColumn(head, 0);
        AddColumn(head, -1);
        AddColumn(head, 0);
        AddColumn(head, 0);
        AddColumn(head, 0);
        AddColumn(head, 0);

        pane->PadsHeading = SectionHead(palette, {});
        Place(head, pane->PadsHeading, 0, 0);

        auto hint = SectionHead(palette, res::GetString(L"ChordsPadsHint"));
        hint.FontWeight(winrt::Windows::UI::Text::FontWeight{ 400 });
        hint.Foreground(media::SolidColorBrush{ palette.Text3 });
        Place(head, hint, 0, 1);

        controls::Border segments{};
        segments.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
        segments.Background(media::SolidColorBrush{ seq::WithAlpha(palette.Text, 0.05) });
        segments.Padding(xaml::Thickness{ 2, 2, 2, 2 });
        controls::StackPanel segmentRow{};
        segmentRow.Orientation(controls::Orientation::Horizontal);
        segmentRow.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        segmentRow.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
        automation::AutomationProperties::SetName(segmentRow, res::GetString(L"ChordsTriadsOrSevenths"));

        auto const segment = ResourceRoot().Resources().Lookup(winrt::box_value(L"SegmentStyle")).as<xaml::Style>();
        auto const group = winrt::hstring{ std::format(L"chords-sevenths-{}", pane->Generation) };

        for (auto const sevenths : { false, true })
        {
            controls::RadioButton choice{};
            choice.Style(segment);
            choice.GroupName(group);
            choice.Content(winrt::box_value(res::GetString(sevenths ? L"ChordsSevenths" : L"ChordsTriads")));
            choice.IsChecked(pane->UseSevenths == sevenths);
            automation::AutomationProperties::SetName(choice, res::GetString(sevenths ? L"ChordsSevenths" : L"ChordsTriads"));
            choice.Checked([handler = ChordsHandler([sevenths](MainWindow& window)
            {
                if (window.m_chords->UseSevenths != sevenths)
                {
                    window.m_chords->UseSevenths = sevenths;
                    seq::AppSettings::Current().WriteNamedValue(ChordsSeventhsSetting, sevenths ? 1 : 0);
                    window.UpdateChordsPads();

                    // The Map suggests the key's seventh chords too.
                    if (window.m_chords->View == ChordsView::Map)
                    {
                        window.ShowChordsView(ChordsPaneKind::Chords);
                    }
                }
            })](auto&&, auto&&) { handler(); });
            (sevenths ? pane->Sevenths : pane->Triads) = choice;
            segmentRow.Children().Append(choice);
        }

        segments.Child(segmentRow);
        Place(head, segments, 0, 3);

        controls::Border divider{};
        divider.Width(1);
        divider.Height(16);
        divider.Margin(xaml::Thickness{ 4, 0, 4, 0 });
        divider.Background(media::SolidColorBrush{ palette.Divider });
        Place(head, divider, 0, 4);

        // A switch rather than a button: it's a lasting setting, the same one as in Settings.
        auto terms = SectionHead(palette, res::GetString(L"ChordTheoryTermsName"));
        terms.FontWeight(winrt::Windows::UI::Text::FontWeight{ 400 });
        Place(head, terms, 0, 5);

        pane->TheoryTerms = controls::ToggleSwitch{};
        pane->TheoryTerms.MinWidth(0);
        pane->TheoryTerms.OnContent(winrt::box_value(winrt::hstring{}));
        pane->TheoryTerms.OffContent(winrt::box_value(winrt::hstring{}));
        pane->TheoryTerms.IsOn(seq::AppSettings::Current().ChordTheoryTerms());
        pane->TheoryTerms.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetName(pane->TheoryTerms, res::GetString(L"ChordTheoryTermsName"));
        automation::AutomationProperties::SetHelpText(pane->TheoryTerms, res::GetString(L"ChordTheoryTermsHelp"));
        controls::ToolTipService::SetToolTip(pane->TheoryTerms, winrt::box_value(res::GetString(L"ChordTheoryTermsHelp")));
        pane->TheoryTerms.Toggled([handler = ChordsHandler([](MainWindow& window)
        {
            auto const on = window.m_chords->TheoryTerms.IsOn();
            auto& settings = seq::AppSettings::Current();

            if (settings.ChordTheoryTerms() != on)
            {
                settings.ChordTheoryTerms(on);
                window.QueueChordsPaneUpdate(true);
            }
        })](auto&&, auto&&) { handler(); });
        Place(head, pane->TheoryTerms, 0, 6);
        Place(pane->PadsSection, head, 0, 0);

        // The seven chords of the key, as large pads. The tint, the selection and the playing
        // ring are drawn inside the button, so the button's own pointer-over look still shows.
        pane->PadGrid = controls::Grid{};
        pane->PadGrid.Height(66);
        pane->PadGrid.ColumnSpacing(6);
        pane->PadGrid.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        pane->PadGrid.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
        EvenColumns(pane->PadGrid, pane->Pads.size());

        for (size_t i = 0; i < pane->Pads.size(); ++i)
        {
            auto& pad = pane->Pads[i];
            pad.Button = controls::Button{};
            pad.Button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            pad.Button.VerticalAlignment(xaml::VerticalAlignment::Stretch);
            pad.Button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
            pad.Button.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
            pad.Button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
            pad.Button.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
            automation::AutomationProperties::SetAutomationId(pad.Button, winrt::hstring{ std::format(L"ChordsPad{}", i + 1) });
            automation::AutomationProperties::SetPositionInSet(pad.Button, static_cast<int32_t>(i) + 1);
            automation::AutomationProperties::SetSizeOfSet(pad.Button, static_cast<int32_t>(pane->Pads.size()));

            pad.Ring = controls::Border{};
            pad.Ring.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
            pad.Ring.BorderThickness(xaml::ThicknessHelper::FromUniformLength(2));
            pad.Ring.BorderBrush(media::SolidColorBrush{ seq::Rgba(0, 0, 0, 0) });

            pad.Face = controls::Border{};
            pad.Face.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));

            controls::Grid face{};

            controls::TextBlock number{};
            number.Text(winrt::to_hstring(i + 1));
            number.FontSize(9);
            number.Margin(xaml::Thickness{ 5, 3, 0, 0 });
            number.Foreground(media::SolidColorBrush{ palette.Text3 });
            number.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            number.VerticalAlignment(xaml::VerticalAlignment::Top);
            face.Children().Append(number);

            controls::StackPanel words{};
            words.Spacing(1);
            words.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            words.VerticalAlignment(xaml::VerticalAlignment::Center);

            pad.Name = controls::TextBlock{};
            pad.Name.FontSize(16);
            pad.Name.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
            pad.Name.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            words.Children().Append(pad.Name);

            pad.Numeral = controls::TextBlock{};
            pad.Numeral.FontSize(11);
            pad.Numeral.Foreground(media::SolidColorBrush{ palette.Text3 });
            pad.Numeral.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            words.Children().Append(pad.Numeral);

            pad.Function = controls::TextBlock{};
            pad.Function.FontSize(10);
            pad.Function.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            words.Children().Append(pad.Function);
            face.Children().Append(words);

            pad.Face.Child(face);
            pad.Ring.Child(pad.Face);
            pad.Button.Content(pad.Ring);

            pad.Button.Click([handler = ChordsHandler([i](MainWindow& window) { window.UseChordsPad(i); })](auto&&, auto&&) { handler(); });
            WireChordHearing(pad.Button, [weak = get_weak(), i]() -> std::optional<seq::ChordEvent>
            {
                auto const window = weak.get();
                return window && window->m_chords ? window->m_chords->Pads[i].Chord : std::nullopt;
            });

            controls::Grid::SetColumn(pad.Button, static_cast<int32_t>(i));
            pane->PadGrid.Children().Append(pad.Button);
        }

        Place(pane->PadsSection, pane->PadGrid, 1, 0);

        // With no key on the row, there are no chords in the key to show.
        pane->NoKey = controls::StackPanel{};
        pane->NoKey.Orientation(controls::Orientation::Horizontal);
        pane->NoKey.Spacing(10);
        pane->NoKey.Visibility(xaml::Visibility::Collapsed);
        auto noKeyText = Hint(palette, res::GetString(L"ChordSuggestNoKey"));
        noKeyText.VerticalAlignment(xaml::VerticalAlignment::Center);
        pane->NoKey.Children().Append(noKeyText);
        controls::Button addKey{};
        addKey.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
        addKey.Content(winrt::box_value(res::GetString(L"MenuAddKey")));
        addKey.Click([handler = ChordsHandler([](MainWindow& window) { window.AddKeyAt(0); })](auto&&, auto&&) { handler(); });
        pane->NoKey.Children().Append(addKey);
        Place(pane->PadsSection, pane->NoKey, 1, 0);

        pane->Top.Children().Append(pane->PadsSection);
    }

    // ---------------------------------------------------------------- following the row

    _Use_decl_annotations_
    void MainWindow::QueueChordsPaneUpdate(bool rebuild) noexcept
    {
        try
        {
            for (auto const kind : { ChordsPaneKind::Chords, ChordsPaneKind::Key })
            {
                auto const& pane = ChordsPaneOf(kind);

                // A closed window, or a tab behind the other, catches up when it's loaded again.
                if (!pane || !pane->Root || m_closing || !pane->Root.IsLoaded())
                {
                    continue;
                }

                pane->RebuildQueued = pane->RebuildQueued || rebuild;

                if (pane->UpdateQueued)
                {
                    continue;
                }

                pane->UpdateQueued = true;
                auto const queued = DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                    [weak = get_weak(), kind, generation = pane->Generation]()
                    {
                        try
                        {
                            auto const window = weak.get();

                            if (!window || window->m_closing)
                            {
                                return;
                            }

                            auto const made = window->ChordsPaneOf(kind);

                            if (!made || made->Generation != generation)
                            {
                                return;
                            }

                            made->UpdateQueued = false;
                            auto const again = std::exchange(made->RebuildQueued, false);

                            // Before the update, since it can put the other window in front instead.
                            window->BringHarmonyPaneForward();

                            if (kind == ChordsPaneKind::Key)
                            {
                                window->UpdateKeyPane(again);
                            }
                            else
                            {
                                window->UpdateChordsPane(again);
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to update the Chords window.")
                    });

                if (!queued)
                {
                    pane->UpdateQueued = false;
                }
            }
        }
        catch (...)
        {
        }
    }

    seq::ChordsTarget MainWindow::ChordsPaneTarget() const
    {
        auto const harmony = m_doc.Harmony ? &*m_doc.Harmony : nullptr;
        auto target = seq::ChordsTargetFor(harmony, SelectedChordIndices(), m_selectedKey);

        // A key change alone is the Key window's. Here it's where a picked chord goes.
        if (target.Shows == seq::ChordsShows::Key)
        {
            target = seq::ChordsTarget{ seq::ChordsShows::NoChord };
        }

        // Follow playback: while the song plays, the chord at the playhead, without touching the
        // selection.
        if (m_chordsFollowPlayback && m_shownLiveChordPlaying && m_chords && harmony != nullptr && m_chords->PlayingIndex &&
            (target.Shows == seq::ChordsShows::Chord || target.Shows == seq::ChordsShows::NoChord) &&
            *m_chords->PlayingIndex < harmony->Chords.size())
        {
            target = seq::ChordsTarget{ seq::ChordsShows::Chord, *m_chords->PlayingIndex, 1 };
        }

        return target;
    }

    seq::ChordsTarget MainWindow::KeyPaneTarget() const
    {
        auto const harmony = m_doc.Harmony ? &*m_doc.Harmony : nullptr;
        auto const chords = ChordsPaneTarget();

        // The Key window looks at the Chords window's chord, the selected key change, or the playhead.
        int64_t tick{ m_position };

        if (harmony != nullptr && chords.Shows == seq::ChordsShows::Chord)
        {
            tick = harmony->Chords[chords.Index].Tick;
        }
        else if (harmony != nullptr && m_selectedKey < harmony->Keys.size() && SelectedChordIndices().empty())
        {
            tick = harmony->Keys[m_selectedKey].Tick;
        }

        return seq::KeyTargetFor(harmony, SelectedChordIndices(), m_selectedKey, tick);
    }

    std::optional<seq::AddChordBlock> MainWindow::ChordPlaceholder() const
    {
        // A pick while following playback would change the playing chord instead of adding one.
        if (!m_doc.Harmony || m_harmonyDrag.Moved || (m_shownLiveChordPlaying && m_chordsFollowPlayback))
        {
            return std::nullopt;
        }

        return seq::AddChordBlockAfter(*m_doc.Harmony, m_barWidth, m_scrollX);
    }

    int64_t MainWindow::ChordsPanePlace() const
    {
        if (!m_doc.Harmony)
        {
            return 0;
        }

        auto const& harmony = *m_doc.Harmony;

        if (m_selectedKey < harmony.Keys.size() && SelectedChordIndices().empty())
        {
            return harmony.Keys[m_selectedKey].Tick;
        }

        // Right after the last chord, so a pick adds to the song instead of replacing a chord.
        int64_t end{ 0 };

        for (auto const& chord : harmony.Chords)
        {
            end = std::max(end, chord.Tick + chord.Length);
        }

        return end;
    }

    std::optional<seq::KeyChange> MainWindow::ChordsPaneKey() const
    {
        if (!m_doc.Harmony)
        {
            return std::nullopt;
        }

        auto const& harmony = *m_doc.Harmony;
        auto const target = ChordsPaneTarget();
        int64_t tick{ ChordsPanePlace() };

        switch (target.Shows)
        {
        case seq::ChordsShows::Chord:
            tick = harmony.Chords[target.Index].Tick;
            break;
        case seq::ChordsShows::NoChord:
            break;
        default:
            return std::nullopt;
        }

        if (auto const key = seq::KeyAt(harmony, tick); key != nullptr)
        {
            return *key;
        }

        return std::nullopt;
    }

    std::optional<seq::ChordEvent> MainWindow::ChordsPaneChord() const
    {
        if (!m_doc.Harmony)
        {
            return std::nullopt;
        }

        auto const target = ChordsPaneTarget();

        if (target.Shows == seq::ChordsShows::Chord)
        {
            return m_doc.Harmony->Chords[target.Index];
        }

        if (target.Shows != seq::ChordsShows::NoChord)
        {
            return std::nullopt;
        }

        // With no chord selected, the chord a pick would add: the key's tonic at the window's place.
        seq::ChordEvent chord{};
        chord.Tick = ChordsPanePlace();

        if (auto const key = ChordsPaneKey())
        {
            chord.Root = key->Root;
            chord.Type = seq::TonicChordType(key->Scale);
        }

        return chord;
    }

    _Use_decl_annotations_
    void MainWindow::UpdateChordsPane(bool rebuild) noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->Root || m_closing || !pane->Root.IsLoaded())
            {
                return;
            }

            auto const target = ChordsPaneTarget();
            auto const chord = ChordsPaneChord();
            auto const key = ChordsPaneKey();
            auto const& settings = seq::AppSettings::Current();

            // Everything the window shows, so an update that changes none of it does nothing.
            std::wstring signature = std::format(L"{}:{}:{}|{}:{}", static_cast<int>(target.Shows), target.Index, target.Count,
                m_doc.Harmony ? m_doc.Harmony->Chords.size() : 0, m_doc.Harmony ? m_doc.Harmony->Keys.size() : 0);

            if (chord && target.Shows == seq::ChordsShows::Chord)
            {
                signature += std::format(L"|c{}:{}:{}:{}:{}", chord->Tick, chord->Length, chord->Root, static_cast<int>(chord->Type), chord->Bass.value_or(0xFF));
            }
            else if (chord)
            {
                // No chord selected: the card shows the bar of the window's place, so only a new bar
                // matters.
                signature += std::format(L"|p{}:{}:{}", seq::ChordSpanOf(m_doc.Meter, ChordsPanePlace(), 0).Bar, chord->Root, static_cast<int>(chord->Type));
            }

            if (key)
            {
                signature += std::format(L"|k{}:{}:{}", key->Tick, key->Root, static_cast<int>(key->Scale));
            }

            // The chords either side, which the Map's suggestions follow from.
            {
                auto const place = ChordsMapPlace();
                auto const chordText = [](std::optional<midiapp::ChordSymbol> const& around)
                {
                    return around ? std::format(L"{}:{}:{}", around->Root, static_cast<int>(around->Type), around->Bass.value_or(0xFF)) : std::wstring{ L"-" };
                };

                signature += std::format(L"|n{}/{}", chordText(place.Previous), chordText(place.Next));
            }

            // The chords so far, which What fits reads.
            if (pane->View == ChordsView::Progressions)
            {
                signature += L"|s";

                for (auto const& soFar : ChordsSoFar())
                {
                    signature += std::format(L"{}:{}:{};", soFar.Root, static_cast<int>(soFar.Type), soFar.Bass.value_or(0xFF));
                }
            }

            for (auto const& meter : m_doc.Meter)
            {
                signature += std::format(L"|m{}:{}:{}", meter.Tick, meter.Numerator, meter.Denominator);
            }

            auto const output = DefaultOutput();
            signature += std::format(L"|t{}{}{}:{}:{}|{}", settings.ChordTheoryTerms() ? 1 : 0, settings.PlayChordsOnHover() ? 1 : 0,
                static_cast<uint32_t>(seq::CurrentNoteSpelling()), seq::CurrentCustomBlackKeys(), m_palette.Light ? 1 : 0, output.Name);

            if (!rebuild && signature == pane->Signature)
            {
                return;
            }

            auto const moved = !(target == pane->Target);
            pane->Signature = std::move(signature);
            pane->Target = target;

            UpdateChordsOverlay(*pane, target);
            UpdateChordsCard(*pane, target);

            auto const editsChord = target.Shows == seq::ChordsShows::Chord || target.Shows == seq::ChordsShows::NoChord;
            Show(pane->Groups, editsChord);
            Show(pane->PadsSection, editsChord);
            Show(pane->ViewBar, editsChord);
            UpdateChordsPads();
            ReadChordsTypeBox();

            SetText(pane->PlaysOn, output.IsEmpty() ? res::GetString(L"ChordsPlaysOnNone") :
                res::FormatString(L"ChordsPlaysOnFormat", output.Name.empty() ? output.Id : output.Name));

            if (pane->OnHover && IsChecked(pane->OnHover) != settings.PlayChordsOnHover())
            {
                pane->OnHover.IsChecked(settings.PlayChordsOnHover());
            }

            if (!target.Covered())
            {
                ShowChordsView(ChordsPaneKind::Chords);
            }

            // Following the row to another chord says the new one once.
            if (moved && editsChord && target.Shows == seq::ChordsShows::Chord)
            {
                auto const said = std::wstring{ pane->Name.Text() } + L", " + std::wstring{ pane->Numeral.Text() };

                if (said != pane->Announced)
                {
                    pane->Announced = said;
                    Announce(pane->Root, winrt::hstring{ said });
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the Chords window.")
    }

    _Use_decl_annotations_
    void MainWindow::UpdateKeyPane(bool rebuild) noexcept
    {
        try
        {
            auto const pane = m_keyPane;

            if (!pane || !pane->Root || m_closing || !pane->Root.IsLoaded())
            {
                return;
            }

            auto const target = KeyPaneTarget();
            auto const& settings = seq::AppSettings::Current();

            // Everything the window shows, so an update that changes none of it does nothing.
            std::wstring signature = std::format(L"{}:{}:{}|{}", static_cast<int>(target.Shows), target.Index, target.Count,
                m_doc.Harmony ? m_doc.Harmony->Keys.size() : 0);

            if (target.Shows == seq::ChordsShows::Key && m_doc.Harmony)
            {
                auto const& key = m_doc.Harmony->Keys[target.Index];
                auto const span = seq::KeySpanOf(*m_doc.Harmony, m_doc.Meter, target.Index);
                signature += std::format(L"|k{}:{}:{}|s{}:{}:{}", key.Tick, key.Root, static_cast<int>(key.Scale), span.Bar, span.UntilBar.value_or(0), span.Chords);
            }

            for (auto const& meter : m_doc.Meter)
            {
                signature += std::format(L"|m{}:{}:{}", meter.Tick, meter.Numerator, meter.Denominator);
            }

            signature += std::format(L"|t{}{}:{}", settings.ChordTheoryTerms() ? 1 : 0, static_cast<uint32_t>(seq::CurrentNoteSpelling()), m_palette.Light ? 1 : 0);

            if (!rebuild && signature == pane->Signature)
            {
                return;
            }

            auto const moved = !(target == pane->Target);
            pane->Signature = std::move(signature);
            pane->Target = target;

            UpdateChordsOverlay(*pane, target);
            UpdateChordsCard(*pane, target);

            if (!target.Covered())
            {
                ShowChordsView(ChordsPaneKind::Key);
            }

            // Following the row to another key change says the new one once.
            if (moved && target.Shows == seq::ChordsShows::Key)
            {
                auto const said = std::wstring{ pane->Name.Text() } + L", " + std::wstring{ pane->Numeral.Text() };

                if (said != pane->Announced)
                {
                    pane->Announced = said;
                    Announce(pane->Root, winrt::hstring{ said });
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the Key window.")
    }

    _Use_decl_annotations_
    void MainWindow::UpdateChordsOverlay(ChordsPane& pane, seq::ChordsTarget const& target)
    {
        auto const covered = target.Covered();
        if (covered && pane.Kind == ChordsPaneKind::Chords) { StopChordsPreview(); }

        pane.Body.IsEnabled(!covered);
        Show(pane.Overlay, covered);

        if (!covered)
        {
            pane.Announced.clear();
            return;
        }

        if (target.Shows == seq::ChordsShows::Several)
        {
            auto const withKey = m_doc.Harmony && m_selectedKey < m_doc.Harmony->Keys.size();
            SetText(pane.OverlayTitle, res::GetString(L"ChordsSeveralTitle"));
            SetText(pane.OverlayText, res::FormatString(withKey ? L"ChordsSeveralMixedFormat" : L"ChordsSeveralFormat", target.Count));
            SetText(pane.OverlayMore, res::GetString(L"ChordsSeveralMore"));
            Show(pane.OverlayMore, true);
            Show(pane.OverlayAction, false);
        }
        else
        {
            SetText(pane.OverlayTitle, res::GetString(L"ChordsNoRowTitle"));
            SetText(pane.OverlayText, res::GetString(pane.Kind == ChordsPaneKind::Key ? L"KeyNoRowText" : L"ChordsNoRowText"));
            Show(pane.OverlayMore, false);
            Show(pane.OverlayAction, true);
        }

        // Said once, not each time the selection grows.
        auto const said = std::wstring{ pane.OverlayTitle.Text() };

        if (said != pane.Announced)
        {
            pane.Announced = said;
            Announce(pane.Root, winrt::hstring{ said + L". " + std::wstring{ pane.OverlayText.Text() } });
        }
    }

    _Use_decl_annotations_
    void MainWindow::UpdateChordsCard(ChordsPane& pane, seq::ChordsTarget const& target)
    {
        auto const none = res::GetString(L"ChordsNone");
        auto const keyCard = pane.Kind == ChordsPaneKind::Key;
        auto const key = ChordsPaneKey();
        auto const keyPointer = key ? &*key : nullptr;
        auto const chords = m_doc.Harmony ? m_doc.Harmony->Chords.size() : 0;
        auto const keys = m_doc.Harmony ? m_doc.Harmony->Keys.size() : 0;
        auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
        auto const place = ChordsPanePlace();

        // Where you are, and whether there's anywhere to go.
        bool before{ false };
        bool after{ false };

        switch (target.Shows)
        {
        case seq::ChordsShows::Chord:
            SetText(pane.Count, res::FormatString(L"ChordsCountFormat", target.Index + 1, chords));
            before = target.Index > 0;
            after = target.Index + 1 < chords;
            break;
        case seq::ChordsShows::Key:
            SetText(pane.Count, res::FormatString(L"ChordsCountFormat", target.Index + 1, keys));
            before = target.Index > 0;
            after = target.Index + 1 < keys;
            break;
        case seq::ChordsShows::NoChord:
            SetText(pane.Count, chords == 0 ? res::GetString(L"ChordsCountNone") : res::FormatCount(L"ChordsCountTotalOne", L"ChordsCountTotalFormat", static_cast<uint32_t>(chords)));
            if (m_doc.Harmony)
            {
                for (auto const& chord : m_doc.Harmony->Chords)
                {
                    before = before || chord.Tick < place;
                    after = after || chord.Tick > place;
                }
            }
            break;
        case seq::ChordsShows::NoKey:
            SetText(pane.Count, res::GetString(L"KeyCountNone"));
            break;
        default:
            SetText(pane.Count, {});
            break;
        }

        pane.Previous.IsEnabled(before);
        pane.Next.IsEnabled(after);
        auto const what = keyCard ? L"Key" : L"";
        automation::AutomationProperties::SetName(pane.Previous, res::GetString(std::wstring{ L"ChordsPrevious" } + what));
        automation::AutomationProperties::SetName(pane.Next, res::GetString(std::wstring{ L"ChordsNext" } + what));
        controls::ToolTipService::SetToolTip(pane.Previous, winrt::box_value(res::GetString(std::wstring{ L"ChordsPrevious" } + what)));
        controls::ToolTipService::SetToolTip(pane.Next, winrt::box_value(res::GetString(std::wstring{ L"ChordsNext" } + what)));

        // The labels: Function, Position, Notes and Key for a chord; Position and Signature for a key.
        SetText(pane.Labels[0], res::GetString(keyCard ? L"ChordsPositionLabel" : L"ChordsFunctionLabel"));
        SetText(pane.Labels[1], res::GetString(L"ChordsPositionLabel"));
        SetText(pane.Labels[2], res::GetString(keyCard ? L"ChordsSignatureLabel" : L"ChordsNotesLabel"));
        SetText(pane.Labels[3], res::GetString(L"ChordsKeyLabel"));
        Show(pane.Labels[1], !keyCard);
        Show(pane.Labels[3], !keyCard);
        Show(pane.FunctionBadge, !keyCard);
        Show(pane.PositionText, !keyCard);
        Show(pane.NotesText, !keyCard);
        Show(pane.KeyLink, !keyCard);
        Show(pane.KeyPositionText, keyCard);
        Show(pane.SignatureText, keyCard);

        if (keyCard)
        {
            if (target.Shows == seq::ChordsShows::Key && m_doc.Harmony)
            {
                auto const& change = m_doc.Harmony->Keys[target.Index];
                auto const span = seq::KeySpanOf(*m_doc.Harmony, m_doc.Meter, target.Index);
                SetText(pane.Name, KeyDisplayName(change));
                SetText(pane.Numeral, res::GetString(L"ChordsKeyChange"));
                SetText(pane.KeyPositionText, res::FormatString(L"ChordsSpanFormat", res::FormatString(L"ChordsBarFormat", span.Bar),
                    span.UntilBar ? res::FormatString(L"ChordsKeyUntilFormat", *span.UntilBar) : res::GetString(L"ChordsKeyToEnd")));

                SetText(pane.SignatureText, KeySignatureWords(seq::MusicKeyOf(change)));
            }
            else
            {
                SetText(pane.Name, res::GetString(L"KeyNoKey"));
                SetText(pane.Numeral, {});
                SetText(pane.KeyPositionText, none);
                SetText(pane.SignatureText, none);
            }

            return;
        }

        auto const chord = target.Shows == seq::ChordsShows::Chord ? ChordsPaneChord() : std::nullopt;

        if (chord)
        {
            SetText(pane.Name, winrt::hstring{ seq::ChordName(*chord, keyPointer) });
            SetText(pane.Numeral, key ? winrt::hstring{ seq::RomanNumeral(*chord, *key) } : winrt::hstring{});

            auto const span = seq::ChordSpanOf(m_doc.Meter, chord->Tick, chord->Length);
            SetText(pane.PositionText, res::FormatString(L"ChordsSpanFormat", BarWords(span), LengthWords(span)));

            // The notes low to high, as they're heard, each once.
            std::wstring notes{};
            std::vector<uint8_t> named{};

            for (auto const number : seq::ChordNotes(*chord))
            {
                auto const pitchClass = static_cast<uint8_t>(number % 12);

                if (std::find(named.begin(), named.end(), pitchClass) == named.end())
                {
                    named.push_back(pitchClass);
                    notes += (notes.empty() ? L"" : L" ") + seq::SpellPitchClass(pitchClass, keyPointer);
                }
            }

            SetText(pane.NotesText, winrt::hstring{ notes });
        }
        else
        {
            SetText(pane.Name, res::GetString(L"ChordsNoChord"));
            SetText(pane.Numeral, {});
            SetText(pane.PositionText, BarWords(seq::ChordSpanOf(m_doc.Meter, place, 0)));
            SetText(pane.NotesText, none);
        }

        // What it does: shape, word and color, never color alone. High contrast drops the tint.
        if (chord && key)
        {
            auto const function = midiapp::FunctionOf(seq::ChordSymbolOf(*chord), seq::MusicKeyOf(*key)).Function;
            SetText(pane.FunctionText, winrt::hstring{ std::wstring{ FunctionShapes[static_cast<size_t>(function)] } + L" " + std::wstring{ ChordFunctionText(function) } });

            if (highContrast)
            {
                pane.FunctionBadge.Background(nullptr);
                pane.FunctionBadge.BorderBrush(media::SolidColorBrush{ m_palette.Text3 });
                pane.FunctionText.Foreground(media::SolidColorBrush{ m_palette.Text });
            }
            else
            {
                auto const color = FunctionColor(function, m_palette.Light);
                pane.FunctionBadge.Background(media::SolidColorBrush{ seq::WithAlpha(color, 0.12) });
                pane.FunctionBadge.BorderBrush(media::SolidColorBrush{ seq::WithAlpha(color, 0.55) });
                pane.FunctionText.Foreground(media::SolidColorBrush{ color });
            }
        }
        else
        {
            SetText(pane.FunctionText, none);
            pane.FunctionBadge.Background(nullptr);
            pane.FunctionBadge.BorderBrush(media::SolidColorBrush{ seq::Rgba(0, 0, 0, 0) });
            pane.FunctionBadge.Padding(xaml::Thickness{ 0, 0, 0, 0 });
            pane.FunctionText.Foreground(media::SolidColorBrush{ m_palette.Text });
        }

        if (chord && key)
        {
            pane.FunctionBadge.Padding(xaml::Thickness{ 7, 0, 7, 0 });
        }

        SetText(pane.KeyLinkText, key ? winrt::hstring{ std::wstring{ KeyDisplayName(*key) } + L" \u25BE" } : none);
        pane.KeyLink.IsEnabled(key.has_value());
        automation::AutomationProperties::SetName(pane.KeyLink, key ? KeyDisplayName(*key) : none);
    }

    void MainWindow::UpdateChordsPads()
    {
        auto const pane = m_chords;

        if (!pane || !pane->PadGrid)
        {
            return;
        }

        auto const key = ChordsPaneKey();
        auto const chord = ChordsPaneTarget().Shows == seq::ChordsShows::Chord ? ChordsPaneChord() : std::nullopt;
        auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
        auto const& settings = seq::AppSettings::Current();

        Show(pane->PadGrid, key.has_value());
        Show(pane->NoKey, !key.has_value());
        SetText(pane->PadsHeading, key ? res::FormatString(L"ChordsInKeyFormat", KeyDisplayName(*key)) : res::GetString(L"ChordsInKeyNoKey"));

        if (pane->TheoryTerms.IsOn() != settings.ChordTheoryTerms())
        {
            pane->TheoryTerms.IsOn(settings.ChordTheoryTerms());
        }

        if (!key)
        {
            for (auto& pad : pane->Pads) { pad.Chord.reset(); }
            return;
        }

        auto const inKey = midiapp::ChordsInKey(seq::MusicKeyOf(*key), pane->UseSevenths);
        std::optional<seq::ChordEvent> playing{};

        if (pane->PlayingIndex && m_doc.Harmony && *pane->PlayingIndex < m_doc.Harmony->Chords.size())
        {
            playing = m_doc.Harmony->Chords[*pane->PlayingIndex];
        }

        for (size_t i = 0; i < pane->Pads.size(); ++i)
        {
            auto& pad = pane->Pads[i];
            Show(pad.Button, i < inKey.size());

            if (i >= inKey.size())
            {
                pad.Chord.reset();
                continue;
            }

            seq::ChordEvent padChord{};
            padChord.Tick = chord ? chord->Tick : ChordsPanePlace();
            padChord.Length = chord ? chord->Length : padChord.Length;
            padChord.Root = inKey[i].Root;
            padChord.Type = inKey[i].Type;
            pad.Chord = padChord;

            auto const function = midiapp::FunctionOf(inKey[i], seq::MusicKeyOf(*key)).Function;
            auto const name = winrt::hstring{ seq::ChordName(padChord, &*key) };
            auto const numeral = winrt::hstring{ seq::RomanNumeral(padChord, *key) };
            auto const functionText = ChordFunctionText(function);
            SetText(pad.Name, name);
            SetText(pad.Numeral, numeral);
            SetText(pad.Function, winrt::hstring{ std::wstring{ FunctionShapes[static_cast<size_t>(function)] } + L" " + std::wstring{ functionText } });
            automation::AutomationProperties::SetName(pad.Button, res::FormatString(L"ChordsPadNameFormat", name, numeral, functionText));

            auto const selected = chord && chord->Root == padChord.Root && chord->Type == padChord.Type && !chord->Bass;
            auto const isPlaying = playing && playing->Root == padChord.Root && playing->Type == padChord.Type;
            auto const color = FunctionColor(function, m_palette.Light);

            pad.Function.Foreground(media::SolidColorBrush{ highContrast ? m_palette.Text2 : color });
            pad.Face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(selected ? 2 : 0));
            pad.Face.BorderBrush(media::SolidColorBrush{ m_palette.Accent });
            pad.Face.Background(highContrast ? nullptr : media::SolidColorBrush{ selected ? seq::WithAlpha(m_palette.Accent, 0.14) : seq::WithAlpha(color, 0.09) });
            pad.Ring.BorderBrush(media::SolidColorBrush{ isPlaying ? m_palette.Play : seq::Rgba(0, 0, 0, 0) });
        }
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::KeySignatureWords(midiapp::MusicKey const& key)
    {
        auto const accidentals = midiapp::KeySignatureAccidentals(key);

        if (!accidentals)
        {
            return res::GetString(L"ChordsNone");
        }

        auto const count = *accidentals;
        return count == 0 ? res::GetString(L"FifthsNoAccidentals") :
            count == 1 ? res::GetString(L"FifthsOneSharp") :
            count > 1 ? res::FormatString(L"FifthsSharps", count) :
            count == -1 ? res::GetString(L"FifthsOneFlat") : res::FormatString(L"FifthsFlats", -count);
    }

    // The wheel takes the width the window leaves beside it, and the height the window leaves
    // after everything else in the view, so the window doesn't scroll until the wheel is as small
    // as it gets. XAML rounds a size that falls between two device pixels when it lays it out,
    // and the rounded size changes the room measured next. A wheel that followed that exactly
    // flipped between two sizes until XAML gave up ("layout cycle detected"), which stops layout
    // in every window of the app. So the size is in whole device pixels, it shrinks at once, and
    // it only grows when there's ChordsWheelGrowStep more room.
    _Use_decl_annotations_
    void MainWindow::FitChordsWheel(ChordsPaneKind kind) noexcept
    {
        try
        {
            auto const pane = ChordsPaneOf(kind);

            if (!pane || !pane->WheelHost || !pane->Body || pane->Body.ActualHeight() <= 0)
            {
                return;
            }

            auto const content = pane->Body.Content().try_as<xaml::FrameworkElement>();

            if (!content)
            {
                return;
            }

            // The row's padding on the left is the same on the right.
            auto const row = pane->WheelHost.Parent().try_as<controls::Grid>();
            auto const where = pane->WheelHost.TransformToVisual(content).TransformPoint(foundation::Point{ 0, 0 });
            auto const left = row ? row.TransformToVisual(content).TransformPoint(foundation::Point{ 0, 0 }).X : where.X;
            auto const beside = (pane->WheelSide ? pane->WheelSide.ActualWidth() : 0.0) + (row ? row.ColumnSpacing() : 0.0);
            auto const wide = pane->Body.ActualWidth() - left * 2 - beside;

            // The content's desired height is its full height, even when it's shorter than the
            // window; its actual height would be stretched to fill the window.
            auto const rest = content.DesiredSize().Height - (row ? row.ActualHeight() : pane->WheelHost.ActualHeight());
            auto const tall = pane->Body.ActualHeight() - rest - 1;
            auto const root = pane->Body.XamlRoot();
            auto const rasterization = root ? root.RasterizationScale() : 1.0;
            auto const scale = rasterization > 0 ? rasterization : 1.0;
            auto const room = std::max(ChordsWheelSmallest, std::floor(std::min(wide, tall) * scale) / scale);

            auto const now = pane->WheelHost.Width();
            auto const shrinks = std::isnan(now) || room < now - 0.01;
            auto const grows = !std::isnan(now) && room >= now + ChordsWheelGrowStep;

            if (shrinks || grows)
            {
                pane->WheelRoom = room;
                pane->WheelHost.Width(room);
                pane->WheelHost.Height(room);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to size the wheel in the Chords window.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowChordsView(ChordsPaneKind kind)
    {
        auto const pane = ChordsPaneOf(kind);
        auto const target = pane->Target;

        // The control that had focus in the view, to give it back after the view is built again.
        std::wstring focusedId{};
        auto focusState = xaml::FocusState::Programmatic;

        if (auto const root = pane->Root.XamlRoot())
        {
            if (auto const focused = input::FocusManager::GetFocusedElement(root).try_as<controls::Control>())
            {
                for (auto const& [id, element] : pane->Focusable)
                {
                    if (element.get() == focused)
                    {
                        focusedId = id;
                        focusState = focused.FocusState();
                        break;
                    }
                }
            }
        }

        pane->Focusable.clear();
        pane->KeyWheel.reset();
        pane->WheelHost = nullptr;
        pane->WheelSide = nullptr;
        pane->MapExplain = nullptr;

        xaml::FrameworkElement view{ nullptr };

        if (kind == ChordsPaneKind::Key)
        {
            view = target.Shows == seq::ChordsShows::Key ? BuildChordsKeyView() : BuildNoKeyView();
        }
        else
        {
            // The Map marks each chord's job with a shape and a color; both views star the chords
            // from outside the key.
            pane->Legend.Children().Clear();

            if (pane->View == ChordsView::Map || pane->View == ChordsView::Progressions)
            {
                auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();

                for (auto const function : { midiapp::ChordFunction::Tonic, midiapp::ChordFunction::Predominant, midiapp::ChordFunction::Dominant })
                {
                    controls::TextBlock item{};
                    item.Text(winrt::hstring{ std::wstring{ FunctionShapes[static_cast<size_t>(function)] } + L" " + std::wstring{ ChordFunctionText(function) } });
                    item.FontSize(11);
                    item.Foreground(media::SolidColorBrush{ highContrast ? m_palette.Text2 : FunctionColor(function, m_palette.Light) });
                    pane->Legend.Children().Append(item);
                }
            }

            controls::TextBlock star{};
            star.Text(winrt::hstring{ std::wstring{ OutsideStar } + L" " + std::wstring{ ChordOutsideKeyText() } });
            star.FontSize(11);
            star.Foreground(media::SolidColorBrush{ m_palette.Caution });
            pane->Legend.Children().Append(star);

            switch (pane->View)
            {
            case ChordsView::Builder:
                view = BuildChordsBuilder();
                break;
            case ChordsView::Progressions:
                view = BuildChordsProgressions();
                break;
            default:
                view = BuildChordsMap();
                break;
            }
        }

        pane->ViewHost.Child(view);

        if (!focusedId.empty() && view)
        {
            auto const once = std::make_shared<bool>(false);
            view.Loaded([weak = get_weak(), kind, generation = pane->Generation, focusedId, focusState, once](auto&&, auto&&)
            {
                try
                {
                    auto const window = weak.get();
                    auto const made = window ? window->ChordsPaneOf(kind) : nullptr;

                    if (std::exchange(*once, true) || !made || made->Generation != generation)
                    {
                        return;
                    }

                    for (auto const& [id, element] : made->Focusable)
                    {
                        if (id == focusedId)
                        {
                            if (auto const control = element.get())
                            {
                                control.Focus(focusState == xaml::FocusState::Unfocused ? xaml::FocusState::Programmatic : focusState);
                            }

                            break;
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to give focus back in the Chords window.")
            });
        }
    }

    // ---------------------------------------------------------------- changing the song

    _Use_decl_annotations_
    void MainWindow::UseChordFromPane(seq::ChordEvent const& picked, bool noChord, bool wholeChord) noexcept
    {
        try
        {
            if (!m_doc.Harmony)
            {
                return;
            }

            auto const target = ChordsPaneTarget();
            auto const stepping = wholeChord && !noChord && m_chords && m_chords->StepEntryOn;
            auto use = picked;

            if (use.Bass && *use.Bass == use.Root)
            {
                use.Bass.reset();
            }

            if (target.Shows == seq::ChordsShows::NoChord)
            {
                if (!noChord)
                {
                    // With Step entry, the same length as the chord just before.
                    auto const place = ChordsPanePlace();
                    std::optional<int64_t> length{};

                    if (stepping)
                    {
                        for (auto const& chord : m_doc.Harmony->Chords)
                        {
                            if (chord.Tick + chord.Length == place)
                            {
                                length = chord.Length;
                            }
                        }
                    }

                    AddChordAt(place, use, length);

                    if (stepping)
                    {
                        MoveChordsPaneOn();
                    }
                }

                return;
            }

            if (target.Shows != seq::ChordsShows::Chord)
            {
                return;
            }

            auto const index = target.Index;
            auto const tick = m_doc.Harmony->Chords[index].Tick;

            // "N.C." leaves the bar empty.
            if (noChord)
            {
                if (m_selectedChord == index)
                {
                    ClearChordSelection();
                }

                EditHarmony(res::GetString(L"UndoDeleteChord"), [tick](seq::HarmonyTrack& harmony)
                {
                    std::erase_if(harmony.Chords, [tick](seq::ChordEvent const& chord) { return chord.Tick == tick; });
                });
                return;
            }

            auto const& now = m_doc.Harmony->Chords[index];

            if (now.Root != use.Root || now.Type != use.Type || now.Bass != use.Bass)
            {
                EditHarmony(res::GetString(L"UndoEditChord"), [tick, use](seq::HarmonyTrack& harmony)
                {
                    for (auto& chord : harmony.Chords)
                    {
                        if (chord.Tick == tick)
                        {
                            chord.Root = use.Root;
                            chord.Type = use.Type;
                            chord.Bass = use.Bass;
                            break;
                        }
                    }
                });
            }

            // Step entry moves on even when the chord was already this one.
            if (stepping)
            {
                MoveChordsPaneOn();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use a chord from the Chords window.")
    }

    void MainWindow::MoveChordsPaneOn() noexcept
    {
        try
        {
            auto const target = ChordsPaneTarget();

            if (!m_doc.Harmony || target.Shows != seq::ChordsShows::Chord)
            {
                return;
            }

            auto const& chords = m_doc.Harmony->Chords;
            auto const next = target.Index + 1;
            m_selectedKey = SIZE_MAX;
            m_harmonyRowActive = true;

            if (next < chords.size())
            {
                SetChordSelection({ next }, next);
                auto const x = static_cast<double>(chords[next].Tick) * (m_barWidth / static_cast<double>(seq::TicksPerQuarterNote * 4)) - m_scrollX;

                if (x < 0 || x > LaneWidth() - 24.0)
                {
                    ScrollToTick(chords[next].Tick);
                }
            }
            else
            {
                // After the last chord: the next pick adds one there.
                ClearChordSelection();
            }

            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move on to the next chord.")
    }

    _Use_decl_annotations_
    void MainWindow::UseNextChordFromPane(seq::ChordEvent const& chord) noexcept
    {
        try
        {
            auto const target = ChordsPaneTarget();

            if (!m_doc.Harmony || (target.Shows != seq::ChordsShows::Chord && target.Shows != seq::ChordsShows::NoChord))
            {
                return;
            }

            auto use = chord;

            if (use.Bass && *use.Bass == use.Root)
            {
                use.Bass.reset();
            }

            if (target.Shows == seq::ChordsShows::Chord)
            {
                auto const& chords = m_doc.Harmony->Chords;
                auto const next = target.Index + 1;

                if (next >= chords.size())
                {
                    auto const& last = chords[target.Index];
                    AddChordAt(last.Tick + last.Length, use, last.Length);

                    if (m_chords && m_chords->StepEntryOn)
                    {
                        MoveChordsPaneOn();
                    }

                    return;
                }

                // The chord there now, edited in the window.
                SetChordSelection({ next }, next);
                m_selectedKey = SIZE_MAX;
                InvalidateArrange();
            }

            UseChordFromPane(use);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the next chord of a progression.")
    }

    _Use_decl_annotations_
    void MainWindow::UseChordsPad(size_t pad) noexcept
    {
        try
        {
            auto const pane = m_chords;
            auto const shows = ChordsPaneTarget().Shows;

            if (!pane || pad >= pane->Pads.size() || !pane->Pads[pad].Chord || (shows != seq::ChordsShows::Chord && shows != seq::ChordsShows::NoChord))
            {
                return;
            }

            UseChordFromPane(*pane->Pads[pad].Chord);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use a chord in the key.")
    }

    _Use_decl_annotations_
    void MainWindow::StepChordsPane(bool forward) noexcept
    {
        try
        {
            if (!m_doc.Harmony)
            {
                return;
            }

            auto const& harmony = *m_doc.Harmony;
            auto const target = ChordsPaneTarget();
            auto const place = ChordsPanePlace();
            size_t next{ SIZE_MAX };

            if (target.Shows == seq::ChordsShows::Chord)
            {
                next = forward ? target.Index + 1 : (target.Index > 0 ? target.Index - 1 : SIZE_MAX);
            }
            else if (target.Shows == seq::ChordsShows::NoChord)
            {
                // From the window's place, the first chord after it or the last one before it.
                for (size_t i = 0; i < harmony.Chords.size(); ++i)
                {
                    if (forward && harmony.Chords[i].Tick > place)
                    {
                        next = i;
                        break;
                    }

                    if (!forward && harmony.Chords[i].Tick < place)
                    {
                        next = i;
                    }
                }
            }

            if (next >= harmony.Chords.size())
            {
                return;
            }

            SetChordSelection({ next }, next);
            m_selectedKey = SIZE_MAX;
            m_harmonyRowActive = true;

            auto const x = static_cast<double>(harmony.Chords[next].Tick) * (m_barWidth / static_cast<double>(seq::TicksPerQuarterNote * 4)) - m_scrollX;

            if (x < 0 || x > LaneWidth() - 24.0)
            {
                ScrollToTick(harmony.Chords[next].Tick);
            }

            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go to another chord from the Chords window.")
    }

    void MainWindow::SplitChordFromPane() noexcept
    {
        try
        {
            auto const target = ChordsPaneTarget();

            if (!m_doc.Harmony || target.Shows != seq::ChordsShows::Chord)
            {
                return;
            }

            auto const& chord = m_doc.Harmony->Chords[target.Index];

            // At the middle, on a beat, so each half is at least a beat long.
            auto const beat = seq::TicksPerQuarterNote;
            auto const half = ((chord.Length / 2) + beat / 2) / beat * beat;

            if (half < beat || chord.Length - half < beat)
            {
                return;
            }

            auto const tick = chord.Tick;

            EditHarmony(res::GetString(L"UndoSplitChord"), [tick, half](seq::HarmonyTrack& harmony)
            {
                for (auto& first : harmony.Chords)
                {
                    if (first.Tick == tick)
                    {
                        auto second = first;
                        second.Tick += half;
                        second.Length -= half;
                        first.Length = half;
                        seq::PlaceChord(harmony, second);
                        break;
                    }
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to split a chord.")
    }

    void MainWindow::DeleteFromChordsPane() noexcept
    {
        try
        {
            auto const target = ChordsPaneTarget();

            if (!m_doc.Harmony)
            {
                return;
            }

            if (target.Shows == seq::ChordsShows::Chord)
            {
                UseChordFromPane({}, true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete from the Chords window.")
    }

    // ---------------------------------------------------------------- the type box

    void MainWindow::ReadChordsTypeBox() noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->TypeBox)
            {
                return;
            }

            auto const text = std::wstring{ pane->TypeBox.Text() };
            auto const reading = seq::ReadChordText(text);
            auto const key = ChordsPaneKey();
            pane->Nearest.reset();
            Show(pane->UseNearest, false);

            // MIDI input's other names are for the name it put in the box. TextChanged comes after
            // the box is filled, so the same text keeps them.
            if (pane->Offers && text != pane->OfferedFor)
            {
                pane->Offers.Children().Clear();
                pane->OfferedFor.clear();
            }

            auto const named = [&key](seq::ParsedChord const& parsed)
            {
                auto const name = seq::ChordName(parsed.Chord, key ? &*key : nullptr);
                return key ? res::FormatString(L"ChordsReadsAsInKeyFormat", name, seq::RomanNumeral(parsed.Chord, *key)) : res::FormatString(L"ChordsReadsAsFormat", name);
            };

            if (text.find_first_not_of(L" \t") == std::wstring::npos)
            {
                // With MIDI input on, what to do, or that there's nothing to listen to.
                if (pane->MidiInputOn)
                {
                    auto const none = ChordListenSources().empty();
                    pane->ReadingIcon.Glyph(none ? L"\uE7BA" : L"\uE765");
                    pane->ReadingIcon.Foreground(media::SolidColorBrush{ none ? m_palette.Caution : m_palette.Text3 });
                    SetText(pane->Reading, res::GetString(none ? L"ChordsMidiInputNone" : L"ChordsMidiInputListening"));
                    return;
                }

                pane->ReadingIcon.Glyph({});
                SetText(pane->Reading, {});
                return;
            }

            if (reading.Read)
            {
                pane->ReadingIcon.Glyph(L"\uE73E");
                pane->ReadingIcon.Foreground(media::SolidColorBrush{ FunctionColor(midiapp::ChordFunction::Tonic, m_palette.Light) });
                SetText(pane->Reading, reading.Read->NoChord ? res::GetString(L"ChordsReadsNoChord") : named(*reading.Read));
                return;
            }

            // A typo says so, and offers the nearest name.
            pane->ReadingIcon.Glyph(L"\uE7BA");
            pane->ReadingIcon.Foreground(media::SolidColorBrush{ m_palette.Caution });
            SetText(pane->Reading, res::GetString(L"ChordsReadsNothing"));

            if (reading.Nearest && !reading.Nearest->NoChord)
            {
                pane->Nearest = reading.Nearest;
                pane->UseNearest.Content(winrt::box_value(res::FormatString(L"ChordsUseNearestFormat", seq::ChordName(reading.Nearest->Chord, key ? &*key : nullptr))));
                Show(pane->UseNearest, true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the chord typed in the Chords window.")
    }

    void MainWindow::UseChordsTypeBox() noexcept
    {
        try
        {
            auto const pane = m_chords;
            auto const shows = ChordsPaneTarget().Shows;

            if (!pane || !pane->TypeBox || (shows != seq::ChordsShows::Chord && shows != seq::ChordsShows::NoChord))
            {
                return;
            }

            auto const reading = seq::ReadChordText(std::wstring{ pane->TypeBox.Text() });

            if (!reading.Read)
            {
                return;
            }

            UseChordFromPane(reading.Read->Chord, reading.Read->NoChord);

            // MIDI input's other names were for the chord just used.
            if (pane->Offers)
            {
                pane->Offers.Children().Clear();
                pane->OfferedFor.clear();
            }

            // Selected, so the next chord typed replaces it.
            pane->TypeBox.SelectAll();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the chord typed in the Chords window.")
    }

    // ---------------------------------------------------------------- words and colors

    _Use_decl_annotations_
    winrt::hstring MainWindow::ChordFunctionText(midiapp::ChordFunction function) const
    {
        return res::GetString(midiapp::ChordFunctionKey(function, seq::AppSettings::Current().ChordTheoryTerms()));
    }

    // "Chromatic" with Theory terms on, "Outside the key" with it off. Not "accidental": that's the
    // sign on one note, not a word for a chord.
    winrt::hstring MainWindow::ChordOutsideKeyText() const
    {
        return res::GetString(seq::AppSettings::Current().ChordTheoryTerms() ? L"ChordsOutsideKey" : L"ChordsOutsideKeyPlain");
    }

    // The theme brushes the shared wheel and chord pictures ask for, from the window's own theme,
    // so they match a theme picked in the Sequencer rather than the system's.
    _Use_decl_annotations_
    media::Brush MainWindow::ChordsBrush(wchar_t const* key) const
    {
        auto const& palette = m_palette;
        std::wstring_view const name{ key != nullptr ? key : L"" };
        auto color = palette.Text2;

        if (name == L"AccentFillColorDefaultBrush") { color = palette.Accent; }
        else if (name == L"CardStrokeColorDefaultBrush") { color = palette.StrokeStrong; }
        else if (name == L"ControlFillColorDefaultBrush") { color = seq::WithAlpha(palette.Text, palette.Light ? 0.05 : 0.06); }
        else if (name == L"ControlFillColorSecondaryBrush") { color = seq::WithAlpha(palette.Text, palette.Light ? 0.08 : 0.09); }
        else if (name == L"LayerFillColorDefaultBrush") { color = seq::WithAlpha(palette.Text, 0.03); }
        else if (name == L"SolidBackgroundFillColorBaseBrush") { color = palette.Light ? seq::FromRgb(0xF3F3F3) : seq::FromRgb(0x202020); }
        else if (name == L"TextFillColorPrimaryBrush") { color = palette.Text; }
        else if (name == L"TextFillColorSecondaryBrush") { color = palette.Text2; }
        else if (name == L"TextFillColorTertiaryBrush") { color = palette.Text3; }
        else if (name == L"TextOnAccentFillColorPrimaryBrush") { color = palette.Light ? seq::FromRgb(0xFFFFFF) : seq::FromRgb(0x000000); }

        return media::SolidColorBrush{ color };
    }
}
