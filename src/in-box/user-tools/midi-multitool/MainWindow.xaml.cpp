// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindow.g.cpp"

#include "App.xaml.h"
#include "CalcHistory.h"
#include "PopupBackdrop.h"
#include "StringResources.h"
#include "ThemeBrushes.h"
#include "resource.h"

#include <sstream>

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;

namespace winrt::midimultitool::implementation
{
    MainWindow::MainWindow()
    {
        InitializeComponent();

        m_dispatcherQueue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
    }

    void MainWindow::RestoreWindowPlacement() noexcept
    {
        // static, because this runs before the chrome is initialized
        midiapp::WindowChrome::RestorePlacement(*this, native::AppSettings::Current(), 1180, 820);
    }

    _Use_decl_annotations_
    void MainWindow::OnRootLoaded(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            // Before the chrome applies the saved theme, so that change is caught too. This also
            // catches a change of the Windows theme, which raises no settings change.
            ::midiapp::ThemeBrushes::Current().AddSource(ThemeBrushSource());
            RootGrid().ActualThemeChanged([weak = get_weak()](auto&&, auto&&)
                {
                    ::midiapp::ThemeBrushes::Current().Refresh();

                    if (auto strong = weak.get())
                    {
                        strong->ApplyNavIcons();
                    }
                });

            InitializeWindowChrome();
            SetUpNavIcons();

            ::midimultitool::ui::SetCopyNameFormat(res::GetString(L"CopyNameFormat"));

            m_output = std::make_shared<native::MidiOutput>(winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread());

            native::History::Current().Load();

            LoadSessionControls();

            // A page that fails to build leaves the rest of the app working.
            try { BuildTempoPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Tempo and beats page.")
            try { BuildPitchPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Notes and pitch page.")
            try { BuildChordsPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Chords and scales page.")
            try { BuildTimecodePage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Timecode and samples page.")
            try { BuildMidi2Page(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the MIDI 2.0 values page.")
            try { BuildTranslatePage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Translation page.")
            try { BuildFifthsPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Circle of fifths page.")
            try { BuildStringsPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Guitar and strings page.")
            try { BuildChordChartPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Chord chart page.")
            try { BuildTimePage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the Windows timestamps page.")
            try { BuildHistoryPage(); } MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to build the History page.")

            // notes and MIDI Clock from the device the customer listens to
            m_inputHandler = m_output->ListenForInput([weak = get_weak()](::midicalc::InputMessage const& message, double seconds)
                {
                    if (auto strong = weak.get())
                    {
                        strong->OnMidiInput(message, seconds);
                    }
                });

            if (!native::AppSettings::Current().InputEndpointId().empty())
            {
                m_output->ListenTo(native::AppSettings::Current().InputEndpointId());
            }

            native::History::Current().Changed([weak = get_weak()]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->RefreshHistory();
                    }
                });

            Closed([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->StopLiveClock();

                        if (strong->m_output)
                        {
                            strong->m_output->Close();
                        }

                        native::History::Current().Changed(nullptr);

                        if (strong->m_accessibility)
                        {
                            strong->m_accessibility.HighContrastChanged(strong->m_highContrastToken);
                            strong->m_accessibility = nullptr;
                        }

                        // the placement was saved on the way into the compact view; this one is the small window
                        if (!strong->m_compact)
                        {
                            strong->m_chrome.SavePlacement();
                        }
                        ::midiapp::ThemeBrushes::Current().RemoveSource(strong->ThemeBrushSource());
                        strong->m_chrome.Shutdown();
                    }
                });

            // T, or the spacebar, taps the tempo from anywhere on the Tempo page, except while typing
            // in a box or with a button focused (the spacebar presses that button instead)
            RootGrid().KeyDown([weak = get_weak()](foundation::IInspectable const&, xaml::Input::KeyRoutedEventArgs const& args)
                {
                    auto strong = weak.get();
                    auto const key = args.Key();

                    if (!strong || strong->m_page != native::MultitoolPage::Tempo ||
                        (key != winrt::Windows::System::VirtualKey::T && key != winrt::Windows::System::VirtualKey::Space))
                    {
                        return;
                    }

                    auto const focused = xaml::Input::FocusManager::GetFocusedElement(strong->RootGrid().XamlRoot());

                    if (focused.try_as<controls::TextBox>() || focused.try_as<controls::NumberBox>() || focused.try_as<controls::ComboBox>() ||
                        (key == winrt::Windows::System::VirtualKey::Space && (focused.try_as<controls::Primitives::ButtonBase>() || focused.try_as<controls::NavigationViewItem>())))
                    {
                        return;
                    }

                    strong->Tap();
                    args.Handled(true);
                });

            // Ctrl+Shift+O switches to and from the compact view
            xaml::Input::KeyboardAccelerator compact{};
            compact.Key(winrt::Windows::System::VirtualKey::O);
            compact.Modifiers(winrt::Windows::System::VirtualKeyModifiers::Control | winrt::Windows::System::VirtualKeyModifiers::Shift);
            compact.Invoked([weak = get_weak()](auto&&, xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args)
                {
                    if (auto strong = weak.get())
                    {
                        strong->SetCompact(!strong->m_compact);
                        args.Handled(true);
                    }
                });
            RootGrid().KeyboardAcceleratorPlacementMode(xaml::Input::KeyboardAcceleratorPlacementMode::Hidden);
            RootGrid().KeyboardAccelerators().Append(compact);
            ShowCompactButtonState();

            m_initialized = true;

            auto const& options = App::StartupOptions();
            ShowPage(options.Page.value_or(native::AppSettings::Current().LastPage()));
            ApplyStartupOptions();
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to finish loading the window.")
    }

    void MainWindow::InitializeWindowChrome() noexcept
    {
        try
        {
            midiapp::ApplyPreviewBadgeVisibility(PreviewChiclet());
            midiapp::MakeLiveStatusRegion(StatusText());

            midiapp::WindowChromeElements elements{};

            elements.Window = *this;
            elements.Root = RootGrid();
            elements.Fill = WindowFill();
            elements.Tint = WindowTint();
            elements.TitleBar = AppTitleBar();
            elements.LeftInset = TitleBarLeftInsetColumn();
            elements.RightInset = TitleBarRightInsetColumn();

            m_chrome.Initialize(elements, native::AppSettings::Current());
            m_chrome.SetWindowIconFromResource(IDI_APPICON);

            Title(res::GetString(L"AppTitle"));

            // Lists and other pop-ups take on the context menus' tinted look, so they match the window.
            midiapp::UseMenuBackdropForLists();

            // 32px source for a 16px slot, so it stays crisp on a high DPI display
            AppTitleBarIcon().Source(midiapp::WindowChrome::LoadIconImageSource(IDI_APPICON, 32));

            AlwaysOnTopToggle().IsChecked(native::AppSettings::Current().AlwaysOnTop());
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to set up the window chrome.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowPage(native::MultitoolPage page) noexcept
    {
        try
        {
            m_page = page;

            TempoPage().Visibility(page == native::MultitoolPage::Tempo ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            PitchPage().Visibility(page == native::MultitoolPage::Pitch ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            ChordsPage().Visibility(page == native::MultitoolPage::Chords ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            TimecodePage().Visibility(page == native::MultitoolPage::Timecode ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            Midi2Page().Visibility(page == native::MultitoolPage::Midi2 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            TranslatePage().Visibility(page == native::MultitoolPage::Translate ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            FifthsPage().Visibility(page == native::MultitoolPage::Fifths ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            StringsPage().Visibility(page == native::MultitoolPage::Strings ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            ChordChartPage().Visibility(page == native::MultitoolPage::ChordChart ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (page == native::MultitoolPage::ChordChart && m_chartStale)
            {
                UpdateChordChart();
            }
            WindowsTimePage().Visibility(page == native::MultitoolPage::WindowsTime ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            HistoryPage().Visibility(page == native::MultitoolPage::History ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            // Windows timestamps and History don't use the session values
            auto const usesSession = page == native::MultitoolPage::Tempo || page == native::MultitoolPage::Pitch ||
                page == native::MultitoolPage::Chords || page == native::MultitoolPage::Timecode || page == native::MultitoolPage::Midi2;
            SessionStrip().Visibility(usesSession ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            controls::NavigationViewItem item{ nullptr };
            winrt::hstring title{};

            switch (page)
            {
            case native::MultitoolPage::Pitch: item = NavPitch(); title = res::GetString(L"PagePitch"); break;
            case native::MultitoolPage::Chords: item = NavChords(); title = res::GetString(L"PageChords"); break;
            case native::MultitoolPage::Timecode: item = NavTimecode(); title = res::GetString(L"PageTimecode"); break;
            case native::MultitoolPage::Midi2: item = NavMidi2(); title = res::GetString(L"PageMidi2"); break;
            case native::MultitoolPage::Translate: item = NavTranslate(); title = res::GetString(L"PageTranslate"); break;
            case native::MultitoolPage::Fifths: item = NavFifths(); title = res::GetString(L"PageFifths"); break;
            case native::MultitoolPage::Strings: item = NavStrings(); title = res::GetString(L"PageStrings"); break;
            case native::MultitoolPage::ChordChart: item = NavChordChart(); title = res::GetString(L"PageChordChart"); break;
            case native::MultitoolPage::WindowsTime: item = NavWindowsTime(); title = res::GetString(L"PageWindowsTime"); break;
            case native::MultitoolPage::History: item = NavHistory(); title = res::GetString(L"PageHistory"); break;
            default: item = NavTempo(); title = res::GetString(L"PageTempo"); break;
            }

            PageTitleText().Text(title);

            if (Navigation().SelectedItem() != item)
            {
                Navigation().SelectedItem(item);
            }

            if (page == native::MultitoolPage::WindowsTime)
            {
                StartLiveClock();
            }
            else
            {
                StopLiveClock();
            }

            // shows the History tools beside the title, or hides them on the other pages
            RefreshHistory();

            native::AppSettings::Current().LastPage(page);
            PageScroller().ChangeView(nullptr, 0.0, nullptr, true);
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to show the page.")
    }

    _Use_decl_annotations_
    void MainWindow::OnNavigationSelectionChanged(controls::NavigationView const&, controls::NavigationViewSelectionChangedEventArgs const& args)
    {
        try
        {
            if (!m_initialized)
            {
                return;
            }

            auto const item = args.SelectedItem().try_as<controls::NavigationViewItem>();

            if (!item)
            {
                return;
            }

            auto const tag = winrt::unbox_value_or<winrt::hstring>(item.Tag(), L"0");
            auto const index = std::wcstol(tag.c_str(), nullptr, 10);

            if (index >= 0 && index <= static_cast<long>(native::LastMultitoolPage) && static_cast<native::MultitoolPage>(index) != m_page)
            {
                ShowPage(static_cast<native::MultitoolPage>(index));
            }
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to change pages.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPageHostSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const& args)
    {
        if (m_historyColumns)
        {
            try
            {
                m_historyColumns->Layout(args.NewSize().Width);
            }
            CATCH_LOG()
        }

        for (auto const& columns : m_columns)
        {
            try
            {
                columns->Layout(args.NewSize().Width);
            }
            CATCH_LOG()
        }
    }

    _Use_decl_annotations_
    void MainWindow::CopyAnswer(winrt::hstring const& page, winrt::hstring const& label, winrt::hstring const& value) noexcept
    {
        try
        {
            ::midimultitool::ui::CopyText(value);
            native::History::Current().Add(std::wstring{ page }, std::wstring{ label }, std::wstring{ value });
            ShowStatus(res::FormatString(L"StatusCopied", std::wstring_view{ value }));
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to copy the answer.")
    }

    _Use_decl_annotations_
    ::midimultitool::ui::CopyHandler MainWindow::CopyFor(winrt::hstring const& page) noexcept
    {
        return [weak = get_weak(), page](winrt::hstring const& label, winrt::hstring const& value)
            {
                if (auto strong = weak.get())
                {
                    strong->CopyAnswer(page, label, value);
                }
            };
    }

    _Use_decl_annotations_
    void MainWindow::ShowStatus(winrt::hstring const& text) noexcept
    {
        try
        {
            StatusText().Text(text);

            if (!m_statusTimer)
            {
                m_statusTimer = m_dispatcherQueue.CreateTimer();
                m_statusTimer.Interval(std::chrono::seconds{ 4 });
                m_statusTimer.IsRepeating(false);
                m_statusTimer.Tick([weak = get_weak()](auto&&, auto&&)
                    {
                        if (auto strong = weak.get())
                        {
                            strong->StatusText().Text(L"");
                        }
                    });
            }

            m_statusTimer.Stop();
            m_statusTimer.Start();
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void MainWindow::OnRootSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const&)
    {
        m_chrome.UpdateTitleBarInsets();
    }

    _Use_decl_annotations_
    void MainWindow::OnAlwaysOnTopChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            // Checked fires during InitializeComponent, before the chrome exists
            if (!m_initialized)
            {
                return;
            }

            auto const checked = AlwaysOnTopToggle().IsChecked();
            native::AppSettings::Current().AlwaysOnTop(checked != nullptr && checked.Value());
            m_chrome.ApplyAlwaysOnTop();
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to change the always on top setting.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSettingsClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            midiapp::AppearanceStrings strings{};

            strings.Title = res::GetString(L"SettingsTitle");
            strings.ThemeLabel = res::GetString(L"SettingsThemeLabel");
            strings.ThemeSystem = res::GetString(L"SettingsThemeSystem");
            strings.ThemeLight = res::GetString(L"SettingsThemeLight");
            strings.ThemeDark = res::GetString(L"SettingsThemeDark");
            strings.BackdropLabel = res::GetString(L"SettingsBackdropLabel");
            strings.BackdropSolid = res::GetString(L"SettingsBackdropSolid");
            strings.BackdropMica = res::GetString(L"SettingsBackdropMica");
            strings.BackdropAcrylic = res::GetString(L"SettingsBackdropAcrylic");
            strings.CustomColorCheckBox = res::GetString(L"SettingsCustomColorCheckBox");
            strings.ColorPickerName = res::GetString(L"SettingsColorPickerName");

            // the calculator's own settings, under the appearance ones
            controls::StackPanel extra{};
            extra.Spacing(12);

            auto const& settings = native::AppSettings::Current();

            std::vector<winrt::hstring> octaves{};

            for (uint8_t octave = 1; octave <= 7; ++octave)
            {
                octaves.push_back(res::FormatString(L"SettingsMiddleCOption", octave));
            }

            auto middleC = ::midimultitool::ui::MakeComboBox(res::GetString(L"SettingsMiddleCLabel"), octaves, settings.MiddleCOctave() - 1, 220);
            middleC.SelectionChanged([weak = get_weak(), middleC](auto&&, auto&&)
                {
                    if (auto strong = weak.get(); strong && middleC.SelectedIndex() >= 0)
                    {
                        native::AppSettings::Current().MiddleCOctave(static_cast<uint8_t>(middleC.SelectedIndex() + 1));
                        strong->SessionChanged();
                    }
                });

            auto ticks = ::midimultitool::ui::MakeNumberBox(res::GetString(L"SettingsTicksLabel"), settings.TicksPerQuarterNote(), 1, 65535, 220);
            ticks.ValueChanged([weak = get_weak()](controls::NumberBox const& sender, auto&&)
                {
                    if (auto strong = weak.get(); strong && !std::isnan(sender.Value()))
                    {
                        native::AppSettings::Current().TicksPerQuarterNote(static_cast<uint32_t>(sender.Value()));
                        strong->SessionChanged();
                    }
                });

            extra.Children().Append(middleC);
            extra.Children().Append(::midimultitool::ui::MakeHelp(res::GetString(L"SettingsMiddleCHelp")));
            extra.Children().Append(ticks);

            midiapp::ShowAppearanceFlyout(
                SettingsButton(),
                native::AppSettings::Current(),
                strings,
                [weak = get_weak()]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->m_chrome.ApplyTheme();
                    }
                },
                extra,
                midiapp::MakeUmpPrimerLink(res::GetString(L"UmpPrimerLink")));
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to open the settings.")
    }

    void MainWindow::ApplyStartupOptions() noexcept
    {
        try
        {
            auto const& options = App::StartupOptions();

            if (options.Value.empty())
            {
                return;
            }

            winrt::hstring const value{ options.Value };

            switch (m_page)
            {
            case native::MultitoolPage::Tempo:
                if (auto const tempo = std::wcstod(options.Value.c_str(), nullptr); tempo > 0.0)
                {
                    SessionTempoBox().Value(tempo);
                }
                break;
            case native::MultitoolPage::Pitch:
                m_pitchNote.Text(value);
                break;
            case native::MultitoolPage::Chords:
                m_chordText.Text(value);
                break;
            case native::MultitoolPage::Timecode:
                m_cvTimecode.Text(value);
                break;
            case native::MultitoolPage::Midi2:
                m_umpWords.Text(value);
                break;
            case native::MultitoolPage::Translate:
            {
                // MIDI 1.0 bytes are two hex digits each; anything longer is UMP words
                std::wistringstream tokens{ options.Value };
                std::wstring token{};
                bool bytes{ true };

                while (tokens >> token)
                {
                    bytes = bytes && token.size() <= 2;
                }

                if (bytes)
                {
                    m_trBytes.Text(value);
                }
                else if (options.Value.front() == L'4')
                {
                    m_trProtocol2.Text(value);
                }
                else
                {
                    m_trProtocol1.Text(value);
                }
                break;
            }
            case native::MultitoolPage::Strings:
                m_tabInput.Text(value);
                break;
            case native::MultitoolPage::WindowsTime:
                m_timestamp.Text(value);
                break;
            default:
                break;
            }
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to apply the command line.")
    }

    _Use_decl_annotations_
    void MainWindow::OnCompactClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        SetCompact(!m_compact);
    }

    _Use_decl_annotations_
    void MainWindow::SetCompact(bool compact) noexcept
    {
        try
        {
            if (compact == m_compact)
            {
                return;
            }

            namespace windowing = winrt::Microsoft::UI::Windowing;

            if (compact)
            {
                // so closing from the compact view reopens the full window where it was
                m_chrome.SavePlacement();

                auto presenter = windowing::CompactOverlayPresenter::Create();
                presenter.InitialSize(windowing::CompactOverlaySize::Large);
                AppWindow().SetPresenter(presenter);
            }
            else
            {
                AppWindow().SetPresenter(windowing::AppWindowPresenterKind::Overlapped);
                m_chrome.ApplyAlwaysOnTop();
            }

            m_compact = compact;

            // just the page: no navigation, title or session values, and none of the window's
            // other buttons, which don't apply to a window that's always on top anyway
            Navigation().IsPaneVisible(!compact);
            PageTitleText().Visibility(compact ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            AppTitleTextBlock().Visibility(compact ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            SettingsButton().Visibility(compact ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            AlwaysOnTopToggle().Visibility(compact ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            ShowPage(m_page);
            ShowCompactButtonState();
            m_chrome.UpdateTitleBarInsets();
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to change the compact view.")
    }

    void MainWindow::ShowCompactButtonState() noexcept
    {
        try
        {
            auto const text = res::GetString(m_compact ? L"CompactExit" : L"CompactEnter");

            // back to the full window, or into the small one
            CompactIcon().Glyph(m_compact ? L"\xEE47" : L"\xEE49");
            controls::ToolTipService::SetToolTip(CompactButton(), winrt::box_value(text));
            xaml::Automation::AutomationProperties::SetName(CompactButton(), text);
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to update the compact view button.")
    }}
