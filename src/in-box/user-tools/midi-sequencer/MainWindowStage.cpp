// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The stage view (design section 73, idea 5 of section 66.3): a view of the whole window for
// playing live. The scenes are big pads to tap, and the scene playing, what its Then does next,
// the live transpose amount, the chord from the keyboard, the tempo, the bar and beat, Play, Stop
// and Record performance are big enough to read from a few feet away.
//
// - MainWindowStagePane hosts this grid in a docked, floating or full-screen pane. Before the
//   shell is ready, the grid can still cover rows 1 to 4 of the main window as an overlay.
// - Layout, top to bottom: the transport strip; the scene playing in large type with what its
//   Then does next and a bar that fills, and the chord from the keyboard at the right; the pads,
//   with a side panel at the right; and a strip of effects under them. The strip holds the
//   performance effects' buttons (MainWindowEffects.cpp). The side panel holds Intensity and
//   Variation (MainWindowIntensity.cpp), then Live tempo (MainWindowLiveTempo.cpp), then the performance states (MainWindowPerformanceStates.cpp). Each is hidden while it's empty (StageSidePanel and
//   StageEffectsStrip).
// - Keys: the arrow keys move between pads, Enter or Space launches the pad with the focus, and
//   Space plays and stops when no pad has it. The shell routes Stage shortcuts by focus.
// - A pad launches its scene the way the launcher's scene header does, with the Launch quantize
//   in effect. Its state is said in words on it ("Playing", "Starting", "Next"), not only by
//   color, and high contrast uses the system's colors.
// - A scene with nothing to launch (no clip in any slot, no Then and no performance state:
//   ScenesWithSomethingToLaunch) has its pad off until it gets one. It's drawn like the
//   launcher's empty slots with "Empty" on it, the arrow keys go past it, and a screen reader
//   hears it as unavailable. The launcher's scene header can still launch it.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "LiveChords.h"
#include "StageView.h"
#include "StringResources.h"

#include <winrt/Windows.UI.ViewManagement.h>

