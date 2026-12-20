// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include "App.xaml.h"
#include "BackgroundWork.h"
#include "DockManager.h"
#include "StringResources.h"
#include "resource.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr int32_t DefaultWindowWidth = 1400;
        constexpr int32_t DefaultWindowHeight = 920;

        // How often the playhead, the displays and the launcher are redrawn while playing.
        constexpr std::chrono::milliseconds FrameInterval{ 30 };
    }

    MainWindow::MainWindow()
    {
        // XAML objects must not call InitializeComponent during construction; winrt::make does it.
    }

    void MainWindow::RestoreWindowPlacement() noexcept
    {
        // static, because this runs before the chrome is initialized
        midiapp::WindowChrome::RestorePlacement(*this, seq::AppSettings::Current(), DefaultWindowWidth, DefaultWindowHeight);
    }

    _Use_decl_annotations_
    void MainWindow::OnRootLoaded(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (m_loaded)
        {
            return;
        }

        m_loaded = true;

        try
        {
            // Before any canvas is made, so a replaced one is in the trace. Anything the observer
            // can't be told, such as its own failure, goes to the app log.
            themeengine::LogCanvasProblems([](wchar_t const* message) noexcept
            {
                MIDIAPP_LOG_WARNING(message);
            });

            themeengine::ObserveCanvasReplacements([](themeengine::CanvasReplacementReport const& report)
            {
                using themeengine::CanvasReplacement;

                std::wstring_view outcome{ L"watch" };
                if (report.Outcome == CanvasReplacement::Replaced) { outcome = L"replaced"; }
                else if (report.Outcome == CanvasReplacement::NotNeeded) { outcome = L"notNeeded"; }
                else if (report.Outcome == CanvasReplacement::Deferred) { outcome = L"deferred"; }
                else if (report.Outcome == CanvasReplacement::Failed) { outcome = L"failed"; }

                auto detail = std::format(L"{} replaced={} outcome={} failures={}", report.What,
                    report.Outcome == CanvasReplacement::Replaced, outcome, report.Failures);
                if (report.GaveUp) { detail += L" gaveUp=true"; }
                if (!report.Problem.empty()) { detail += std::format(L" problem={}", report.Problem); }

                seq::TraceOperation(L"pane.canvas.replace", detail.c_str());

                if (report.Outcome == CanvasReplacement::Failed || report.GaveUp || !report.Problem.empty())
                {
                    MIDIAPP_LOG_WARNING(detail.c_str());
                }
            });

            TakeShellFixedPanesOutOfRootGrid();

            midiapp::SetEndpointErrorHandler([](std::wstring_view message)
            {
                MIDIAPP_LOG_INFO(std::wstring{ message }.c_str());
            });

            midiapp::SetMidiCiErrorHandler([](std::wstring_view message, winrt::hresult)
            {
                MIDIAPP_LOG_INFO(std::wstring{ message }.c_str());
            });

            InitializeStaticText();
            auto const chrome = InitializeWindowChrome();
            if (FAILED(chrome))
            {
                LOG_IF_FAILED(chrome);
                auto failure = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Unable to initialize the shell appearance.");
                ReportShellDialogResult(failure);
                Shutdown();
                Close();
                return;
            }
            ApplyPalette();

            auto& settings = seq::AppSettings::Current();
            m_barWidth = settings.BarWidth();
            m_directory->ApplyOffsets(settings.ApplyDeviceOffsets());

            CreateCanvases();
            InitializeShellSettings();
            m_nativeTextCommands = std::make_unique<seq::NativeTextCommands>([weak = get_weak()](seq::CommandResult const& result) noexcept
            {
                try
                {
                    MIDIAPP_LOG_WARNING(seq::DescribeForLog(L"nativeText", result).c_str());
                    if (auto window = weak.get(); window && !window->m_closing)
                    {
                        window->ShowMessage(res::GetString(result.MessageKey));
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report a native text operation.")
            });
            m_nativeTextCommands->ObserveRoot(RootGrid().XamlRoot());
            InitializeKeyboard();
            InitializeApplicationCommands(m_commandRegistry, [weak = get_weak()]
            {
                auto const strong = weak.get();
                if (!strong)
                {
                    throw winrt::hresult_error(RO_E_CLOSED);
                }
                return strong->ReadApplicationCommandContext();
            });
            InitializeMcp();
            InitializeShellCommands();
            InitializeStatusHints();

            // Launch quantize, snap and value display choices.
            {
                std::vector<std::pair<int64_t, std::wstring_view>> const launchChoices{
                    { 0, L"LaunchImmediately" }, { 240, L"GridSixteenth" }, { 480, L"GridEighth" }, { 960, L"GridQuarter" },
                    { 1920, L"GridHalf" }, { 3840, L"GridOneBar" }, { 7680, L"GridTwoBars" }, { 15360, L"GridFourBars" } };

                int32_t selected{ 5 };

                for (size_t i = 0; i < launchChoices.size(); ++i)
                {
                    midiapp::AppendChoice(LaunchCombo().Items(), res::GetString(launchChoices[i].second));

                    if (static_cast<uint32_t>(launchChoices[i].first) == settings.LaunchQuantizeTicks())
                    {
                        selected = static_cast<int32_t>(i);
                    }
                }

                LaunchCombo().SelectedIndex(selected);

                selected = 5;

                for (size_t i = 0; i < std::size(seq::SnapChoices); ++i)
                {
                    midiapp::AppendChoice(SnapCombo().Items(), res::GetString(seq::SnapChoices[i].Name));

                    if (static_cast<uint32_t>(seq::SnapChoices[i].Ticks) == settings.SnapTicks())
                    {
                        selected = static_cast<int32_t>(i);
                    }
                }

                SnapCombo().SelectedIndex(selected);
            }

            LauncherToggle().IsChecked(settings.ShowLauncher());
            SceneHeaderHost().Visibility(settings.ShowLauncher() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            m_headerWidth = settings.HeaderWidth();
            m_launcherWidth = settings.LauncherWidth();
            InitializeArrangeSplitters();
            ApplyArrangeColumns();
            EditorPanel().Height(settings.EditorHeight());

            m_roll.SetPalette(&m_palette);
            m_roll.SetSnap(settings.SnapTicks());

            seq::RollStrings strings{};
            strings.Velocity = res::GetString(L"LaneVelocity");
            strings.RawVelocity = res::GetString(L"LaneVelocity16");
            strings.SevenBitVelocity = res::GetString(L"LaneVelocity7");
            strings.PercentVelocity = res::GetString(L"LaneVelocityPercent");
            strings.EmptyClip = res::GetString(L"EditorNoClip");
            strings.CopyNotes = res::GetString(L"UndoCopyNotes");
            strings.ResizeStart = res::GetString(L"UndoNoteStart");
            m_roll.SetStrings(strings);

            InitializePatternEditor();
            InitializeGeneratorEditor();
            InitializeLiveControls();

            m_frames = std::make_unique<midiapp::FrameTicker>(DispatcherQueue(), std::chrono::duration_cast<std::chrono::microseconds>(FrameInterval), [weak = get_weak()]()
            {
                if (auto strong = weak.get())
                {
                    strong->OnFrame();
                }
            });

            m_serviceTimer = xaml::DispatcherTimer{};
            m_serviceTimer.Interval(std::chrono::seconds{ 3 });
            m_serviceTimer.Tick([weak = get_weak()](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->OnServiceTimer();
                }
            });
            m_serviceTimer.Start();

            m_autosaveTimer = xaml::DispatcherTimer{};
            m_autosaveTimer.Interval(std::chrono::seconds{ 2 });
            m_autosaveTimer.Tick([weak = get_weak()](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->m_autosaveTimer.Stop();
                    strong->AutosaveAsync();
                }
            });

            Closed([weak = get_weak()](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->Shutdown();
                }
            });

            auto started = StartShellDocking();
            if (!started.IsDone())
            {
                ReportShellDialogResult(started);
                MIDIAPP_LOG_WARNING(L"Shell startup failed. Closing before opening the initial song or starting MIDI.");
                auto const main = m_dockManager ? m_dockManager->Current().MainWindow() : nullptr;
                auto const hosted = main && ShellWindowRoot(main->id);
                Shutdown();
                // There is no song to discard. The provider closes any hosts its first build created.
                if (hosted && m_dockManager) { m_dockManager->CloseMain(); }
                else { Close(); }
                return;
            }

            StartMcp();
            auto const& startup = App::StartupOptions();

            if (!startup.File.empty())
            {
                NewDocument();
                OpenFileAsync(startup.File);
            }
            else if (startup.Sample)
            {
                OpenSample();
            }
            else
            {
                NewDocument();
            }

            {
                midiapp::ServiceUnavailableStrings serviceStrings{};
                serviceStrings.Title = res::GetString(L"MidiServiceUnavailableTitle");
                serviceStrings.LegacyApiModeMessage = res::GetString(L"MidiServiceUnavailableLegacyMessage");
                serviceStrings.UnavailableMessage = res::GetString(L"MidiServiceUnavailableMessage");
                serviceStrings.CloseButton = res::GetString(L"MidiServiceUnavailableClose");
                midiapp::EnsureMidiServiceOrExplainAsync(RootGrid().XamlRoot(), serviceStrings);
            }

            midiapp::EndpointCatalog::Current().SetChangedHandler([weak = get_weak(), queue = DispatcherQueue()]()
            {
                if (queue == nullptr)
                {
                    return;
                }

                queue.TryEnqueue([weak]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->RefreshEndpoints();
                    }
                });
            });

            StartMidiAsync();
            UpdateStatusBar();

            // A performance recording left unfinished, such as by a crash, can still be saved.
            OfferUnfinishedPerformancesAsync();

            // The first thing to have focus is the timeline, not the title bar's first button.
            if (m_scrollLaneCanvas != nullptr)
            {
                m_scrollLaneCanvas.IsTabStop(true);
                m_scrollLaneCanvas.UseSystemFocusVisuals(false);
                m_scrollLaneCanvas.Focus(xaml::FocusState::Programmatic);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish loading the window.")
    }

    void MainWindow::InitializeStaticText() noexcept
    {
        try
        {
            Title(res::GetString(L"AppDisplayName"));
            AppTitleTextBlock().Text(res::GetString(L"AppDisplayName"));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set the window text.")
    }

    HRESULT MainWindow::InitializeWindowChrome() noexcept
    {
        try
        {
            midiapp::ApplyPreviewBadgeVisibility(PreviewChiclet());
            midiapp::MakeLiveStatusRegion(MessageStatusText());

            midiapp::WindowChromeElements elements{};
            elements.Window = *this;
            elements.Root = RootGrid();
            elements.Fill = WindowFill();
            elements.Tint = WindowTint();
            elements.TitleBar = AppTitleBar();
            elements.LeftInset = TitleBarLeftInsetColumn();
            elements.RightInset = TitleBarRightInsetColumn();

            winrt::check_hresult(m_chrome.InitializeAppearance(elements, seq::AppSettings::Current()));
            m_chrome.SetWindowIconFromResource(IDI_APPICON);

            // The style picked in Appearance: its brushes, the colors the drawn parts use, and
            // the plates behind the controls.
            SetUpPlates();
            LoadStyles();
            ApplyStyle();

            // Flyouts take the context menus' tinted backdrop, and lists and spin pop-ups the color
            // that backdrop shows over the window, so they match it. Tooltips take the window's color.
            midiapp::UseMenuBackdropForLists();
            midiapp::TintToolTips(seq::AppSettings::Current().UseCustomBackgroundColor(), seq::AppSettings::Current().BackgroundColorArgb());

            AppTitleBarIcon().Source(midiapp::WindowChrome::LoadIconImageSource(IDI_APPICON, 32));
            AlwaysOnTopToggle().IsChecked(seq::AppSettings::Current().AlwaysOnTop());

            RootGrid().ActualThemeChanged([weak = get_weak()](auto&&, auto&&)
            {
                // XAML is still passing the new theme down the window. The work below sets the
                // strips' themes and rebuilds the headers and the mixer, which changes the tree it's
                // walking, so it runs once, just after.
                try
                {
                    auto strong = weak.get();
                    if (!strong || strong->m_closing || strong->m_themeChangeQueued) { return; }
                    if (!strong->DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak]()
                    {
                        auto window = weak.get();
                        if (!window) { return; }
                        window->m_themeChangeQueued = false;
                        if (!window->m_closing) { window->ApplyThemeChange(); }
                    }))
                    {
                        MIDIAPP_LOG_WARNING(L"The dispatcher refused a theme change.");
                        return;
                    }
                    strong->m_themeChangeQueued = true;
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to queue the theme change.")
            });
            return S_OK;
        }
        CATCH_RETURN();
    }

    void MainWindow::ApplyThemeChange() noexcept
    {
        ApplyPalette();
        ColorDialogs();
        RebuildHeaders();
        RebuildSceneHeaders();
        InvalidateArrange();
        InvalidateEditor();

        // The strips take their colors from the theme when they're built.
        RebuildMixer();
        RestyleChordsPane();
        m_chrome.ApplyBackdrop();
    }

    void MainWindow::ApplyPalette() noexcept
    {
        try
        {
            auto const light = RootGrid().ActualTheme() == xaml::ElementTheme::Light;
            auto const& style = light ? m_styleLight : m_styleDark;

            m_palette = style != nullptr ? seq::MakePalette(style) : seq::MakePalette(light);
            m_renderer.InvalidateCaches();

            // The scroll bar's look and height come from the theme too.
            m_timelineBar.Palette(&m_palette);
            PlaceTimelineBar();
            ApplyStrips();
            ApplyPlates();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the theme colors.")
    }

    HWND MainWindow::WindowHandle() noexcept
    {
        try
        {
            HWND handle{};

            if (auto const native = try_as<::IWindowNative>())
            {
                native->get_WindowHandle(&handle);
            }

            return handle;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    void MainWindow::InitializeKeyboard() noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;
            using winrt::Windows::System::VirtualKeyModifiers;

            auto const add = [this](VirtualKey key, VirtualKeyModifiers modifiers)
            {
                input::KeyboardAccelerator accelerator{};
                accelerator.Key(key);
                accelerator.Modifiers(modifiers);
                accelerator.Invoked({ this, &MainWindow::OnKeyboardAccelerator });
                RootGrid().KeyboardAccelerators().Append(accelerator);
            };

            add(VirtualKey::Space, VirtualKeyModifiers::None);
            add(VirtualKey::Z, VirtualKeyModifiers::Control);
            add(VirtualKey::Y, VirtualKeyModifiers::Control);
            add(VirtualKey::Z, VirtualKeyModifiers::Control | VirtualKeyModifiers::Shift);
            add(VirtualKey::A, VirtualKeyModifiers::Control);
            add(static_cast<VirtualKey>(VK_OEM_COMMA), VirtualKeyModifiers::Control);
            add(VirtualKey::F1, VirtualKeyModifiers::None);
            add(VirtualKey::Delete, VirtualKeyModifiers::None);
            add(VirtualKey::D, VirtualKeyModifiers::Control);
            add(VirtualKey::Home, VirtualKeyModifiers::None);
            add(VirtualKey::End, VirtualKeyModifiers::None);
            add(VirtualKey::Subtract, VirtualKeyModifiers::None);
            add(VirtualKey::Add, VirtualKeyModifiers::None);
            add(VirtualKey::Divide, VirtualKeyModifiers::None);
            add(VirtualKey::Multiply, VirtualKeyModifiers::None);
            add(VirtualKey::NumberPad0, VirtualKeyModifiers::None);
            add(VirtualKey::T, VirtualKeyModifiers::Control);
            add(VirtualKey::T, VirtualKeyModifiers::None);
            add(VirtualKey::V, VirtualKeyModifiers::Control);
            add(VirtualKey::C, VirtualKeyModifiers::Control);
            add(VirtualKey::X, VirtualKeyModifiers::Control);
            add(VirtualKey::G, VirtualKeyModifiers::Control);

            // The stage view (MainWindowStage.cpp). Its menu item is hidden in the stage view, so
            // the window has the key.
            add(VirtualKey::F11, VirtualKeyModifiers::None);

            // The setlist's previous and next song (MainWindowSetlist.cpp): keys a footswitch
            // can send, which nothing else uses.
            add(VirtualKey::F7, VirtualKeyModifiers::None);
            add(VirtualKey::F8, VirtualKeyModifiers::None);

            // The keyboard accelerators' own tooltips would repeat what the buttons already say.
            RootGrid().KeyboardAcceleratorPlacementMode(input::KeyboardAcceleratorPlacementMode::Hidden);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the keyboard shortcuts.")
    }

    _Use_decl_annotations_
    void MainWindow::OnKeyboardAccelerator(input::KeyboardAccelerator const& sender, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            if (m_shellInputReady) { args.Handled(false); return; }
            using winrt::Windows::System::VirtualKey;
            using winrt::Windows::System::VirtualKeyModifiers;

            // A footswitch's key steps through the setlist wherever the focus is, the stage view
            // and a box being typed in included: F7 and F8 type nothing.
            if (sender.Key() == VirtualKey::F7 || sender.Key() == VirtualKey::F8)
            {
                args.Handled(true);
                RunWindowShortcut(sender.Key(), false);
                return;
            }

            // Typing in a box is typing, not a command, and a part of the window that has the
            // focus keeps the keys it uses itself (MainWindowKeyRouting.cpp). Ctrl shortcuts such
            // as Undo still work outside a box.
            auto const control = (sender.Modifiers() & VirtualKeyModifiers::Control) != VirtualKeyModifiers::None;
            if (FocusTakesWindowKey(sender.Key(), control))
            {
                args.Handled(false);
                return;
            }

            // The stage view keeps the transport's keys and leaves out editing what it hides.
            if (m_stageShown && !StageKeepsShortcut(sender.Key(), control))
            {
                args.Handled(false);
                return;
            }

            args.Handled(true);
            if (sender.Key() == VirtualKey::Z && control &&
                (sender.Modifiers() & VirtualKeyModifiers::Shift) != VirtualKeyModifiers::None)
            {
                InvokeApplicationCommand(L"edit.redo", commandkit::Source::Key);
                return;
            }
            args.Handled(RunWindowShortcut(sender.Key(), control));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run a keyboard shortcut.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSettingsClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const anchor = sender.try_as<xaml::FrameworkElement>();

            if (anchor == nullptr)
            {
                return;
            }

            midiapp::AppearanceStrings strings{};
            strings.Title = res::GetString(L"AppearanceTitle");
            strings.ThemeLabel = res::GetString(L"AppearanceTheme");
            strings.ThemeSystem = res::GetString(L"AppearanceThemeSystem");
            strings.ThemeLight = res::GetString(L"AppearanceThemeLight");
            strings.ThemeDark = res::GetString(L"AppearanceThemeDark");
            strings.BackdropLabel = res::GetString(L"AppearanceBackdrop");
            strings.BackdropSolid = res::GetString(L"AppearanceBackdropSolid");
            strings.BackdropMica = res::GetString(L"AppearanceBackdropMica");
            strings.BackdropAcrylic = res::GetString(L"AppearanceBackdropAcrylic");
            strings.CustomColorCheckBox = res::GetString(L"AppearanceCustomColor");
            strings.ColorPickerName = res::GetString(L"AppearanceColorPickerName");

            midiapp::ShowAppearanceFlyout(
                anchor,
                seq::AppSettings::Current(),
                strings,
                [weak = get_weak()]() noexcept
                {
                    // Called from inside the flyout's own control events, which the restyle
                    // reaches, so it's applied just after.
                    try
                    {
                        auto strong = weak.get();
                        if (strong && !strong->DispatcherQueue().TryEnqueue([weak]()
                        {
                            if (auto window = weak.get(); window && !window->m_closing) { window->RefreshStyle(); }
                        }))
                        {
                            MIDIAPP_LOG_WARNING(L"The dispatcher refused a style change.");
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to queue the style change.")
                },
                nullptr,
                MakeStylePicker());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the appearance settings.")
    }

    _Use_decl_annotations_
    void MainWindow::OnAlwaysOnTopToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (!m_loaded || !m_appearanceSettings || m_closing || m_syncingAlwaysOnTop) { return; }
            auto const on = AlwaysOnTopToggle().IsChecked().GetBoolean();
            if (!ChangeShellSetting(L"settings.alwaysOnTop", on ? L"1" : L"0"))
            {
                auto const wasSyncing = std::exchange(m_syncingAlwaysOnTop, true);
                auto restore = wil::scope_exit([this, wasSyncing]() noexcept { m_syncingAlwaysOnTop = wasSyncing; });
                AlwaysOnTopToggle().IsChecked(seq::AppSettings::Current().AlwaysOnTop());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the always on top setting.")
    }

    void MainWindow::UpdateTitle() noexcept
    {
        try
        {
            auto name = m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name;

            if (m_dirty)
            {
                name = L"\u2022 " + name;
            }

            auto const title = res::FormatString(L"WindowTitleFormat", name);
            Title(title);
            AppTitleTextBlock().Text(title);
            if (m_shellStarted && m_dockManager && !m_closing)
            {
                std::wstring const mainTitle{ title };
                m_dockManager->SetMainTitle(mainTitle, mainTitle);
            }

            // The setlist's place follows the sequence that's open (MainWindowSetlist.cpp).
            UpdateSetlistViews();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the window title.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowMessage(winrt::hstring const& text, std::source_location source) noexcept
    {
        try
        {
            MessageStatusText().Text(text);
            if (text == res::GetString(seq::UnexpectedFailureMessageKey))
            {
                seq::TraceOperation(L"status.unexpected", L"display", source);
            }
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"status.message", L"display", LOG_CAUGHT_EXCEPTION(), source);
        }
    }

    void MainWindow::UpdateStatusBar() noexcept
    {
        try
        {
            m_serviceRunning = midiapp::IsMidiServiceRunning();

            ServiceStatusText().Text(res::GetString(m_serviceRunning ? L"ServiceRunning" : L"ServiceStopped"));
            ServiceStatusIcon().Glyph(m_serviceRunning ? L"\uE73E" : L"\uE7BA");

            auto const brush = ThemeBrush(m_serviceRunning ? L"SeqPlayBrush" : L"SeqWarnTextBrush");

            if (brush != nullptr)
            {
                ServiceStatusText().Foreground(brush);
                ServiceStatusIcon().Foreground(brush);
            }

            UpdateClockStatus();

            // How many devices the sequence uses, and how many of those aren't here.
            std::set<std::wstring> used{};
            size_t missing{ 0 };

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (!track.IsFolder && !track.Destination.Endpoint.IsEmpty() && used.insert(track.Destination.Endpoint.Name).second)
                {
                    if (!m_directory->Resolve(track.Destination.Endpoint).has_value())
                    {
                        ++missing;
                    }
                }

                return true;
            });

            if (used.empty())
            {
                DevicesStatusText().Text(L"");
            }
            else if (missing == 0)
            {
                DevicesStatusText().Text(res::FormatString(used.size() == 1 ? L"DevicesInUseOneFormat" : L"DevicesInUseFormat", used.size()));
            }
            else
            {
                DevicesStatusText().Text(res::FormatString(used.size() == 1 ? L"DevicesInUseOneMissingFormat" : L"DevicesInUseMissingFormat", used.size(), missing));
            }

            // It opens Studio setup, which lists those devices, so it's only there when there are some.
            DevicesStatusButton().Visibility(used.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            ClockOutStatusText().Text(L"");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the status bar.")
    }

    // Where the tempo comes from and where the clock goes.
    void MainWindow::UpdateClockStatus() noexcept
    {
        try
        {
            auto const& clockSettings = seq::AppSettings::Current();

            // Clock and time code to the same device is still one device.
            std::set<std::wstring> followerDevices{};

            for (auto const& output : clockSettings.ClockOutputs())
            {
                // The General MIDI Synth never gets the clock, whatever was saved.
                if (IsSynthEndpoint(seq::EndpointRef{ output.EndpointName, output.EndpointId }))
                {
                    continue;
                }

                followerDevices.insert(output.EndpointId.empty() ? output.EndpointName : output.EndpointId);
            }

            if (clockSettings.TimeCode().IsOn())
            {
                auto const& timeCode = clockSettings.TimeCode();
                followerDevices.insert(timeCode.EndpointId.empty() ? timeCode.EndpointName : timeCode.EndpointId);
            }

            auto const followers = followerDevices.size();

            if (auto const& follow = clockSettings.FollowClock(); follow.IsOn())
            {
                auto const name = follow.EndpointName.empty() ? follow.EndpointId : follow.EndpointName;
                auto const followed = m_engine != nullptr ? m_engine->FollowedBeatsPerMinute() : 0.0;
                auto const kept = m_engine != nullptr ? m_engine->KeptBeatsPerMinute() : 0.0;

                if (kept > 0)
                {
                    ClockStatusText().Text(res::FormatString(L"ClockStatusKeptFormat", name, std::format(L"{:.1f}", kept)));
                    return;
                }

                if (followed <= 0)
                {
                    ClockStatusText().Text(res::FormatString(L"ClockStatusWaitingFormat", name));
                    return;
                }

                auto const followedText = std::format(L"{:.1f}", followed);

                ClockStatusText().Text(
                    followers == 0 ? res::FormatString(L"ClockStatusFollowingFormat", name, followedText) :
                    followers == 1 ? res::FormatString(L"ClockStatusFollowingSendingOneFormat", name, followedText) :
                    res::FormatString(L"ClockStatusFollowingSendingFormat", name, followedText, followers));
                return;
            }

            auto const bpm = m_doc.Tempo.empty() ? 120.0 : seq::TempoMap{ m_doc.Tempo }.BeatsPerMinuteAtTick(m_position);
            auto const bpmText = std::format(L"{:g}", std::round(bpm * 100.0) / 100.0);

            ClockStatusText().Text(
                followers == 0 ? res::FormatString(L"ClockStatusInternalFormat", bpmText) :
                followers == 1 ? res::FormatString(L"ClockStatusSendingOneFormat", bpmText) :
                res::FormatString(L"ClockStatusSendingFormat", bpmText, followers));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the clock status.")
    }

    void MainWindow::OnServiceTimer() noexcept
    {
        UpdateStatusBar();
        ServiceMidiScripts();
    }

    void MainWindow::OnFrame() noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            auto playing = m_engine->IsPlaying();
            auto const tick = m_engine->PositionTick();
            auto const previous = m_position;

            // While the playhead is dragged, it stays where it's dragged to until it's let go.
            if (playing && !m_playheadDragging)
            {
                m_position = tick;
                StopAtSongEndIfDue(previous);

                // A setlist's next song waiting for the end of this one (MainWindowSetlist.cpp).
                SetlistStopAtSongEndIfDue(previous);
                playing = m_engine->IsPlaying();
            }

            // Follow the playhead when it runs off the right edge.
            if (playing && !m_playheadDragging)
            {
                auto const x = static_cast<double>(m_position) * (m_barWidth / 3840.0) - m_scrollX;
                auto const width = LaneWidth();

                if (x > width - 24.0 || x < 0)
                {
                    m_scrollX = std::max(0.0, static_cast<double>(m_position) * (m_barWidth / 3840.0) - width * 0.1);
                    UpdateScrollBars();
                    InvalidateArrange();
                }
            }

            UpdatePlayhead();
            UpdateDisplays(m_position);
            UpdateLiveTransposeButton();
            RecordArpeggiatedNotes();
            RefreshArpeggiatorPanel();
            RecordPlayedNotes();
            UpdateSlotRecording();

            // A followed clock's tempo, twice a second.
            if (auto const now = std::chrono::steady_clock::now(); now - m_clockStatusAt > std::chrono::milliseconds{ 500 } && m_engine->IsFollowing())
            {
                m_clockStatusAt = now;
                UpdateClockStatus();
            }

            m_launchViews.clear();

            for (auto& view : m_engine->LaunchState())
            {
                m_launchViews.emplace(view.TrackId, std::move(view));
            }

            InvalidateLaunchers();
            UpdateSceneThen();

            // A performance state waiting for its bar or its scene (MainWindowPerformanceStates.cpp).
            WatchStateRecalls();

            if (m_recording)
            {
                {
                    std::scoped_lock guard{ m_inputLock };

                    if (auto take = m_takes.find(m_recordingPreviewTrackId); take != m_takes.end())
                    {
                        m_recordingPreview = take->second.NotesSoFar(m_position);
                    }
                }

                RecordingStatusText().Text(res::FormatString(L"RecordingStatusFormat", m_recordingPreview.size()));
                InvalidateArrange();
            }

            if (!m_editorClipId.empty() || !m_editorPanes.empty())
            {
                InvalidateEditor();
            }

            if (!playing && !m_recording && !m_slotTake.has_value())
            {
                StopFrames();
                UpdateTransport();
                UpdateClockStatus();
                InvalidateArrange();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the playback display.")
    }

    bool MainWindow::ReadyToClose() noexcept
    {
        try
        {
            // A save still writing finishes first. One saving for the close closes the window then;
            // any other closes it after, as asked.
            if (m_saving)
            {
                if (!m_closeConfirmed)
                {
                    m_closeRequested = true;
                }

                return false;
            }

            if (m_askingToClose)
            {
                return false;
            }

            auto prepared = PrepareSongTransition();
            if (!prepared.IsDone())
            {
                ReportShellDialogResult(prepared);
                CompleteWindowCloseRequest(std::move(prepared));
                return false;
            }

            if (m_closeConfirmed && !m_dockManager)
            {
                return true;
            }

            // What's being recorded goes into the sequence, so closing can ask about it.
            if (m_recording)
            {
                StopRecording();
            }

            if (m_slotTake.has_value())
            {
                FinishSlotRecording(SlotTakeEnd::Stopped);
            }

            // A mixer change still waiting, or words still being typed, are changes to save like
            // any other.
            CommitMixerEdit();
            FlushGeneratorText();

            // These controls can finish more work than the first preflight. Never use dirty as
            // evidence that all drafts are resolved, including after an approved posted close.
            auto check = seq::CheckSongClose(m_closeConfirmed ? m_shellCloseApproval : std::nullopt,
                [this]() { return PrepareSongTransition(); },
                [this]() { return seq::SongCloseState{ m_document.Id(), m_version, m_dirty }; });
            if (!check.Result.IsDone())
            {
                ReportShellDialogResult(check.Result);
                CompleteWindowCloseRequest(std::move(check.Result));
                return false;
            }
            if (!check.NeedsSave)
            {
                prepared = PrepareStageHostChange(true);
                if (!prepared.IsDone())
                {
                    ReportShellDialogResult(prepared);
                    CompleteWindowCloseRequest(std::move(prepared));
                    return false;
                }
                ReleaseMixerControls();
                return true;
            }
            m_closeConfirmed = false;
            m_shellCloseApproval.reset();

            // A sequence with a file saves itself as it goes; this is the one still waiting. A file
            // from a newer version, or one that wouldn't save, asks instead, and so does every
            // sequence when saving by itself is off.
            if (!m_path.empty() && !m_readOnly && !m_closeSaveFailed && seq::AppSettings::Current().AutoSave())
            {
                m_closeConfirmed = true;
                SaveAsync(false);
                return false;
            }

            AskAboutUnsavedChanges();
            return false;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportWindowCloseFailure();
            return false;
        }
    }

    void MainWindow::CloseIfAsked() noexcept
    {
        try
        {
            // Another save started since keeps the request until it's done too.
            if (!m_saving && std::exchange(m_closeRequested, false) && ReadyToClose())
            {
                CloseApprovedWindow();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the window after saving.")
    }

    winrt::fire_and_forget MainWindow::AskAboutUnsavedChanges()
    {
        auto strong = get_strong();
        auto const document = m_document.Id();
        m_askingToClose = true;
        auto finished = wil::scope_exit([this] { m_askingToClose = false; });

        try
        {
            controls::ContentDialog dialog{};
            dialog.XamlRoot(Content().XamlRoot());
            dialog.Title(winrt::box_value(res::GetString(L"SaveChangesTitle")));
            dialog.Content(winrt::box_value(res::GetString(L"SaveChangesBody")));
            dialog.PrimaryButtonText(res::GetString(L"SaveChangesSave"));
            dialog.SecondaryButtonText(res::GetString(L"SaveChangesDiscard"));
            dialog.CloseButtonText(res::GetString(L"SaveChangesCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            auto const result = co_await dialog.ShowAsync();
            finished.reset();

            if (m_closing || document != m_document.Id())
            {
                CompleteWindowCloseRequest(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandStale(seq::StaleReason::DocumentChanged));
                co_return;
            }

            if (result == controls::ContentDialogResult::Primary || result == controls::ContentDialogResult::Secondary)
            {
                auto prepared = PrepareSongTransition();
                if (!prepared.IsDone())
                {
                    ReportShellDialogResult(prepared);
                    CompleteWindowCloseRequest(std::move(prepared));
                    co_return;
                }
            }

            if (result == controls::ContentDialogResult::Primary)
            {
                // To its file when it has one that saves (saving by itself is off). Otherwise under
                // a name of its own: a new sequence, a file from a newer version, or one that
                // wouldn't save where it was.
                m_closeConfirmed = true;
                SaveAsync(m_path.empty() || m_readOnly || m_closeSaveFailed);
            }
            else if (result == controls::ContentDialogResult::Secondary)
            {
                m_closeConfirmed = true;
                CloseApprovedWindow(true);
            }
            else
            {
                CompleteWindowCloseRequest(seq::CommandCanceled(seq::CanceledReason::Person));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            finished.reset();
            ReportWindowCloseFailure();
        }
    }
    _Use_decl_annotations_
    void MainWindow::CloseApprovedWindow(bool discard) noexcept
    {
        try
        {
            auto prepared = PrepareSongTransition();
            if (!prepared.IsDone())
            {
                ReportShellDialogResult(prepared);
                CompleteWindowCloseRequest(std::move(prepared));
                return;
            }
            FlushGeneratorText();
            if (!discard && m_dirty)
            {
                m_closeConfirmed = false;
                if (!ReadyToClose()) { return; }
                m_closeConfirmed = true;
            }

            prepared = PrepareStageHostChange(true);
            if (!prepared.IsDone())
            {
                ReportShellDialogResult(prepared);
                CompleteWindowCloseRequest(std::move(prepared));
                return;
            }

            ReleaseMixerControls();
            if (m_dockManager)
            {
                m_shellCloseApproval = seq::SongCloseApproval{ m_document.Id(), m_version, discard };
                auto const handle = WindowHandle();
                THROW_HR_IF(E_HANDLE, !handle);
                // CloseMain bypasses mainWindowMayClose. A posted close must recheck drafts.
                THROW_LAST_ERROR_IF(!::PostMessageW(handle, WM_CLOSE, 0, 0));
            }
            else { Close(); }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportWindowCloseFailure();
        }
    }

    void MainWindow::Shutdown() noexcept
    {
        if (m_shutdownStarted)
        {
            return;
        }

        m_shutdownStarted = true;
        auto finished = wil::scope_exit([this]() noexcept
        {
            // Release backdrops before native close, even if other shutdown work fails.
            if (!std::exchange(m_shellChromeDetached, true))
            {
                m_chrome.SavePlacement();
                m_chrome.Shutdown();
            }
            m_shutdownFinished = true;
            if (m_shellShutdownRequested) { ContinueShellShutdown(); }
        });
        BeginShellShutdown();
        m_closing = true;
        CloseMcp();
        if (!m_shellShutdownRequested || m_shellTeardownReleased) { CloseShellCommandFacilities(); }

        // The event list belongs to this window, and goes with it.
        CloseEventList();

        // Before the outputs close, so every note a preview started gets its note off.
        StopAllPreviews();

        try
        {
            StopFrames();
            if (m_serviceTimer != nullptr) { m_serviceTimer.Stop(); }
            if (m_autosaveTimer != nullptr) { m_autosaveTimer.Stop(); }

            midiapp::EndpointCatalog::Current().SetChangedHandler(nullptr);

            if (m_sources != nullptr)
            {
                m_sources->SetHandler(nullptr);
            }
            StopSongScripts();

            // Synchronous on purpose: the note offs have to reach the instrument before this
            // process ends, or a note is left sounding with nothing left to turn it off.
            if (m_engine != nullptr)
            {
                m_engine->Stop();
                m_engine->StopThread();
            }

            // A performance being recorded is saved before the window goes.
            FinishPerformanceAtClose();

            StopRemoteControl();
            CloseCiLinks();

            if (m_sources != nullptr)
            {
                m_sources->CloseAll();
            }

            if (m_output != nullptr)
            {
                m_output->CloseAll();
            }

            if (m_session != nullptr)
            {
                m_session.Close();
                m_session = nullptr;
            }

            midiapp::EndpointCatalog::Current().Stop();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to shut down cleanly.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRootDragOver(foundation::IInspectable const&, xaml::DragEventArgs const& args)
    {
        try
        {
            if (args.DataView().Contains(winrt::Windows::ApplicationModel::DataTransfer::StandardDataFormats::StorageItems()))
            {
                args.AcceptedOperation(winrt::Windows::ApplicationModel::DataTransfer::DataPackageOperation::Copy);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to accept a drag.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnRootDrop(foundation::IInspectable, xaml::DragEventArgs args)
    {
        auto strong = get_strong();

        // Held until the items are read: without it, the data can go away once this returns
        // at the first await
        xaml::DragOperationDeferral deferral{ nullptr };

        try
        {
            deferral = args.GetDeferral();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hold a drop while its files are read.")

        auto complete = wil::scope_exit([&deferral]() noexcept
            {
                try
                {
                    if (deferral != nullptr)
                    {
                        deferral.Complete();
                    }
                }
                catch (...)
                {
                    // Expected when the drag source has already gone
                }
            });

        try
        {
            auto const view = args.DataView();

            if (!view.Contains(winrt::Windows::ApplicationModel::DataTransfer::StandardDataFormats::StorageItems()))
            {
                co_return;
            }

            auto const items = co_await view.GetStorageItemsAsync();

            for (auto const& item : items)
            {
                auto const file = item.try_as<winrt::Windows::Storage::StorageFile>();

                if (file != nullptr)
                {
                    std::wstring const path{ file.Path() };
                    auto const extension = std::filesystem::path{ path }.extension().wstring();

                    if (_wcsicmp(extension.c_str(), L".midisequence") == 0)
                    {
                        // A file from a newer version is found before the open song is touched.
                        OpenChosenSequenceAsync(path);
                        break;
                    }

                    auto prepared = PrepareSongTransition();
                    if (!prepared.IsDone())
                    {
                        ReportShellDialogResult(prepared);
                        co_return;
                    }

                    ImportFile(path);
                    break;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a dropped file.")
    }
}