#include <algorithm>
#include <cmath>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // What a pad shows.
        enum class PadState : int32_t
        {
            Idle,

            // Launched last while stopped: what Play carries on with.
            Ready,

            Playing,
            Starting,
            Next,

            // Nothing to launch (ScenesWithSomethingToLaunch): drawn like the launcher's empty
            // slots, and the pad is off.
            Empty,
        };

        void SetText(_In_ controls::TextBlock const& block, _In_ winrt::hstring const& text)
        {
            if (block != nullptr && block.Text() != text)
            {
                block.Text(text);
            }
        }

        void SetShown(_In_ xaml::UIElement const& element, _In_ bool shown)
        {
            auto const visibility = shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

            if (element != nullptr && element.Visibility() != visibility)
            {
                element.Visibility(visibility);
            }
        }

        bool IsChecked(_In_ primitives::ToggleButton const& toggle)
        {
            auto const checked = toggle.IsChecked();
            return checked != nullptr && checked.Value();
        }

        controls::TextBlock BigText(_In_ double size, _In_ bool semiBold)
        {
            controls::TextBlock block{};
            block.FontSize(size);
            block.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            block.TextWrapping(xaml::TextWrapping::NoWrap);

            if (semiBold)
            {
                block.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            }

            return block;
        }

        // A transport button of the stage: big enough for a fingertip.
        template <typename T>
        void SizeStageButton(_In_ T const& button, _In_ wchar_t const* nameKey)
        {
            button.MinWidth(64);
            button.MinHeight(56);
            button.Padding(xaml::Thickness{ 16, 8, 16, 8 });
            button.VerticalAlignment(xaml::VerticalAlignment::Stretch);
            automation::AutomationProperties::SetName(button, res::GetString(nameKey));
            controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(nameKey)));
        }

        controls::FontIcon Glyph(_In_ wchar_t const* glyph, _In_ double size)
        {
            controls::FontIcon icon{};
            icon.Glyph(glyph);
            icon.FontSize(size);
            return icon;
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnStageViewClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            ShowStageView(ShellPanesReady() || !m_stageShown);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the stage view.")
    }

    _Use_decl_annotations_
    bool MainWindow::StageKeepsShortcut(winrt::Windows::System::VirtualKey key, bool control) noexcept
    {
        using winrt::Windows::System::VirtualKey;

        if (control)
        {
            return false;
        }

        switch (key)
        {
        case VirtualKey::Space:
        case VirtualKey::Home:
        case VirtualKey::End:
        case VirtualKey::PageUp:
        case VirtualKey::PageDown:
        case VirtualKey::L:
        case VirtualKey::R:
        case VirtualKey::T:
        case VirtualKey::F11:
        case VirtualKey::NumberPad0:
        case VirtualKey::Multiply:
        case VirtualKey::Add:
        case VirtualKey::Subtract:
        case VirtualKey::Divide:
            return true;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::ShowStageView(bool show) noexcept
    {
        try
        {
            if (ShellPanesReady())
            {
                auto result = show ? OpenShellPane(L"pane.stage") : HideShellPane(L"pane.stage");
                ReportShellDialogResult(result);
                return;
            }
            if (show == m_stageShown)
            {
                return;
            }

            if (show && m_stage == nullptr)
            {
                BuildStageView();
            }

            if (m_stage == nullptr)
            {
                return;
            }

            if (show && !m_stage.Parent())
            {
                RootGrid().Children().Append(m_stage);
            }
            if (!show) { ReleaseStageControls(); }
            m_stageShown = show;

            auto const rest = show ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;
            TransportBar().Visibility(rest);
            ArrangeGrid().Visibility(rest);
            StatusBar().Visibility(rest);

            // The editor's own rule, as the mixer and the editor set it.
            EditorPanel().Visibility(show || !(MixerShown() || !m_editorClipId.empty()) ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            m_stage.Visibility(show ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (show)
            {
                m_stageNowScene = -1;
                UpdateStageView(true);

                // The scene playing has the focus, or the first, so the arrow keys start there.
                auto const focus = m_stageNowScene >= 0 && static_cast<size_t>(m_stageNowScene) < m_stagePads.size()
                    ? static_cast<size_t>(m_stageNowScene) : 0;

                if (focus < m_stagePads.size())
                {
                    m_stagePads[focus].Button.Focus(xaml::FocusState::Programmatic);
                }
                else
                {
                    m_stageLeave.Focus(xaml::FocusState::Programmatic);
                }
            }
            else
            {
                // The timeline may have scrolled to follow the playhead while it was hidden.
                InvalidateArrange();
                InvalidateLaunchers();
                InvalidateEditor();

                if (m_scrollLaneCanvas != nullptr)
                {
                    m_scrollLaneCanvas.Focus(xaml::FocusState::Programmatic);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or leave the stage view.")
    }

    controls::StackPanel MainWindow::StageEffectsStrip()
    {
        if (m_stage == nullptr)
        {
            BuildStageView();
        }

        return m_stageEffects;
    }

    controls::StackPanel MainWindow::StageSidePanel()
    {
        if (m_stage == nullptr)
        {
            BuildStageView();
        }

        return m_stageSide;
    }

    void MainWindow::UpdateStageSlots() noexcept
    {
        try
        {
            if (m_stageEffects != nullptr)
            {
                SetShown(m_stageEffects, m_stageEffects.Children().Size() > 0);
            }

            if (m_stageSide != nullptr)
            {
                SetShown(m_stageSide, m_stageSide.Children().Size() > 0);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the stage view's controls.")
    }

    void MainWindow::BuildStageView()
    {
        auto weak = get_weak();

        controls::Grid stage{};
        stage.Visibility(xaml::Visibility::Collapsed);
        stage.Padding(xaml::Thickness{ 20, 12, 20, 16 });
        stage.RowSpacing(12);

        // Hit-testable but see-through, so the window's backdrop and style show.
        stage.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });

        // Tab goes round the stage and doesn't leave for the hidden parts or the title bar.
        stage.TabFocusNavigation(input::KeyboardNavigationMode::Cycle);
        automation::AutomationProperties::SetName(stage, res::GetString(L"StageViewName"));
        automation::AutomationProperties::SetLandmarkType(stage, automation::Peers::AutomationLandmarkType::Main);

        controls::Grid::SetRow(stage, 1);
        controls::Grid::SetRowSpan(stage, 4);
        controls::Canvas::SetZIndex(stage, 10);

        for (auto const height : { xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star), xaml::GridLengthHelper::Auto() })
        {
            controls::RowDefinition row{};
            row.Height(height);
            stage.RowDefinitions().Append(row);
        }

        // ---- the transport strip: leave, Play, Stop, Record performance, transpose; tempo and place
        controls::Grid strip{};
        strip.ColumnSpacing(10);

        for (auto const width : { xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star), xaml::GridLengthHelper::Auto() })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            strip.ColumnDefinitions().Append(column);
        }

        controls::StackPanel buttons{};
        buttons.Orientation(controls::Orientation::Horizontal);
        buttons.Spacing(10);

        m_stageLeave = controls::Button{};
        m_stageLeave.Content(Glyph(L"\uE73F", 22));
        SizeStageButton(m_stageLeave, L"StageLeaveName");
        m_stageLeave.Click([weak](auto&&, auto&&)
        {
            // Esc's action: full screen goes back to its normal window, and only a normal pane hides.
            if (auto strong = weak.get())
            {
                auto result = strong->RunStageEscape();
                strong->ReportShellDialogResult(result);
            }
        });
        buttons.Children().Append(m_stageLeave);

        m_stagePlay = primitives::ToggleButton{};
        m_stagePlay.Content(Glyph(L"\uE768", 24));
        SizeStageButton(m_stagePlay, L"StagePlayName");
        RefreshTransportShortcutTips();
        m_stagePlay.Click([weak](auto&&, auto&&)
        {
            try
            {
                if (auto strong = weak.get())
                {
                    // Play while playing starts again from where it is, as the transport's does.
                    if (strong->m_engine == nullptr || !strong->m_engine->IsPlaying())
                    {
                        strong->PlayFromPlayhead();
                    }

                    strong->UpdateStageView();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to play from the stage view.")
        });
        buttons.Children().Append(m_stagePlay);

        controls::Button stop{};
        stop.Content(Glyph(L"\uE71A", 24));
        SizeStageButton(stop, L"StageStopName");
        stop.Click([weak](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->Stop(); strong->UpdateStageView(); }
        });
        buttons.Children().Append(stop);

        m_stagePerformance = primitives::ToggleButton{};
        {
            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(10);

            shapes::Ellipse dot{};
            dot.Width(16);
            dot.Height(16);
            dot.VerticalAlignment(xaml::VerticalAlignment::Center);
            dot.Fill(ThemeBrush(L"SeqRecordBrush"));
            content.Children().Append(dot);

            m_stagePerformanceText = BigText(18, false);
            m_stagePerformanceText.VerticalAlignment(xaml::VerticalAlignment::Center);
            content.Children().Append(m_stagePerformanceText);
            m_stagePerformance.Content(content);
        }
        SizeStageButton(m_stagePerformance, L"StagePerformanceName");
        m_stagePerformance.Click([weak](auto&&, auto&&)
        {
            try
            {
                if (auto strong = weak.get()) { strong->SetRecordPerformance(IsChecked(strong->m_stagePerformance)); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn performance recording on or off.")
        });
        buttons.Children().Append(m_stagePerformance);

        m_stageTranspose = primitives::ToggleButton{};
        {
            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(10);
            content.Children().Append(Glyph(L"\uE8CB", 20));

            m_stageTransposeText = BigText(18, false);
            m_stageTransposeText.VerticalAlignment(xaml::VerticalAlignment::Center);
            content.Children().Append(m_stageTransposeText);
            m_stageTranspose.Content(content);
        }
        SizeStageButton(m_stageTranspose, L"StageTransposeName");
        m_stageTranspose.Click([weak](auto&&, auto&&)
        {
            try
            {
                if (auto strong = weak.get()) { strong->SetLiveTransposeOn(IsChecked(strong->m_stageTranspose)); strong->UpdateStageView(); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn live transpose on or off.")
        });
        buttons.Children().Append(m_stageTranspose);

        strip.Children().Append(buttons);

        // The tempo and the bar and beat, as big as the transport's buttons are tall.
        controls::StackPanel readouts{};
        readouts.Orientation(controls::Orientation::Horizontal);
        readouts.Spacing(28);
        readouts.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::Grid::SetColumn(readouts, 2);

        m_stageTempo = BigText(36, true);
        m_stageTempo.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
        // A name would hide the number from a screen reader, so the label is help text.
        automation::AutomationProperties::SetHelpText(m_stageTempo, res::GetString(L"StageTempoName"));
        readouts.Children().Append(m_stageTempo);

        m_stagePosition = BigText(36, true);
        m_stagePosition.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
        m_stagePosition.MinWidth(120);
        m_stagePosition.TextAlignment(xaml::TextAlignment::Right);
        automation::AutomationProperties::SetHelpText(m_stagePosition, res::GetString(L"StagePositionName"));
        readouts.Children().Append(m_stagePosition);

        strip.Children().Append(readouts);
        stage.Children().Append(strip);

        // ---- the scene playing and what comes next; the chord from the keyboard at the right
        controls::Grid headline{};
        headline.ColumnSpacing(24);
        controls::Grid::SetRow(headline, 1);

        for (auto const width : { xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star), xaml::GridLengthHelper::Auto() })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            headline.ColumnDefinitions().Append(column);
        }

        controls::StackPanel now{};
        now.Spacing(4);

        m_stageNow = BigText(64, true);
        // Its own text is what the live region announces; a name would replace it.
        automation::AutomationProperties::SetHelpText(m_stageNow, res::GetString(L"StageNowName"));
        midiapp::MakeLiveStatusRegion(m_stageNow);
        now.Children().Append(m_stageNow);

        m_stageThen = BigText(30, false);
        now.Children().Append(m_stageThen);

        m_stageThenProgress = controls::ProgressBar{};
        m_stageThenProgress.Minimum(0);
        m_stageThenProgress.Maximum(1);
        m_stageThenProgress.MinHeight(0);
        m_stageThenProgress.Height(8);
        m_stageThenProgress.Margin(xaml::Thickness{ 0, 6, 0, 0 });
        m_stageThenProgress.MaxWidth(640);
        m_stageThenProgress.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        m_stageThenProgress.Width(640);
        m_stageThenProgress.Visibility(xaml::Visibility::Collapsed);
        automation::AutomationProperties::SetAccessibilityView(m_stageThenProgress, automation::Peers::AccessibilityView::Raw);
        now.Children().Append(m_stageThenProgress);
        headline.Children().Append(now);

        m_stageChordPanel = controls::StackPanel{};
        m_stageChordPanel.Spacing(2);
        m_stageChordPanel.VerticalAlignment(xaml::VerticalAlignment::Top);
        m_stageChordPanel.Visibility(xaml::Visibility::Collapsed);
        controls::Grid::SetColumn(m_stageChordPanel, 1);

        m_stageChordCaption = BigText(18, false);
        m_stageChordCaption.TextAlignment(xaml::TextAlignment::Right);
        m_stageChordPanel.Children().Append(m_stageChordCaption);

        m_stageChord = BigText(56, true);
        m_stageChord.TextAlignment(xaml::TextAlignment::Right);
        m_stageChordPanel.Children().Append(m_stageChord);
        headline.Children().Append(m_stageChordPanel);

        stage.Children().Append(headline);

        // ---- the pads, and the side panel for later units
        controls::Grid middle{};
        middle.ColumnSpacing(16);
        controls::Grid::SetRow(middle, 2);

        for (auto const width : { xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star), xaml::GridLengthHelper::Auto() })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            middle.ColumnDefinitions().Append(column);
        }

        m_stagePadScroller = controls::ScrollViewer{};
        m_stagePadScroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        m_stagePadScroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        m_stagePadScroller.HorizontalScrollMode(controls::ScrollMode::Auto);
        m_stagePadScroller.IsTabStop(false);
        automation::AutomationProperties::SetName(m_stagePadScroller, res::GetString(L"StagePadsName"));
        m_stagePadScroller.SizeChanged([weak](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->LayOutStagePads(); }
        });

        controls::Grid padHost{};

        m_stagePadGrid = controls::Grid{};
        m_stagePadGrid.ColumnSpacing(seq::StagePadGap);
        m_stagePadGrid.RowSpacing(seq::StagePadGap);
        m_stagePadGrid.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        m_stagePadGrid.VerticalAlignment(xaml::VerticalAlignment::Center);
        padHost.Children().Append(m_stagePadGrid);

        m_stageEmpty = BigText(24, false);
        m_stageEmpty.TextWrapping(xaml::TextWrapping::Wrap);
        m_stageEmpty.TextAlignment(xaml::TextAlignment::Center);
        m_stageEmpty.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        m_stageEmpty.VerticalAlignment(xaml::VerticalAlignment::Center);
        m_stageEmpty.MaxWidth(560);
        m_stageEmpty.Text(res::GetString(L"StageNoScenes"));
        m_stageEmpty.Visibility(xaml::Visibility::Collapsed);
        padHost.Children().Append(m_stageEmpty);

        m_stagePadScroller.Content(padHost);
        middle.Children().Append(m_stagePadScroller);

        // Unit 10's Intensity and Variation, unit 14's place in the setlist and unit 15's
        // performance states go here (design section 66.3).
        m_stageSide = controls::StackPanel{};
        m_stageSide.Spacing(12);
        m_stageSide.Width(280);
        m_stageSide.Visibility(xaml::Visibility::Collapsed);
        automation::AutomationProperties::SetName(m_stageSide, res::GetString(L"StageSidePanelName"));

        // It scrolls when its cards are taller than the window.
        controls::ScrollViewer sideScroller{};
        sideScroller.Content(m_stageSide);
        sideScroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        sideScroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        controls::Grid::SetColumn(sideScroller, 1);
        middle.Children().Append(sideScroller);

        stage.Children().Append(middle);

        // ---- the effects strip for later units: unit 9's buttons held to repeat, play at half
        // time or play a fill.
        m_stageEffects = controls::StackPanel{};
        m_stageEffects.Orientation(controls::Orientation::Horizontal);
        m_stageEffects.Spacing(12);
        m_stageEffects.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        m_stageEffects.Visibility(xaml::Visibility::Collapsed);
        automation::AutomationProperties::SetName(m_stageEffects, res::GetString(L"StageEffectsName"));
        controls::Grid::SetRow(m_stageEffects, 3);
        stage.Children().Append(m_stageEffects);

        stage.PreviewKeyDown([weak](auto&&, input::KeyRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnStagePreviewKeyDown(args); }
        });

        stage.Unloaded([weak](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->ReleaseStageControls(); }
        });
        stage.LosingFocus([weak](auto&&, input::LosingFocusEventArgs const& args)
        {
            try
            {
                if (auto strong = weak.get())
                {
                    for (auto node = args.NewFocusedElement().try_as<xaml::DependencyObject>(); node;
                        node = media::VisualTreeHelper::GetParent(node))
                    {
                        if (node == strong->m_stage) { return; }
                    }
                    strong->ReleaseStageControls();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to release Stage controls when focus leaves.")
        });
        m_stage = stage;
        BindNativeStatusHints(stage);

        // The performance effects' buttons (MainWindowEffects.cpp).
        FillStageEffectsStrip();

        // Intensity and Variation in the side panel (MainWindowIntensity.cpp).
        FillStageIntensity();

        // Tempo to…, Half tempo and Double tempo under them (MainWindowLiveTempo.cpp).
        FillStageLiveTempo();

        // The setlist's place, Previous and Next, at the top of the side panel (MainWindowSetlist.cpp).
        FillStageSetlist();

        // Performance states at the bottom of the side panel (MainWindowPerformanceStates.cpp).
        FillStageStates();
    }

    void MainWindow::RebuildStagePads() noexcept
    {
        try
        {
            if (m_stagePadGrid == nullptr)
            {
                return;
            }

            // A pad with the focus keeps it, so the arrow keys carry on from there.
            auto focusedPad = SIZE_MAX;

            if (auto const root = m_stagePadGrid.XamlRoot(); root != nullptr)
            {
                auto const focused = input::FocusManager::GetFocusedElement(root);

                for (size_t scene = 0; scene < m_stagePads.size(); ++scene)
                {
                    if (focused != nullptr && focused == m_stagePads[scene].Button)
                    {
                        focusedPad = scene;
                    }
                }
            }

            m_stagePadGrid.Children().Clear();
            m_stagePads.clear();
            m_stagePadLabels.clear();
            m_stageHighContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
            m_stageColors = { m_palette.Text, m_palette.Play, m_palette.Accent, m_palette.Divider };

            for (size_t scene = 0; scene < m_doc.Scenes.size(); ++scene)
            {
                auto const label = SceneLabel(scene);
                m_stagePadLabels.emplace_back(label);

                StagePad pad{};
                pad.Button = controls::Button{};
                pad.Button.Tag(winrt::box_value(L"StagePad"));
                pad.Button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                pad.Button.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                pad.Button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                pad.Button.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
                pad.Button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                pad.Button.CornerRadius(xaml::CornerRadius{ 10, 10, 10, 10 });
                pad.Button.BorderThickness(xaml::Thickness{ 0, 0, 0, 0 });

                pad.Face = controls::Border{};
                pad.Face.CornerRadius(xaml::CornerRadius{ 10, 10, 10, 10 });
                pad.Face.Padding(xaml::Thickness{ 14, 10, 14, 10 });

                controls::Grid inner{};

                for (auto const height : { xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star), xaml::GridLengthHelper::Auto() })
                {
                    controls::RowDefinition row{};
                    row.Height(height);
                    inner.RowDefinitions().Append(row);
                }

                pad.Number = BigText(16, false);
                pad.Number.Text(winrt::hstring{ std::to_wstring(scene + 1) });
                inner.Children().Append(pad.Number);

                pad.State = BigText(16, true);
                pad.State.HorizontalAlignment(xaml::HorizontalAlignment::Right);
                inner.Children().Append(pad.State);

                pad.Name = BigText(30, true);
                pad.Name.Text(label);
                pad.Name.TextWrapping(xaml::TextWrapping::WrapWholeWords);
                pad.Name.MaxLines(3);
                pad.Name.TextAlignment(xaml::TextAlignment::Center);
                pad.Name.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                pad.Name.VerticalAlignment(xaml::VerticalAlignment::Center);
                controls::Grid::SetRow(pad.Name, 1);
                inner.Children().Append(pad.Name);

                pad.Progress = controls::ProgressBar{};
                pad.Progress.Minimum(0);
                pad.Progress.Maximum(1);
                pad.Progress.MinHeight(0);
                pad.Progress.Height(6);
                pad.Progress.Visibility(xaml::Visibility::Collapsed);
                pad.Progress.IsHitTestVisible(false);
                automation::AutomationProperties::SetAccessibilityView(pad.Progress, automation::Peers::AccessibilityView::Raw);
                controls::Grid::SetRow(pad.Progress, 2);
                inner.Children().Append(pad.Progress);

                pad.Face.Child(inner);
                pad.Button.Content(pad.Face);

                auto const& name = m_doc.Scenes[scene].Name;
                auto const accessible = name.empty()
                    ? res::FormatString(L"LaunchSceneFormat", scene + 1)
                    : res::FormatString(L"LaunchNamedSceneFormat", scene + 1, name);
                automation::AutomationProperties::SetName(pad.Button, accessible);
                controls::ToolTipService::SetToolTip(pad.Button, winrt::box_value(accessible));
                AttachStatusHints(pad.Button, [weak = get_weak(), scene, document = m_document.Id()](auto const& context)
                {
                    auto window = weak.get();
                    if (!window || window->m_document.Id() != document || scene >= window->m_doc.Scenes.size() ||
                        scene >= window->m_stagePads.size() || !window->m_stagePads[scene].Button.IsEnabled()) { return seq::status::Hints{}; }
                    auto hints = seq::status::Native(context).value_or(seq::status::Hints{});
                    if (context.Focused)
                    {
                        hints.push_back(seq::status::Gesture(L"ActionHintArrows", L"ActionHintMovePadFocus"));
                    }
                    return hints;
                });

                pad.Button.Click([weak = get_weak(), scene](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->LaunchScene(scene);
                        strong->UpdateStageView();
                    }
                });

                m_stagePadGrid.Children().Append(pad.Button);
                m_stagePads.push_back(std::move(pad));
            }

            SetShown(m_stageEmpty, m_stagePads.empty());
            LayOutStagePads();

            if (!m_stagePads.empty() && focusedPad != SIZE_MAX)
            {
                m_stagePads[std::min(focusedPad, m_stagePads.size() - 1)].Button.Focus(xaml::FocusState::Programmatic);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make the stage view's pads.")
    }

    void MainWindow::LayOutStagePads() noexcept
    {
        try
        {
            if (m_stagePadGrid == nullptr || m_stagePadScroller == nullptr || m_stagePads.empty())
            {
                return;
            }

            // A little less than the scroller, so a scroll bar doesn't cover the last column.
            auto const layout = seq::StagePadsFor(m_stagePads.size(), m_stagePadScroller.ActualWidth() - 4, m_stagePadScroller.ActualHeight() - 4);

            if (layout.Columns == 0)
            {
                return;
            }

            m_stageColumns = layout.Columns;
            m_stagePadGrid.ColumnDefinitions().Clear();
            m_stagePadGrid.RowDefinitions().Clear();

            for (size_t column = 0; column < layout.Columns; ++column)
            {
                controls::ColumnDefinition definition{};
                definition.Width(xaml::GridLengthHelper::FromPixels(layout.PadWidth));
                m_stagePadGrid.ColumnDefinitions().Append(definition);
            }

            for (size_t row = 0; row < layout.Rows; ++row)
            {
                controls::RowDefinition definition{};
                definition.Height(xaml::GridLengthHelper::FromPixels(layout.PadHeight));
                m_stagePadGrid.RowDefinitions().Append(definition);
            }

            m_stagePadGrid.VerticalAlignment(layout.Scrolls ? xaml::VerticalAlignment::Top : xaml::VerticalAlignment::Center);

            // The name grows with the pad, so a big pad reads from further away.
            auto const nameSize = std::clamp(std::min(layout.PadHeight / 4.0, layout.PadWidth / 7.0), 18.0, 48.0);

            for (size_t scene = 0; scene < m_stagePads.size(); ++scene)
            {
                auto const& pad = m_stagePads[scene];
                controls::Grid::SetRow(pad.Button, static_cast<int32_t>(scene / layout.Columns));
                controls::Grid::SetColumn(pad.Button, static_cast<int32_t>(scene % layout.Columns));
                pad.Name.FontSize(nameSize);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the stage view's pads.")
    }

    _Use_decl_annotations_
    void MainWindow::StyleStagePad(size_t scene, int32_t state)
    {
        if (scene >= m_stagePads.size())
        {
            return;
        }

        auto& pad = m_stagePads[scene];
        pad.Shown = state;

        auto const kind = static_cast<PadState>(state);
        winrt::Windows::UI::Color fill{};
        winrt::Windows::UI::Color edge{};
        winrt::Windows::UI::Color text{};
        double thickness{ 1 };

        if (m_stageHighContrast)
        {
            // The system's colors: a highlighted pad is the one playing.
            using winrt::Windows::UI::ViewManagement::UIElementType;
            winrt::Windows::UI::ViewManagement::UISettings const settings{};
            auto const face = settings.UIElementColor(UIElementType::ButtonFace);
            auto const faceText = settings.UIElementColor(UIElementType::ButtonText);
            auto const highlight = settings.UIElementColor(UIElementType::Highlight);
            auto const highlightText = settings.UIElementColor(UIElementType::HighlightText);

            fill = kind == PadState::Playing ? highlight : face;
            text = kind == PadState::Playing ? highlightText : faceText;
            edge = kind == PadState::Idle ? faceText : highlight;
            thickness = kind == PadState::Idle ? 1 : kind == PadState::Next ? 2 : 4;

            // An empty pad uses the system's color for something that's unavailable.
            if (kind == PadState::Empty)
            {
                text = settings.UIElementColor(UIElementType::GrayText);
                edge = text;
                thickness = 1;
            }
        }
        else
        {
            text = m_palette.Text;

            switch (kind)
            {
            case PadState::Empty:
                fill = m_palette.EmptySlotFill;
                edge = m_palette.EmptySlotStroke;
                text = m_palette.EmptySlotGlyph;
                thickness = 1;
                break;

            case PadState::Playing:
                fill = seq::WithAlpha(m_palette.Play, 0.30);
                edge = m_palette.Play;
                thickness = 3;
                break;

            case PadState::Starting:
            case PadState::Ready:
                fill = seq::WithAlpha(m_palette.Play, 0.10);
                edge = m_palette.Play;
                thickness = 3;
                break;

            case PadState::Next:
                fill = seq::WithAlpha(m_palette.Accent, 0.12);
                edge = m_palette.Accent;
                thickness = 2;
                break;

            default:
                fill = seq::WithAlpha(m_palette.Text, 0.06);
                edge = m_palette.Divider;
                thickness = 1;
                break;
            }
        }

        pad.Face.Background(media::SolidColorBrush{ fill });
        pad.Face.BorderBrush(media::SolidColorBrush{ edge });
        pad.Face.BorderThickness(xaml::Thickness{ thickness, thickness, thickness, thickness });

        media::SolidColorBrush const foreground{ text };
        pad.Name.Foreground(foreground);
        pad.State.Foreground(foreground);
        pad.Number.Foreground(m_stageHighContrast || kind == PadState::Empty ? foreground : media::SolidColorBrush{ m_palette.Text2 });

        wchar_t const* stateKey{ nullptr };

        switch (kind)
        {
        case PadState::Ready: stateKey = L"StagePadReady"; break;
        case PadState::Playing: stateKey = L"StagePadPlaying"; break;
        case PadState::Starting: stateKey = L"StagePadStarting"; break;
        case PadState::Next: stateKey = L"StagePadNext"; break;
        case PadState::Empty: stateKey = L"StagePadEmpty"; break;
        default: break;
        }

        auto const words = stateKey != nullptr ? res::GetString(stateKey) : winrt::hstring{};
        pad.State.Text(words);
        automation::AutomationProperties::SetItemStatus(pad.Button, words);
        automation::AutomationProperties::SetHelpText(pad.Button, kind == PadState::Empty ? res::GetString(L"StagePadEmptyHelp") : winrt::hstring{});
    }

    _Use_decl_annotations_
    void MainWindow::UpdateStageView(bool rebuild) noexcept
    {
        try
        {
            if (!m_stageShown || m_stage == nullptr)
            {
                return;
            }

            // Only the legacy overlay covers the editor.
            if (!m_stagePresentation && EditorPanel().Visibility() == xaml::Visibility::Visible)
            {
                EditorPanel().Visibility(xaml::Visibility::Collapsed);
            }

            // New, renamed or removed scenes, a new sequence, or new colors. New colors make the
            // Intensity and Variation strip again too, as it takes the mixer's look when it's made.
            auto const colors = std::array<winrt::Windows::UI::Color, 4>{ m_palette.Text, m_palette.Play, m_palette.Accent, m_palette.Divider };
            auto const recolor = m_stageColors != std::array<winrt::Windows::UI::Color, 4>{} && m_stageColors != colors;

            if (!rebuild)
            {
                rebuild = m_stagePadLabels.size() != m_doc.Scenes.size() || m_stageColors != colors;

                for (size_t scene = 0; !rebuild && scene < m_doc.Scenes.size(); ++scene)
                {
                    rebuild = m_stagePadLabels[scene] != std::wstring_view{ SceneLabel(scene) };
                }
            }

            if (rebuild)
            {
                RebuildStagePads();
            }

            if (recolor)
            {
                FillStageIntensity();
            }

            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            seq::SceneThenView view{};
            std::vector<int32_t> pending{};

            if (m_engine != nullptr)
            {
                view = m_engine->SceneThenState();
            }

            for (auto const& [trackId, launch] : m_launchViews)
            {
                if (launch.Pending && launch.PendingSlot >= 0)
                {
                    pending.push_back(launch.PendingSlot);
                }
            }

            auto const scenes = seq::StageScenesFrom(view, playing, pending, m_stageNowScene, m_doc.Scenes.size());
            m_stageNowScene = scenes.Now;

            // ---- the headline
            if (scenes.Now >= 0)
            {
                SetText(m_stageNow, SceneLabel(static_cast<size_t>(scenes.Now)));
            }
            else
            {
                SetText(m_stageNow, res::GetString(m_doc.Scenes.empty() ? L"StageNowNoScenes" : playing ? L"StageNowTimeline" : L"StageNowNone"));
            }

            winrt::hstring then{};
            auto const counting = scenes.Counting && scenes.Starting < 0;

            if (scenes.Starting >= 0)
            {
                then = res::FormatString(L"StageStartingFormat", SceneLabel(static_cast<size_t>(scenes.Starting)));
            }
            else if (counting && scenes.Stops)
            {
                then = scenes.BarsLeft == 1 ? res::GetString(L"StageThenStopOneBar") : res::FormatString(L"StageThenStopFormat", scenes.BarsLeft);
            }
            else if (counting && scenes.Next >= 0)
            {
                auto const next = SceneLabel(static_cast<size_t>(scenes.Next));
                then = scenes.BarsLeft == 1 ? res::FormatString(L"StageThenOneBarFormat", next) : res::FormatString(L"StageThenFormat", next, scenes.BarsLeft);
            }
            else if (!playing)
            {
                then = res::GetString(L"StageStopped");
            }

            SetText(m_stageThen, then);
            SetShown(m_stageThen, !then.empty());
            SetShown(m_stageThenProgress, counting);

            if (counting)
            {
                m_stageThenProgress.Value(scenes.Progress);
            }

            // ---- the pads. One whose scene has nothing to launch is off, and looks it, until it has.
            auto const usable = seq::ScenesWithSomethingToLaunch(m_doc);

            for (size_t scene = 0; scene < m_stagePads.size(); ++scene)
            {
                auto const index = static_cast<int32_t>(scene);
                auto const on = scene < usable.size() && usable[scene];
                auto state = PadState::Idle;

                if (index == scenes.Now)
                {
                    state = playing ? PadState::Playing : PadState::Ready;
                }
                else if (index == scenes.Starting)
                {
                    state = PadState::Starting;
                }
                else if (index == scenes.Next)
                {
                    state = PadState::Next;
                }
                else if (!on)
                {
                    state = PadState::Empty;
                }

                if (m_stagePads[scene].Button.IsEnabled() != on)
                {
                    m_stagePads[scene].Button.IsEnabled(on);
                }

                if (m_stagePads[scene].Shown != static_cast<int32_t>(state))
                {
                    StyleStagePad(scene, static_cast<int32_t>(state));
                }

                auto const& progress = m_stagePads[scene].Progress;
                auto const shows = counting && index == scenes.Now;
                SetShown(progress, shows);

                if (shows)
                {
                    progress.Value(scenes.Progress);
                }
            }

            // ---- the transport
            if (IsChecked(m_stagePlay) != playing)
            {
                m_stagePlay.IsChecked(playing);
            }

            SetText(m_stageTempo, res::FormatString(L"StageTempoFormat", std::format(L"{:.2f}", TempoNow(m_position))));

            auto const place = seq::BarPositionAtTick(m_doc.Meter, m_position);
            SetText(m_stagePosition, res::FormatString(L"StageBarBeatFormat", place.Bar, place.Beat));

            // ---- live transpose, as the transport's button shows it
            auto const amount = m_engine != nullptr ? m_engine->TransposeAmount() : 0;

            if (IsChecked(m_stageTranspose) != m_doc.LiveTranspose)
            {
                m_stageTranspose.IsChecked(m_doc.LiveTranspose);
            }

            SetText(m_stageTransposeText, m_doc.LiveTranspose
                ? res::FormatString(L"StageTransposeFormat", LiveTransposeAmountNow(amount))
                : res::GetString(L"StageTransposeOff"));
            m_stageTransposeText.Opacity(!playing && amount != 0 ? 0.55 : 1.0);

            // ---- the chord from the keyboard (design section 69)
            auto const chord = m_engine != nullptr ? m_engine->LiveChord() : std::nullopt;
            SetShown(m_stageChordPanel, chord.has_value());

            if (chord.has_value())
            {
                SetText(m_stageChordCaption, res::GetString(playing ? L"StageChordCaption" : L"StageChordWaitingCaption"));
                SetText(m_stageChord, winrt::hstring{ seq::KeyboardChordName(m_doc, *chord, m_position) });
            }

            // ---- Record performance, in the status bar's words while it's on
            if (IsChecked(m_stagePerformance) != m_performanceOn)
            {
                m_stagePerformance.IsChecked(m_performanceOn);
            }

            SetText(m_stagePerformanceText, m_performanceOn || m_performance.IsRecording()
                ? PerformanceStatusText().Text()
                : res::GetString(L"StagePerformanceOff"));

            UpdateStageSlots();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the stage view.")
    }

    _Use_decl_annotations_
    void MainWindow::OnStagePreviewKeyDown(input::KeyRoutedEventArgs const& args) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            auto const key = args.Key();

            // The shell gives docking and other Escape owners priority over a hosted Stage.
            if (key == VirtualKey::Escape && !ShellPanesReady())
            {
                ShowStageView(false);
                args.Handled(true);
                return;
            }

            seq::StageMove move{};

            switch (key)
            {
            case VirtualKey::Left: move = seq::StageMove::Left; break;
            case VirtualKey::Right: move = seq::StageMove::Right; break;
            case VirtualKey::Up: move = seq::StageMove::Up; break;
            case VirtualKey::Down: move = seq::StageMove::Down; break;
            default: return;
            }

            auto const focused = input::FocusManager::GetFocusedElement(m_stage.XamlRoot());

            // Pads that are off can't take the focus, so the keys go past them.
            std::vector<bool> usable{};
            usable.reserve(m_stagePads.size());

            for (auto const& pad : m_stagePads)
            {
                usable.push_back(pad.Button.IsEnabled());
            }

            for (size_t scene = 0; scene < m_stagePads.size(); ++scene)
            {
                if (focused == m_stagePads[scene].Button)
                {
                    auto const to = seq::StagePadAfterMove(scene, m_stagePads.size(), m_stageColumns, move, usable);
                    m_stagePads[to].Button.Focus(xaml::FocusState::Keyboard);
                    m_stagePads[to].Button.StartBringIntoView();
                    args.Handled(true);
                    return;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move between the stage view's pads.")
    }
}
