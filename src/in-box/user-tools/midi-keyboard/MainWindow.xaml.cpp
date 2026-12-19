// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "MainWindow.g.cpp"

#include "App.xaml.h"
#include "BackgroundWork.h"
#include "KeyboardInstance.h"
#include "MiddleC.h"
#include "MiddleCPanel.h"
#include "MidiServiceAvailability.h"
#include "PopupBackdrop.h"
#include "SpinButtons.h"
#include "ProgramChoice.h"
#include "StringResources.h"
#include "resource.h"

namespace native = ::midikeyboard;
namespace res = ::midikeyboard::resources;

namespace winrt::midikeyboard::implementation
{
    namespace
    {
        using winrt::Windows::UI::Color;

        constexpr int64_t TicksPerMillisecond = 10000;

        // fast enough to feel like a key rebounding, slow enough to see
        constexpr int64_t KeyFadeMilliseconds = 220;

        constexpr double HeldKeyGlowOpacity = 1.0;

        // a key the player is holding while the arpeggiator runs is only part of the chord,
        // so it sits back and lets the note actually sounding read as the bright one
        constexpr double ChordKeyGlowOpacity = 0.32;

        // dragging up half a key height is full pressure
        constexpr double PressureTravelFactor = 0.5;

        constexpr double RibbonLightHeight = 20.0;
        constexpr double RibbonLightInset = 4.0;

        constexpr float RibbonGlowBlurRadius = 26.0f;
        constexpr float RibbonGlowOpacity = 0.95f;

        constexpr uint32_t PitchBendCenter = 0x80000000;
        constexpr uint8_t ModulationController = 1;

        constexpr double MaximumUnsignedValue = 4294967295.0;

        // The base octave is saved numbered with middle C as C3, so the keyboard stays where it was
        // when the customer names middle C another way. The box shows it the customer's way.
        int32_t ShownOctaveShift() noexcept
        {
            return ::midiapp::middlec::LowestOctave() + 2;
        }

        void ShowBaseOctave(_In_ controls::NumberBox const& box, _In_ int32_t savedOctave)
        {
            auto const shift = ShownOctaveShift();

            box.Maximum(native::AppSettings::MaximumBaseOctave + shift);
            box.Minimum(native::AppSettings::MinimumBaseOctave + shift);
            box.Value(savedOctave + shift);
        }

        Color MakeColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) noexcept
        {
            return Color{ a, r, g, b };
        }

        media::SolidColorBrush MakeSolidBrush(Color const& color) noexcept
        {
            media::SolidColorBrush brush{};
            brush.Color(color);
            return brush;
        }

        media::LinearGradientBrush MakeVerticalGradient(Color const& top, Color const& bottom) noexcept
        {
            media::LinearGradientBrush brush{};

            brush.StartPoint(foundation::Point{ 0.0f, 0.0f });
            brush.EndPoint(foundation::Point{ 0.0f, 1.0f });

            media::GradientStop first{};
            first.Color(top);
            first.Offset(0.0);

            media::GradientStop second{};
            second.Color(bottom);
            second.Offset(1.0);

            brush.GradientStops().Append(first);
            brush.GradientStops().Append(second);

            return brush;
        }

        media::Brush LookupBrush(std::wstring_view key) noexcept
        {
            try
            {
                // Lookup, not HasKey: the theme brushes live in a merged dictionary
                return ::midiapp::ThemeBrushes::Current().Get(std::wstring{ key }.c_str());
            }
            catch (...)
            {
            }

            return nullptr;
        }

        Color ColorFromArgb(_In_ uint32_t argb) noexcept
        {
            return MakeColor(
                static_cast<uint8_t>((argb >> 16) & 0xFF),
                static_cast<uint8_t>((argb >> 8) & 0xFF),
                static_cast<uint8_t>(argb & 0xFF),
                static_cast<uint8_t>((argb >> 24) & 0xFF));
        }

        // the keys as they look until the customer picks colors of their own
        constexpr native::KeyPalette BuiltInWhiteKeys{ 0xFFFCFCFC, 0xFFDEDEE0, 0xFF606064 };
        constexpr native::KeyPalette BuiltInBlackKeys{ 0xFF3A3A3E, 0xFF101012, 0xFFC4C4C8 };

        // the built-in keys get their lines by the same rule as custom keys
        native::KeyPalette WithKeyLines(_In_ native::KeyPalette palette, _In_ uint32_t keyColorArgb) noexcept
        {
            palette.LineArgb = native::MakeKeyLineArgb(keyColorArgb, palette);
            return palette;
        }

        // every key of one kind shares these brushes, so recoloring them recolors the keys
        void PaintKeyBrushes(
            _In_ media::LinearGradientBrush const& body,
            _In_ media::SolidColorBrush const& text,
            _In_ media::SolidColorBrush const& line,
            _In_ native::KeyPalette const& palette)
        {
            auto const stops = body.GradientStops();

            stops.GetAt(0).Color(ColorFromArgb(palette.TopArgb));
            stops.GetAt(1).Color(ColorFromArgb(palette.BottomArgb));
            text.Color(ColorFromArgb(palette.TextArgb));
            line.Color(ColorFromArgb(palette.LineArgb));
        }

        uint32_t NormalizedToUnsigned(double normalized) noexcept
        {
            if (normalized <= 0.0)
            {
                return 0;
            }

            if (normalized >= 1.0)
            {
                return 0xFFFFFFFF;
            }

            return static_cast<uint32_t>(std::llround(normalized * MaximumUnsignedValue));
        }

        void AppendResourceChoice(_In_ collections::IVector<foundation::IInspectable> const& items, _In_ std::wstring_view key) noexcept
        {
            ::midiapp::AppendChoice(items, res::GetString(key));
        }

        bool IsIndexValid(int32_t index, size_t count) noexcept
        {
            return index >= 0 && static_cast<size_t>(index) < count;
        }

        // "German (Germany) - QWERTZ". The letters matter more than the language here: they
        // are what a player compares against their own key caps.
        winrt::hstring DescribeKeyboardLayout(native::InstalledKeyboardLayout const& layout) noexcept
        {
            try
            {
                if (!layout.LanguageName.empty() && !layout.KeySignature.empty())
                {
                    return res::FormatString(
                        L"ComputerKeyboardLayoutChoiceFormat", layout.LanguageName, layout.KeySignature);
                }

                if (!layout.LanguageName.empty())
                {
                    return winrt::hstring{ layout.LanguageName };
                }

                if (!layout.KeySignature.empty())
                {
                    return winrt::hstring{ layout.KeySignature };
                }

                // a layout Windows will not describe still has to be selectable
                return winrt::hstring{ std::format(L"{:08X}", layout.Identifier) };
            }
            catch (...)
            {
                return {};
            }
        }

        // the strip trims to one line, so anything longer than a few words needs a tooltip
        void SetStripText(
            controls::TextBlock const& block,
            winrt::hstring const& text,
            winrt::hstring const& toolTip = {}) noexcept
        {
            try
            {
                block.Text(text);

                auto const& tip = toolTip.empty() ? text : toolTip;

                controls::ToolTipService::SetToolTip(block,
                    tip.empty() ? nullptr : winrt::box_value(tip));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to set the status text.")
        }
    }

    MainWindow::MainWindow()
    {
        InitializeComponent();

        m_dispatcherQueue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();

        // The MIDI-CI code is shared with MIDI Sequencer, so its errors come back here to be
        // logged as the keyboard's own.
        midiapp::SetMidiCiErrorHandler([](std::wstring_view message, winrt::hresult code)
        {
            std::wstring const text{ message };
            winrt::hresult_error const error{ code };
            MIDIAPP_LOG_HRESULT_EXCEPTION(error, text.c_str());
        });
    }

    void MainWindow::RestoreWindowPlacement() noexcept
    {
        auto placement = native::AppSettings::Current().WindowPlacement();

        // A window opened while another keyboard is already open goes a step down and to the
        // right of the saved spot, so the two don't sit exactly on top of each other and look
        // like one. With nothing saved, Windows already staggers new windows by itself.
        if (auto const slot = native::KeyboardInstance::WindowSlot(); slot != 0 && placement.Valid)
        {
            auto const step = ::MulDiv(32, static_cast<int>(::GetDpiForSystem()), USER_DEFAULT_SCREEN_DPI);

            placement.X += step * static_cast<int32_t>(slot);
            placement.Y += step * static_cast<int32_t>(slot);
            placement.Maximized = false;
        }

        // static, because this runs before the chrome is initialized
        midiapp::WindowChrome::RestorePlacement(*this, placement, 1320, 560);
    }

    _Use_decl_annotations_
    void MainWindow::OnRootLoaded(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            InitializeBrushes();
            InitializeWindowChrome();

            // So a second plain launch brings this window forward rather than opening another.
            native::KeyboardInstance::PublishMainWindow(m_chrome.WindowHandle());

            InitializeChoiceLists();
            InitializeControlsFromSettings();

            m_arpeggiator.Initialize(
                m_dispatcherQueue,
                [this](int32_t note, uint16_t velocity)
                {
                    m_arpeggiatorSoundingNote = note;
                    SendNoteOnNow(note, velocity);
                    RefreshKeyGlow(note);
                },
                [this](int32_t note)
                {
                    if (m_arpeggiatorSoundingNote == note)
                    {
                        m_arpeggiatorSoundingNote = -1;
                    }

                    SendNoteOffNow(note);
                    RefreshKeyGlow(note);
                });

            // a player can change Windows keyboard layouts while this window is in the
            // background, and the letters drawn on the keys have to follow
            Activated([weak = get_weak()](auto&&, xaml::WindowActivatedEventArgs const& activation)
                {
                    if (activation.WindowActivationState() == xaml::WindowActivationState::Deactivated)
                    {
                        return;
                    }

                    if (auto strong = weak.get())
                    {
                        strong->RefreshKeyLabelsIfLayoutChanged();
                    }
                });

            Closed([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->EndAllNotes();
                        strong->m_arpeggiator.Shutdown();
                        strong->StopEndpointWatcher();

                        if (strong->m_programListRetryTimer != nullptr)
                        {
                            strong->m_programListRetryTimer.Stop();
                            strong->m_programListRetryTimer = nullptr;
                        }

                        if (strong->m_programListQuery != nullptr)
                        {
                            strong->m_programListQuery->Cancel();
                            strong->m_programListQuery = nullptr;
                        }

                        if (strong->m_drumNoteMapQuery != nullptr)
                        {
                            strong->m_drumNoteMapQuery->Cancel();
                            strong->m_drumNoteMapQuery = nullptr;
                        }

                        // Withdraws this app's identifier, which is how anything watching learns
                        // it has gone rather than waiting for it to time out.
                        strong->m_ciPresence.Close();

                        // Only the first window remembers where it was. An extra one was put out of
                        // the way on purpose, and saving that would move every later launch.
                        if (native::KeyboardInstance::WindowSlot() == 0)
                        {
                            strong->m_chrome.SavePlacement();
                        }

                        ::midiapp::ThemeBrushes::Current().RemoveSource(strong->ThemeBrushSource());
                        strong->m_chrome.Shutdown();
                        strong->ShutdownAsync();
                    }
                });

            m_initialized = true;

            RebuildKeyboard();
            UpdateOctaveDisplay();
            UpdatePatchDisplay();
            UpdateRibbonsFromValues();

            StartEndpointWatcher();

            ReconnectAsync();

            // the keyboard itself takes the focus, so the computer keyboard plays notes
            // without the player having to click anything first
            FocusKeyboard();
            UpdateComputerKeyState();

            midiapp::ServiceUnavailableStrings serviceStrings{};
            serviceStrings.Title = res::GetString(L"MidiServiceUnavailableTitle");
            serviceStrings.LegacyApiModeMessage = res::GetString(L"MidiServiceUnavailableLegacyMessage");
            serviceStrings.UnavailableMessage = res::GetString(L"MidiServiceUnavailableMessage");
            serviceStrings.CloseButton = res::GetString(L"MidiServiceUnavailableClose");

            midiapp::EnsureMidiServiceOrExplainAsync(RootGrid().XamlRoot(), serviceStrings);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish loading the window.")
    }

    void MainWindow::InitializeBrushes() noexcept
    {
        try
        {
            // ApplyKeyColors gives these their colors
            m_whiteKeyBrush = MakeVerticalGradient(Color{}, Color{});
            m_blackKeyBrush = MakeVerticalGradient(Color{}, Color{});
            m_whiteKeyTextBrush = media::SolidColorBrush{};
            m_blackKeyTextBrush = media::SolidColorBrush{};
            m_whiteKeyLineBrush = media::SolidColorBrush{};
            m_blackKeyLineBrush = media::SolidColorBrush{};

            ApplyKeyColors();

            m_glowBrush = LookupBrush(L"AccentFillColorDefaultBrush");

            if (m_glowBrush == nullptr)
            {
                m_glowBrush = MakeSolidBrush(MakeColor(0, 153, 204));
            }

            m_glowColor = MakeColor(0, 153, 204);

            if (auto const solid = m_glowBrush.try_as<media::SolidColorBrush>())
            {
                m_glowColor = solid.Color();
            }

            KeyboardFrame().Background(MakeVerticalGradient(MakeColor(26, 26, 30), MakeColor(12, 12, 14)));

            // the frame doubles as the focus indicator: accent while the computer keys will
            // play, plain while a control that wants the keystrokes has them
            m_keyboardFrameBrush = MakeSolidBrush(MakeColor(0, 0, 0, 140));
            m_keyboardFrameFocusBrush = m_glowBrush;

            KeyboardFrame().BorderBrush(m_keyboardFrameBrush);

            auto const trackBrush = MakeVerticalGradient(MakeColor(20, 20, 24), MakeColor(38, 38, 44));
            auto const trackBorder = MakeSolidBrush(MakeColor(0, 0, 0, 140));

            PitchRibbonTrack().Background(trackBrush);
            PitchRibbonTrack().BorderBrush(trackBorder);

            ModRibbonTrack().Background(MakeVerticalGradient(MakeColor(20, 20, 24), MakeColor(38, 38, 44)));
            ModRibbonTrack().BorderBrush(MakeSolidBrush(MakeColor(0, 0, 0, 140)));

            PitchRibbonCenterMark().Fill(MakeSolidBrush(MakeColor(150, 150, 158)));
            PitchRibbonLight().Fill(m_glowBrush);
            ModRibbonLight().Fill(m_glowBrush);

            m_pitchRibbon.Track = PitchRibbonCanvas();
            m_pitchRibbon.Light = PitchRibbonLight();
            m_pitchRibbon.GlowHost = PitchRibbonGlowHost();

            m_modRibbon.Track = ModRibbonCanvas();
            m_modRibbon.Light = ModRibbonLight();
            m_modRibbon.GlowHost = ModRibbonGlowHost();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the keyboard brushes.")
    }

    void MainWindow::ApplyKeyColors() noexcept
    {
        try
        {
            if (m_whiteKeyBrush == nullptr || m_blackKeyBrush == nullptr ||
                m_whiteKeyTextBrush == nullptr || m_blackKeyTextBrush == nullptr ||
                m_whiteKeyLineBrush == nullptr || m_blackKeyLineBrush == nullptr)
            {
                return;
            }

            auto const& settings = native::AppSettings::Current();

            PaintKeyBrushes(m_whiteKeyBrush, m_whiteKeyTextBrush, m_whiteKeyLineBrush,
                settings.UseCustomWhiteKeyColor()
                    ? native::MakeKeyPalette(settings.WhiteKeyColorArgb())
                    : WithKeyLines(BuiltInWhiteKeys, native::AppSettings::DefaultWhiteKeyColorArgb));

            PaintKeyBrushes(m_blackKeyBrush, m_blackKeyTextBrush, m_blackKeyLineBrush,
                settings.UseCustomBlackKeyColor()
                    ? native::MakeKeyPalette(settings.BlackKeyColorArgb())
                    : WithKeyLines(BuiltInBlackKeys, native::AppSettings::DefaultBlackKeyColorArgb));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the key colors.")
    }

    void MainWindow::InitializeWindowChrome() noexcept
    {
        try
        {
            Title(res::GetString(L"AppDisplayName"));
            AppTitleTextBlock().Text(res::GetString(L"AppDisplayName"));

            midiapp::ApplyPreviewBadgeVisibility(PreviewChiclet());

            midiapp::MakeLiveStatusRegion(ProgramListStatusText());

            midiapp::WindowChromeElements elements{};

            elements.Window = *this;
            elements.Root = RootGrid();
            elements.Fill = WindowFill();
            elements.Tint = WindowTint();
            elements.TitleBar = AppTitleBar();
            elements.LeftInset = TitleBarLeftInsetColumn();
            elements.RightInset = TitleBarRightInsetColumn();

            // Before the chrome applies the saved theme, so the brushes start in that theme.
            ::midiapp::ThemeBrushes::Current().AddSource(ThemeBrushSource());
            RootGrid().ActualThemeChanged([](auto&&, auto&&)
                {
                    ::midiapp::ThemeBrushes::Current().Refresh();
                });

            m_chrome.Initialize(elements, native::AppSettings::Current());
            m_chrome.SetWindowIconFromResource(IDI_APPICON);

            // Lists, other pop-ups, and the patch flyout take on the context menus' tinted look, so
            // they match the window.
            midiapp::UseMenuBackdropForLists();
            midiapp::UseMenuBackdrop(PatchButton().Flyout());

            // The number boxes' spin buttons pop up for a finger or a pen, not for the mouse.
            midiapp::UseTouchSpinButtons({ ArpBpmBox(), BaseOctaveBox(), OctaveCountBox(), TransposeBox(), MinimumKeyWidthBox(),
                VelocityMinimumBox(), VelocityMaximumBox(), FixedVelocityBox(), PerNoteControllerBox() });

            // 32px source for a 16px slot, so it stays crisp on a high DPI display
            AppTitleBarIcon().Source(midiapp::WindowChrome::LoadIconImageSource(IDI_APPICON, 32));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the window chrome.")
    }

    void MainWindow::InitializeChoiceLists() noexcept
    {
        try
        {
            m_endpoints = winrt::single_threaded_observable_vector<appshared::EndpointChoice>();
            m_groups = winrt::single_threaded_observable_vector<appshared::NamedChoice>();

            EndpointComboBox().ItemsSource(m_endpoints);
            GroupComboBox().ItemsSource(m_groups);

            EndpointComboBox().PlaceholderText(res::GetString(L"EndpointComboBoxPlaceholder"));

            auto channels = winrt::single_threaded_vector<foundation::IInspectable>();
            for (int32_t channel = 1; channel <= 16; channel++)
            {
                ::midiapp::AppendChoice(channels, res::FormatString(L"ChannelChoiceFormat", channel));
            }
            ChannelComboBox().ItemsSource(channels);

            auto arpModes = winrt::single_threaded_vector<foundation::IInspectable>();
            AppendResourceChoice(arpModes, L"ArpModeOff");
            AppendResourceChoice(arpModes, L"ArpModeUp");
            AppendResourceChoice(arpModes, L"ArpModeUpDown");
            AppendResourceChoice(arpModes, L"ArpModeUpDownRepeat");
            AppendResourceChoice(arpModes, L"ArpModeDown");
            AppendResourceChoice(arpModes, L"ArpModeRandom");
            AppendResourceChoice(arpModes, L"ArpModeAsPlayed");
            ArpModeComboBox().ItemsSource(arpModes);

            auto arpRates = winrt::single_threaded_vector<foundation::IInspectable>();
            AppendResourceChoice(arpRates, L"ArpRateQuarter");
            AppendResourceChoice(arpRates, L"ArpRateEighth");
            AppendResourceChoice(arpRates, L"ArpRateEighthTriplet");
            AppendResourceChoice(arpRates, L"ArpRateSixteenth");
            AppendResourceChoice(arpRates, L"ArpRateSixteenthTriplet");
            AppendResourceChoice(arpRates, L"ArpRateThirtySecond");
            ArpRateComboBox().ItemsSource(arpRates);

            auto ribbons = winrt::single_threaded_vector<foundation::IInspectable>();
            AppendResourceChoice(ribbons, L"RibbonPositionLeft");
            AppendResourceChoice(ribbons, L"RibbonPositionRight");
            AppendResourceChoice(ribbons, L"RibbonPositionDisabled");
            RibbonPositionComboBox().ItemsSource(ribbons);

            auto velocityModes = winrt::single_threaded_vector<foundation::IInspectable>();
            AppendResourceChoice(velocityModes, L"VelocityModeKeyLocation");
            AppendResourceChoice(velocityModes, L"VelocityModeFixed");
            AppendResourceChoice(velocityModes, L"VelocityModeOff");
            VelocityModeComboBox().ItemsSource(velocityModes);

            auto pressureModes = winrt::single_threaded_vector<foundation::IInspectable>();
            AppendResourceChoice(pressureModes, L"KeyPressureOff");
            AppendResourceChoice(pressureModes, L"KeyPressurePerNote");
            AppendResourceChoice(pressureModes, L"KeyPressureChannel");
            AppendResourceChoice(pressureModes, L"KeyPressurePoly");
            AppendResourceChoice(pressureModes, L"KeyPressureModWheel");
            KeyPressureComboBox().ItemsSource(pressureModes);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the choice lists.")
    }

    void MainWindow::InitializeControlsFromSettings() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            m_suppressArpHandlers = true;
            m_suppressConnectionHandlers = true;

            // only the controls that are visible from the start; the settings panel is
            // populated the first time it is opened, and the destination and group lists as
            // the endpoints arrive
            ChannelComboBox().SelectedIndex(static_cast<int32_t>(settings.TransmitChannelNumber()) - 1);

            ArpModeComboBox().SelectedIndex(static_cast<int32_t>(settings.Arpeggiator()));
            ArpRateComboBox().SelectedIndex(static_cast<int32_t>(settings.ArpeggiatorRate()));
            ArpBpmBox().Value(settings.ArpeggiatorBpm());

            LatchToggle().IsChecked(settings.Latch());

            AlwaysOnTopToggle().IsChecked(settings.AlwaysOnTop());

            ReleaseFlagWhenIdle(&MainWindow::m_suppressArpHandlers);
            ReleaseFlagWhenIdle(&MainWindow::m_suppressConnectionHandlers);

            m_arpeggiator.Rate(settings.ArpeggiatorBpm(), settings.ArpeggiatorRate());
            m_arpeggiator.Mode(settings.Arpeggiator());

            UpdateVelocityLayout();
            UpdateRibbonLayout();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the saved settings.")
    }

    void MainWindow::InitializeSettingsPanelControls() noexcept
    {
        try
        {
            if (m_settingsControlsInitialized)
            {
                return;
            }

            auto const& settings = native::AppSettings::Current();

            m_suppressSettingHandlers = true;

            ShowBaseOctave(BaseOctaveBox(), settings.BaseOctave());
            OctaveCountBox().Value(settings.OctaveCount());
            TransposeBox().Value(settings.Transpose());
            MinimumKeyWidthBox().Value(settings.MinimumWhiteKeyWidth());

            ShowNoteNamesCheckBox().IsChecked(settings.ShowNoteNames());
            ShowDrumNamesCheckBox().IsChecked(settings.ShowDrumNames());
            ShowComputerKeysCheckBox().IsChecked(settings.ShowComputerKeys());
            RetryProgramListCheckBox().IsChecked(settings.RetryProgramListQuery());
            UseMidiCiCheckBox().IsChecked(settings.UseMidiCi());
            RetryProgramListCheckBox().IsEnabled(settings.UseMidiCi());
            SingleWindowCheckBox().IsChecked(settings.SingleWindow());

            MiddleCHost().Content(midiapp::MakeMiddleCPanel(
                [](std::wstring_view key) { return res::GetString(key); },
                [weak = get_weak()]()
                {
                    if (auto strong = weak.get())
                    {
                        auto const previousSuppress = strong->m_suppressSettingHandlers;
                        strong->m_suppressSettingHandlers = true;
                        ShowBaseOctave(strong->BaseOctaveBox(), native::AppSettings::Current().BaseOctave());
                        strong->m_suppressSettingHandlers = previousSuppress;

                        strong->RebuildKeyboard();
                        strong->UpdateOctaveDisplay();
                    }
                }));

            auto layoutChoices = winrt::single_threaded_vector<foundation::IInspectable>();
            AppendResourceChoice(layoutChoices, L"ComputerKeyboardLayoutAutomatic");

            m_keyboardLayoutChoices = native::InstalledKeyboardLayouts();

            auto selectedLayout = 0;

            for (size_t i = 0; i < m_keyboardLayoutChoices.size(); i++)
            {
                auto const& layout = m_keyboardLayoutChoices[i];

                ::midiapp::AppendChoice(layoutChoices, DescribeKeyboardLayout(layout));

                if (layout.Identifier == settings.ComputerKeyboardLayout())
                {
                    selectedLayout = static_cast<int32_t>(i) + 1;
                }
            }

            ComputerKeyboardLayoutComboBox().ItemsSource(layoutChoices);
            ComputerKeyboardLayoutComboBox().SelectedIndex(selectedLayout);

            RibbonPositionComboBox().SelectedIndex(static_cast<int32_t>(settings.Ribbons()));
            VelocityModeComboBox().SelectedIndex(static_cast<int32_t>(settings.Velocity()));
            VelocityMinimumBox().Value(settings.VelocityMinimum());
            VelocityMaximumBox().Value(settings.VelocityMaximum());
            FixedVelocityBox().Value(settings.FixedVelocity());

            KeyPressureComboBox().SelectedIndex(static_cast<int32_t>(settings.KeyPressure()));
            PerNoteControllerBox().Value(settings.PerNoteControllerIndex());

            m_settingsControlsInitialized = true;

            ReleaseFlagWhenIdle(&MainWindow::m_suppressSettingHandlers);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fill in the settings panel.")
    }

    // Templates are applied during the layout pass that follows, and the controls raise their
    // change events from there, so suppression has to outlive this call.
    _Use_decl_annotations_
    void MainWindow::ReleaseFlagWhenIdle(bool MainWindow::* flag) noexcept
    {
        auto released = false;

        try
        {
            if (m_dispatcherQueue != nullptr)
            {
                released = m_dispatcherQueue.TryEnqueue(
                    winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                    [weak = get_weak(), flag]()
                    {
                        if (auto strong = weak.get())
                        {
                            strong.get()->*flag = false;
                        }
                    });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to queue the settings handler release.")

        if (!released)
        {
            this->*flag = false;
        }
    }

    // ------------------------------------------------------------------------------------
    // Endpoints
    // ------------------------------------------------------------------------------------

    void MainWindow::StartEndpointWatcher() noexcept
    {
        try
        {
            m_watcher = midi2enum::MidiEndpointDeviceWatcher::Create(
                midi2enum::MidiEndpointDeviceInformationFilters::AllStandardEndpoints);

            if (m_watcher == nullptr)
            {
                return;
            }

            auto const refresh = [weak = get_weak(), queue = m_dispatcherQueue]()
                {
                    if (queue == nullptr)
                    {
                        return;
                    }

                    queue.TryEnqueue([weak]()
                        {
                            if (auto strong = weak.get())
                            {
                                strong->RefreshEndpointList();
                            }
                        });
                };

            m_watcherAddedToken = m_watcher.Added([refresh](auto&&, auto&&) { refresh(); });
            m_watcherRemovedToken = m_watcher.Removed([refresh](auto&&, auto&&) { refresh(); });
            m_watcherUpdatedToken = m_watcher.Updated([refresh](auto&&, auto&&) { refresh(); });

            // Devices arrive one at a time, so only this tells us the absence of a device is
            // real rather than just "not enumerated yet".
            m_watcherEnumerationCompletedToken = m_watcher.EnumerationCompleted(
                [weak = get_weak(), queue = m_dispatcherQueue](auto&&, auto&&)
                {
                    if (queue == nullptr)
                    {
                        return;
                    }

                    queue.TryEnqueue([weak]()
                        {
                            if (auto strong = weak.get())
                            {
                                strong->m_endpointListReady = true;
                                strong->RefreshEndpointList();
                            }
                        });
                });

            m_watcher.Start();

            RefreshEndpointList();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start the endpoint device watcher.")
    }

    void MainWindow::StopEndpointWatcher() noexcept
    {
        try
        {
            if (m_watcher == nullptr)
            {
                return;
            }

            m_watcher.Added(m_watcherAddedToken);
            m_watcher.Removed(m_watcherRemovedToken);
            m_watcher.Updated(m_watcherUpdatedToken);

            m_watcher.Stop();
            m_watcher = nullptr;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the endpoint device watcher.")
    }

    void MainWindow::RefreshEndpointList() noexcept
    {
        try
        {
            if (m_watcher == nullptr || m_endpoints == nullptr)
            {
                return;
            }

            auto const& settings = native::AppSettings::Current();
            auto const devices = midiapp::SortedEndpoints(m_watcher);

            auto const previousSelection = winrt::hstring{ settings.EndpointDeviceId() };

            auto const previousSuppress = m_suppressConnectionHandlers;
            m_suppressConnectionHandlers = true;

            m_endpoints.Clear();
            m_endpointDevices.clear();

            for (auto const& device : devices)
            {
                winrt::hstring imagePath{};

                if (auto const userInfo = device.GetUserSuppliedInfo())
                {
                    imagePath = midiapp::ResolveEndpointImagePath(userInfo.ImageFileName());
                }

                m_endpoints.Append(winrt::make<appshared::implementation::EndpointChoice>(
                    device.Name(), device.EndpointDeviceId(), imagePath));

                m_endpointDevices.push_back(device);
            }

            auto desiredEndpointId = previousSelection;

            auto const& options = App::StartupOptions();

            if (!m_startupOptionsApplied && !options.HasError && !options.ShowHelp &&
                !options.EndpointDeviceId.empty())
            {
                desiredEndpointId = winrt::hstring{ options.EndpointDeviceId };
            }

            int32_t selectedIndex{ -1 };

            for (uint32_t i = 0; i < m_endpoints.Size(); i++)
            {
                if (midiapp::EndpointIdsMatch(m_endpoints.GetAt(i).EndpointDeviceId(), desiredEndpointId))
                {
                    selectedIndex = static_cast<int32_t>(i);
                    break;
                }
            }

            EndpointComboBox().SelectedIndex(selectedIndex);

            m_suppressConnectionHandlers = previousSuppress;

            RefreshGroupList();

            // A device coming back should just start working again. Nothing else in the app
            // offers a way to reconnect, and hunting for one mid-session is no good.
            auto const presentNow = selectedIndex >= 0;

            if (!m_endpointListReady)
            {
                // still enumerating; absence here means nothing yet
                m_endpointWasPresent = presentNow;
            }
            else
            {
                if (presentNow && !m_endpointWasPresent && !m_reconnectInProgress)
                {
                    ReconnectAsync();
                }

                m_endpointWasPresent = presentNow;
            }

            if (!m_startupOptionsApplied && selectedIndex >= 0 && !options.EndpointDeviceId.empty())
            {
                m_startupOptionsApplied = true;

                native::AppSettings::Current().EndpointDeviceId(options.EndpointDeviceId);

                if (options.GroupNumber.has_value())
                {
                    native::AppSettings::Current().TransmitGroupNumber(options.GroupNumber.value());
                }

                if (options.ChannelNumber.has_value())
                {
                    native::AppSettings::Current().TransmitChannelNumber(options.ChannelNumber.value());
                }

                if (!options.ProgramsEndpointDeviceId.empty())
                {
                    m_programsEndpointId = options.ProgramsEndpointDeviceId;
                    m_programsGroupIndex = static_cast<uint8_t>(options.ProgramsGroupNumber.value_or(1) - 1);
                    m_programsForEndpointId = options.EndpointDeviceId;
                }

                InitializeControlsFromSettings();

                // connecting first, for the reason given in OnEndpointSelectionChanged
                ReconnectAsync();
                RefreshGroupList();
            }

            winrt::hstring const savedEndpointId{ settings.EndpointDeviceId() };

            if (selectedIndex >= 0)
            {
                auto const choice = m_endpoints.GetAt(static_cast<uint32_t>(selectedIndex));
                auto const name = choice.DisplayName();

                if (midiapp::EndpointIdsMatch(choice.EndpointDeviceId(), savedEndpointId) &&
                    settings.EndpointName() != std::wstring_view{ name })
                {
                    native::AppSettings::Current().EndpointName(std::wstring{ name });
                }
            }

            // A destination that is away keeps its name in the picker, dimmed, so it is clear
            // which device the keyboard is waiting for.
            auto const showAwayName = selectedIndex < 0 &&
                !settings.EndpointName().empty() &&
                midiapp::EndpointIdsMatch(desiredEndpointId, savedEndpointId);

            EndpointComboBox().PlaceholderText(showAwayName
                ? winrt::hstring{ settings.EndpointName() }
                : res::GetString(L"EndpointComboBoxPlaceholder"));

            // the list is what says whether the device is still here
            if (m_reconnectInProgress)
            {
                ShowConnectingState();
            }
            else
            {
                UpdateConnectionDisplay(m_lastConnectResult);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the endpoint list.")
    }

    void MainWindow::RefreshGroupList() noexcept
    {
        try
        {
            auto const endpointIndex = EndpointComboBox().SelectedIndex();
            auto const previousGroupNumber = native::AppSettings::Current().TransmitGroupNumber();

            auto const previousSuppress = m_suppressConnectionHandlers;
            m_suppressConnectionHandlers = true;

            m_groups.Clear();

            if (IsIndexValid(endpointIndex, m_endpointDevices.size()))
            {
                auto const& endpoint = m_endpointDevices[static_cast<size_t>(endpointIndex)];
                auto const declared = midiapp::DeclaredGroups(endpoint);

                for (uint8_t groupIndex = 0; groupIndex < 16; groupIndex++)
                {
                    if (!declared[groupIndex])
                    {
                        continue;
                    }

                    auto const description = midiapp::DescribeGroup(endpoint, groupIndex);
                    auto const groupNumber = static_cast<int32_t>(groupIndex) + 1;

                    auto const label = description.empty()
                        ? res::FormatString(L"GroupChoiceFormat", groupNumber)
                        : res::FormatString(L"GroupChoiceNamedFormat", groupNumber, description);

                    m_groups.Append(winrt::make<appshared::implementation::NamedChoice>(label, groupNumber));
                }
            }

            int32_t selectedIndex{ m_groups.Size() > 0 ? 0 : -1 };

            for (uint32_t i = 0; i < m_groups.Size(); i++)
            {
                if (m_groups.GetAt(i).Value() == static_cast<int32_t>(previousGroupNumber))
                {
                    selectedIndex = static_cast<int32_t>(i);
                    break;
                }
            }

            GroupComboBox().SelectedIndex(selectedIndex);

            // With the device away there is nothing to pick from, but the group the notes will
            // go to when it is back is still worth showing.
            GroupComboBox().IsEnabled(m_groups.Size() > 0);
            GroupComboBox().PlaceholderText(res::FormatString(L"GroupChoiceFormat",
                static_cast<int32_t>(previousGroupNumber)));

            m_suppressConnectionHandlers = previousSuppress;

            // A device without the saved group plays on the first group it does have, so the
            // picker never shows a group the notes are not going to.
            if (selectedIndex >= 0)
            {
                ChangeTransmitGroup(static_cast<uint32_t>(
                    m_groups.GetAt(static_cast<uint32_t>(selectedIndex)).Value()));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the group list.")
    }

    _Use_decl_annotations_
    void MainWindow::ChangeTransmitGroup(uint32_t groupNumber) noexcept
    {
        try
        {
            auto& settings = native::AppSettings::Current();

            if (groupNumber == settings.TransmitGroupNumber())
            {
                return;
            }

            EndAllNotes();
            settings.TransmitGroupNumber(groupNumber);

            m_ciPresence.Group(ProgramsGroupIndex());

            // a connection on its way up asks for the programs itself once it is through
            if (!m_reconnectInProgress)
            {
                StartProgramListQuery();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the group.")
    }

    // ------------------------------------------------------------------------------------
    // Connection
    // ------------------------------------------------------------------------------------

    winrt::fire_and_forget MainWindow::ReconnectAsync()
    {
        auto strong = get_strong();

        try
        {
            if (m_reconnectInProgress)
            {
                m_reconnectRequested = true;
                co_return;
            }

            m_reconnectInProgress = true;

            native::ConnectResult result{ native::ConnectResult::Success };

            for (;;)
            {
                m_reconnectRequested = false;

                EndAllNotes();
                ShowConnectingState();

                auto const endpointId = native::AppSettings::Current().EndpointDeviceId();

                // Program names from the device the notes end up on, over a connection of their
                // own, when the keyboard was started that way and still plays where it did.
                auto const programsId = ProgramsComeFromAnotherDevice() ? m_programsEndpointId : std::wstring{};

                co_await native::RunOnBackgroundAsync([this, endpointId, programsId, &result]()
                    {
                        result = m_output.ConnectEndpoint(endpointId);

                        if (result == native::ConnectResult::Success && !programsId.empty())
                        {
                            if (m_programsConnection.ConnectEndpoint(programsId) != native::ConnectResult::Success)
                            {
                                MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"Unable to connect to the device for program names.", programsId.c_str());
                            }
                        }
                        else
                        {
                            m_programsConnection.Disconnect();
                        }
                    });

                if (!m_reconnectRequested)
                {
                    break;
                }
            }

            m_reconnectInProgress = false;

            UpdateConnectionDisplay(result);

            if (result == native::ConnectResult::Success)
            {
                SendStartupPatchIfRequested();

                // A new connection starts the retry from the short wait again.
                m_programListRetrySeconds = ProgramListRetrySeconds;

                // Opened before anything is asked, because this is what answers a device that
                // discovers this app rather than the other way round.
                if (native::AppSettings::Current().UseMidiCi())
                {
                    OpenMidiCi();
                }
                else
                {
                    m_ciPresence.Close();
                }

                StartProgramListQuery();
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            m_reconnectInProgress = false;
            MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to connect.");
        }
        catch (...)
        {
            m_reconnectInProgress = false;
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to connect.");
        }
    }

    winrt::fire_and_forget MainWindow::ShutdownAsync()
    {
        auto strong = get_strong();

        try
        {
            // the query holds a callback on the connection, so it has to let go first
            if (m_programListQuery != nullptr)
            {
                m_programListQuery->Cancel();
                m_programListQuery = nullptr;
            }

            if (m_drumNoteMapQuery != nullptr)
            {
                m_drumNoteMapQuery->Cancel();
                m_drumNoteMapQuery = nullptr;
            }

            co_await native::RunOnBackgroundAsync([strong]()
                {
                    strong->m_output.Disconnect();
                    strong->m_programsConnection.Disconnect();
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the MIDI connection.")
    }

    void MainWindow::ShowConnectingState() noexcept
    {
        try
        {
            ConnectionStateDot().Fill(LookupBrush(L"SystemFillColorCautionBrush"));
            SetStripText(ConnectionStatusText(), res::GetString(L"ConnectionConnecting"));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the connecting state.")
    }

    _Use_decl_annotations_
    void MainWindow::UpdateConnectionDisplay(native::ConnectResult result) noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();
            auto const connected = result == native::ConnectResult::Success;

            m_lastConnectResult = result;

            winrt::hstring const endpointId{ settings.EndpointDeviceId() };
            bool endpointFound{ false };

            if (m_endpoints != nullptr)
            {
                for (uint32_t i = 0; i < m_endpoints.Size(); i++)
                {
                    auto const choice = m_endpoints.GetAt(i);

                    if (choice != nullptr &&
                        midiapp::EndpointIdsMatch(choice.EndpointDeviceId(), endpointId))
                    {
                        endpointFound = true;
                        break;
                    }
                }
            }

            // Only the endpoint list can say the device has gone. An open connection outlives
            // it, and connecting to a device that is away fails like any other failure. Either
            // way the keyboard connects again by itself as soon as the device is back.
            if (m_endpointListReady && !endpointFound && !endpointId.empty() &&
                (connected || result == native::ConnectResult::ConnectionFailed))
            {
                ConnectionStateDot().Fill(LookupBrush(L"SystemFillColorCautionBrush"));
                SetStripText(ConnectionStatusText(),
                    res::GetString(L"ConnectionEndpointUnavailable"),
                    res::GetString(L"ConnectionEndpointUnavailableToolTip"));
                return;
            }

            if (connected)
            {
                ConnectionStateDot().Fill(LookupBrush(L"SystemFillColorSuccessBrush"));
                SetStripText(ConnectionStatusText(), res::GetString(L"ConnectionConnected"));
                return;
            }

            wchar_t const* key{ L"ConnectionFailed" };

            switch (result)
            {
            case native::ConnectResult::ServiceUnavailable: key = L"ConnectionServiceUnavailable"; break;
            case native::ConnectResult::NoEndpointChosen: key = L"ConnectionNoEndpoint"; break;
            default: break;
            }

            ConnectionStateDot().Fill(LookupBrush(L"SystemFillColorCriticalBrush"));
            SetStripText(ConnectionStatusText(), res::GetString(key));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the connection state.")
    }

    void MainWindow::UpdateVelocityLayout() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            VelocityRangePanel().Visibility(settings.Velocity() == native::VelocityMode::KeyLocation
                ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            FixedVelocityBox().Visibility(settings.Velocity() == native::VelocityMode::Fixed
                ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            PerNoteControllerBox().Visibility(settings.KeyPressure() == native::KeyPressureMode::PerNoteController
                ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the velocity layout.")
    }

    void MainWindow::UpdateRibbonLayout() noexcept
    {
        try
        {
            auto const position = native::AppSettings::Current().Ribbons();

            if (position == native::RibbonPosition::Disabled)
            {
                RibbonPanel().Visibility(xaml::Visibility::Collapsed);

                // anything the ribbons were holding has to be released, or a synth is left bent
                ApplyPitchValue(0.0, true);
                ApplyModValue(0.0, true);
                return;
            }

            RibbonPanel().Visibility(xaml::Visibility::Visible);

            if (position == native::RibbonPosition::Left)
            {
                controls::Grid::SetColumn(RibbonPanel(), 0);
                RibbonPanel().Margin(xaml::ThicknessHelper::FromLengths(12, 0, 4, 12));
            }
            else
            {
                controls::Grid::SetColumn(RibbonPanel(), 2);
                RibbonPanel().Margin(xaml::ThicknessHelper::FromLengths(4, 0, 12, 12));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to position the ribbons.")
    }

    void MainWindow::UpdateOctaveDisplay() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            auto const first = TransposedNote(FirstNoteNumber());
            auto const last = TransposedNote(FirstNoteNumber() + static_cast<int32_t>(settings.OctaveCount()) * 12);

            OctaveRangeText().Text(res::FormatString(L"OctaveRangeFormat",
                native::NoteName(first), native::NoteName(last)));

            OctaveDownButton().IsEnabled(settings.BaseOctave() > native::AppSettings::MinimumBaseOctave);
            OctaveUpButton().IsEnabled(settings.BaseOctave() < native::AppSettings::MaximumBaseOctave);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the octave display.")
    }

    // ------------------------------------------------------------------------------------
    // Keyboard drawing
    // ------------------------------------------------------------------------------------

    int32_t MainWindow::FirstNoteNumber() const noexcept
    {
        // the base octave is saved numbered with note 60 as C3, so octave n starts at (n + 2) * 12
        return (native::AppSettings::Current().BaseOctave() + 2) * 12;
    }

    _Use_decl_annotations_
    int32_t MainWindow::TransposedNote(int32_t noteNumber) const noexcept
    {
        return noteNumber + native::AppSettings::Current().Transpose();
    }

    _Use_decl_annotations_
    double MainWindow::KeyboardContentWidth(double viewportWidth) const noexcept
    {
        auto const& settings = native::AppSettings::Current();

        auto const needed =
            static_cast<double>(native::WhiteKeyCount(settings.OctaveCount())) *
            static_cast<double>(settings.MinimumWhiteKeyWidth());

        return std::max(viewportWidth, needed);
    }

    _Use_decl_annotations_
    void MainWindow::UpdateKeyboardScrollBar(double viewportWidth, double contentWidth) noexcept
    {
        try
        {
            auto const bar = KeyboardScrollBar();
            auto const hidden = contentWidth - viewportWidth;

            auto const restore = wil::scope_exit([this]() noexcept { m_suppressScrollHandler = false; });
            m_suppressScrollHandler = true;

            if (hidden <= 0.5)
            {
                m_keyboardScrollOffset = 0.0;
                bar.Value(0.0);
                bar.Visibility(xaml::Visibility::Collapsed);
                return;
            }

            m_keyboardScrollOffset = std::clamp(m_keyboardScrollOffset, 0.0, hidden);

            bar.Maximum(hidden);
            bar.ViewportSize(viewportWidth);
            bar.LargeChange(viewportWidth * 0.9);
            bar.SmallChange(contentWidth /
                std::max(1.0, static_cast<double>(
                    native::WhiteKeyCount(native::AppSettings::Current().OctaveCount()))));
            bar.Value(m_keyboardScrollOffset);
            bar.Visibility(xaml::Visibility::Visible);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the keyboard scroll bar.")
    }

    void MainWindow::RebuildKeyboard() noexcept
    {
        try
        {
            if (!m_initialized)
            {
                return;
            }

            EndAllNotes();

            auto const canvas = KeyboardCanvas();

            canvas.Children().Clear();
            m_keys.clear();
            m_keyGeometry.clear();

            auto const& settings = native::AppSettings::Current();

            auto const width = std::max(1.0, canvas.ActualWidth());
            auto const height = std::max(1.0, canvas.ActualHeight());

            m_keyGeometry = native::BuildKeyboard(
                FirstNoteNumber(), settings.OctaveCount(), KeyboardContentWidth(width), height);

            m_keys.reserve(m_keyGeometry.size());

            for (size_t i = 0; i < m_keyGeometry.size(); i++)
            {
                KeyVisual key{};

                controls::Grid inner{};

                key.Glow = shapes::Rectangle{};
                key.Glow.Fill(m_glowBrush);
                key.Glow.Opacity(0.0);
                key.Glow.IsHitTestVisible(false);

                controls::StackPanel labels{};
                labels.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                labels.VerticalAlignment(xaml::VerticalAlignment::Bottom);
                labels.IsHitTestVisible(false);

                key.ComputerKeyLabel = controls::TextBlock{};
                key.ComputerKeyLabel.TextAlignment(xaml::TextAlignment::Center);
                key.ComputerKeyLabel.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                key.NoteLabel = controls::TextBlock{};
                key.NoteLabel.TextAlignment(xaml::TextAlignment::Center);
                key.NoteLabel.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                // the drum name sits between the computer key and the note, turned to run up the key
                key.DrumLabel = controls::TextBlock{};
                key.DrumLabel.TextWrapping(xaml::TextWrapping::NoWrap);
                key.DrumLabel.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                key.DrumLabel.RenderTransformOrigin(foundation::Point{ 0.5f, 0.5f });

                media::RotateTransform turn{};
                turn.Angle(-90.0);
                key.DrumLabel.RenderTransform(turn);

                key.DrumLabelHost = controls::Canvas{};
                key.DrumLabelHost.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                key.DrumLabelHost.Visibility(xaml::Visibility::Collapsed);
                key.DrumLabelHost.Children().Append(key.DrumLabel);

                labels.Children().Append(key.ComputerKeyLabel);
                labels.Children().Append(key.DrumLabelHost);
                labels.Children().Append(key.NoteLabel);

                inner.Children().Append(key.Glow);
                inner.Children().Append(labels);

                key.Body = controls::Border{};
                key.Body.Child(inner);
                key.Body.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
                key.Body.BorderBrush(m_keyGeometry[i].IsBlack ? m_blackKeyLineBrush : m_whiteKeyLineBrush);

                canvas.Children().Append(key.Body);

                m_keys.push_back(key);
            }

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the keyboard.")
    }

    void MainWindow::LayoutKeyboard() noexcept
    {
        try
        {
            if (m_keys.empty())
            {
                return;
            }

            auto const canvas = KeyboardCanvas();
            auto const& settings = native::AppSettings::Current();

            auto const width = std::max(1.0, canvas.ActualWidth());
            auto const height = std::max(1.0, canvas.ActualHeight());
            auto const contentWidth = KeyboardContentWidth(width);

            // keys scrolled past the edge must not paint over the ribbons beside the frame
            media::RectangleGeometry clip{};
            clip.Rect(foundation::Rect{
                0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) });
            canvas.Clip(clip);

            UpdateKeyboardScrollBar(width, contentWidth);

            m_keyGeometry = native::BuildKeyboard(
                FirstNoteNumber(), settings.OctaveCount(), contentWidth, height);

            if (m_keyGeometry.size() != m_keys.size())
            {
                return;
            }

            auto const whiteWidth = contentWidth / static_cast<double>(native::WhiteKeyCount(settings.OctaveCount()));

            auto const noteFontSize = std::clamp(whiteWidth * 0.26, 6.0, 13.0);
            auto const computerFontSize = std::clamp(whiteWidth * 0.28, 6.0, 14.0);

            // below this the text is unreadable and just makes the keys look dirty
            auto const roomForLabels = whiteWidth >= 22.0 && height >= 70.0;

            auto const showNotes = settings.ShowNoteNames() && roomForLabels;
            auto const showComputerKeys = settings.ShowComputerKeys() && roomForLabels;

            auto const cornerRadius = std::clamp(whiteWidth * 0.16, 2.0, 6.0);

            m_keyLabelLayout = ResolveKeyLabelLayout();

            for (size_t i = 0; i < m_keys.size(); i++)
            {
                auto const& geometry = m_keyGeometry[i];
                auto& key = m_keys[i];

                controls::Canvas::SetLeft(key.Body, geometry.Left - m_keyboardScrollOffset);
                controls::Canvas::SetTop(key.Body, geometry.Top);

                key.Body.Width(geometry.Width);
                key.Body.Height(geometry.Height);
                key.Body.Background(geometry.IsBlack ? m_blackKeyBrush : m_whiteKeyBrush);
                key.Body.CornerRadius(xaml::CornerRadiusHelper::FromRadii(0, 0, cornerRadius, cornerRadius));

                auto const textBrush = geometry.IsBlack ? m_blackKeyTextBrush : m_whiteKeyTextBrush;

                auto const displayedNote = TransposedNote(geometry.NoteNumber);

                key.NoteLabel.Foreground(textBrush);
                LayoutNoteLabel(key, geometry, displayedNote, showNotes, noteFontSize);

                auto const computerKey = native::ComputerKeyLabel(
                    geometry.NoteNumber - FirstNoteNumber(), m_keyLabelLayout);

                key.ComputerKeyLabel.Foreground(textBrush);
                key.ComputerKeyLabel.FontSize(computerFontSize);
                key.ComputerKeyLabel.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                key.ComputerKeyLabel.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 2));

                if (showComputerKeys && !computerKey.empty())
                {
                    key.ComputerKeyLabel.Text(winrt::hstring{ computerKey });
                    key.ComputerKeyLabel.Visibility(xaml::Visibility::Visible);
                }
                else
                {
                    key.ComputerKeyLabel.Visibility(xaml::Visibility::Collapsed);
                }

                // last, because it takes whatever room the other two leave
                LayoutDrumLabel(key, geometry, displayedNote, roomForLabels, textBrush);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the keyboard.")
    }

    _Use_decl_annotations_
    int32_t MainWindow::KeyIndexForNote(int32_t noteNumber) const noexcept
    {
        for (size_t i = 0; i < m_keyGeometry.size(); i++)
        {
            if (TransposedNote(m_keyGeometry[i].NoteNumber) == noteNumber)
            {
                return static_cast<int32_t>(i);
            }
        }

        return -1;
    }

    _Use_decl_annotations_
    void MainWindow::SetKeyGlow(KeyVisual& key, double opacity, bool fade) noexcept
    {
        try
        {
            if (key.Glow == nullptr)
            {
                return;
            }

            if (key.FadeOut == nullptr)
            {
                animation::DoubleAnimation fadeAnimation{};

                fadeAnimation.To(0.0);
                fadeAnimation.Duration(xaml::Duration{
                    foundation::TimeSpan{ KeyFadeMilliseconds * TicksPerMillisecond },
                    xaml::DurationType::TimeSpan });

                animation::Storyboard storyboard{};
                storyboard.Children().Append(fadeAnimation);

                animation::Storyboard::SetTarget(fadeAnimation, key.Glow);
                animation::Storyboard::SetTargetProperty(fadeAnimation, L"Opacity");

                key.FadeOut = storyboard;
            }

            // a storyboard holds its end value, so a direct opacity set is ignored until it stops
            key.FadeOut.Stop();

            if (fade)
            {
                key.FadeOut.Begin();
                return;
            }

            key.Glow.Opacity(opacity);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to light the key.")
    }

    _Use_decl_annotations_
    void MainWindow::RefreshKeyGlow(int32_t noteNumber) noexcept
    {
        try
        {
            auto const index = KeyIndexForNote(noteNumber);

            if (!IsIndexValid(index, m_keys.size()))
            {
                return;
            }

            auto& key = m_keys[static_cast<size_t>(index)];

            if (m_arpeggiatorSoundingNote == noteNumber)
            {
                SetKeyGlow(key, HeldKeyGlowOpacity, false);
                return;
            }

            if (IsNoteSounding(noteNumber))
            {
                SetKeyGlow(key,
                    m_arpeggiator.IsEnabled() ? ChordKeyGlowOpacity : HeldKeyGlowOpacity, false);
                return;
            }

            SetKeyGlow(key, 0.0, true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the key.")
    }

    // ------------------------------------------------------------------------------------
    // Notes
    // ------------------------------------------------------------------------------------

    uint8_t MainWindow::TransmitGroupIndex() const noexcept
    {
        return static_cast<uint8_t>(native::AppSettings::Current().TransmitGroupNumber() - 1);
    }

    uint8_t MainWindow::TransmitChannelIndex() const noexcept
    {
        return static_cast<uint8_t>(native::AppSettings::Current().TransmitChannelNumber() - 1);
    }

    bool MainWindow::ProgramsComeFromAnotherDevice() const noexcept
    {
        try
        {
            return !m_programsEndpointId.empty() &&
                midiapp::EndpointIdsMatch(winrt::hstring{ native::AppSettings::Current().EndpointDeviceId() }, winrt::hstring{ m_programsForEndpointId });
        }
        catch (...)
        {
            return false;
        }
    }

    uint8_t MainWindow::ProgramsGroupIndex() const noexcept
    {
        return ProgramsComeFromAnotherDevice() ? m_programsGroupIndex : TransmitGroupIndex();
    }

    void MainWindow::UpdateProgramListHeader() noexcept
    {
        try
        {
            if (!m_patchControlsInitialized)
            {
                return;
            }

            // The header from the resources, kept before it's ever replaced.
            if (m_programListHeader.empty())
            {
                m_programListHeader = winrt::unbox_value_or<winrt::hstring>(ProgramListComboBox().Header(), L"");
            }

            auto header = m_programListHeader;

            if (ProgramsComeFromAnotherDevice() && m_programsConnection.IsConnected())
            {
                std::wstring name{ m_programsEndpointId };

                for (auto const& device : m_endpointDevices)
                {
                    if (midiapp::EndpointIdsMatch(device.EndpointDeviceId(), winrt::hstring{ m_programsEndpointId }))
                    {
                        name = std::wstring{ device.Name() };
                        break;
                    }
                }

                header = res::FormatString(L"ProgramListFromFormat", name);
            }

            ProgramListComboBox().Header(winrt::box_value(header));
            xaml::Automation::AutomationProperties::SetName(ProgramListComboBox(), header);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to say where the program names come from.")
    }

    _Use_decl_annotations_
    uint16_t MainWindow::VelocityForKey(native::KeyGeometry const& key, double y) const noexcept
    {
        auto const& settings = native::AppSettings::Current();

        switch (settings.Velocity())
        {
        case native::VelocityMode::Off:
            return 0xFFFF;

        case native::VelocityMode::Fixed:
            return static_cast<uint16_t>(native::ScaleUpValue(settings.FixedVelocity(), 7, 16));

        default:
            break;
        }

        auto const travel = std::max(1.0, key.Height);
        auto const position = std::clamp((y - key.Top) / travel, 0.0, 1.0);

        auto const low = static_cast<double>(settings.VelocityMinimum());
        auto const high = static_cast<double>(settings.VelocityMaximum());

        // the closer to the player, the harder the note
        auto const velocity7 = static_cast<uint32_t>(std::lround(low + ((high - low) * position)));

        return static_cast<uint16_t>(native::ScaleUpValue(
            std::clamp(velocity7, native::AppSettings::MinimumVelocity, native::AppSettings::MaximumVelocity),
            7, 16));
    }

    _Use_decl_annotations_
    void MainWindow::BeginNote(int32_t noteNumber, uint16_t velocity) noexcept
    {
        try
        {
            if (noteNumber < 0 || noteNumber > 127)
            {
                return;
            }

            auto const wasSounding = IsNoteSounding(noteNumber);

            m_noteHoldCount[static_cast<size_t>(noteNumber)]++;

            // With the latch on, pressing a key puts it in the latch and pressing it again
            // takes it out, which is how a single latched note is let go.
            if (native::AppSettings::Current().Latch())
            {
                auto& latched = m_latchedNotes[static_cast<size_t>(noteNumber)];

                latched = !latched;
            }

            if (!wasSounding)
            {
                if (m_arpeggiator.IsEnabled())
                {
                    m_arpeggiator.HoldNote(noteNumber, velocity);
                }
                else
                {
                    SendNoteOnNow(noteNumber, velocity);
                }
            }

            RefreshKeyGlow(noteNumber);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start the note.")
    }

    _Use_decl_annotations_
    void MainWindow::EndNote(int32_t noteNumber) noexcept
    {
        try
        {
            if (noteNumber < 0 || noteNumber > 127)
            {
                return;
            }

            auto& count = m_noteHoldCount[static_cast<size_t>(noteNumber)];

            if (count <= 0)
            {
                return;
            }

            count--;

            if (!IsNoteSounding(noteNumber))
            {
                if (m_arpeggiator.IsEnabled())
                {
                    m_arpeggiator.ReleaseNote(noteNumber);
                }
                else
                {
                    SendNoteOffNow(noteNumber);
                }

                ReleaseChannelExpressionIfIdle();
            }

            RefreshKeyGlow(noteNumber);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the note.")
    }

    _Use_decl_annotations_
    bool MainWindow::IsNoteSounding(int32_t noteNumber) const noexcept
    {
        if (noteNumber < 0 || noteNumber > 127)
        {
            return false;
        }

        auto const index = static_cast<size_t>(noteNumber);

        return m_noteHoldCount[index] > 0 || m_latchedNotes[index];
    }

    bool MainWindow::AnyNoteSounding() const noexcept
    {
        for (size_t note = 0; note < m_noteHoldCount.size(); note++)
        {
            if (m_noteHoldCount[note] > 0 || m_latchedNotes[note])
            {
                return true;
            }
        }

        return false;
    }

    void MainWindow::ReleaseChannelExpressionIfIdle() noexcept
    {
        try
        {
            auto const pressureMode = native::AppSettings::Current().KeyPressure();

            if (pressureMode != native::KeyPressureMode::ChannelPressure &&
                pressureMode != native::KeyPressureMode::ModWheel)
            {
                return;
            }

            if (AnyNoteSounding())
            {
                return;
            }

            if (pressureMode == native::KeyPressureMode::ChannelPressure)
            {
                m_output.SendChannelPressure(TransmitGroupIndex(), TransmitChannelIndex(), 0);
            }
            else
            {
                ApplyModValue(0.0, true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to reset the channel expression.")
    }

    void MainWindow::ReleaseLatchedNotes() noexcept
    {
        try
        {
            for (size_t note = 0; note < m_latchedNotes.size(); note++)
            {
                if (!m_latchedNotes[note])
                {
                    continue;
                }

                m_latchedNotes[note] = false;

                if (m_noteHoldCount[note] > 0)
                {
                    continue;
                }

                auto const noteNumber = static_cast<int32_t>(note);

                if (m_arpeggiator.IsEnabled())
                {
                    m_arpeggiator.ReleaseNote(noteNumber);
                }
                else
                {
                    SendNoteOffNow(noteNumber);
                }

                RefreshKeyGlow(noteNumber);
            }

            ReleaseChannelExpressionIfIdle();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release the latched notes.")
    }

    void MainWindow::EndAllNotes() noexcept
    {
        try
        {
            m_activePointers.clear();
            m_computerKeyNotes.clear();

            for (size_t note = 0; note < m_noteHoldCount.size(); note++)
            {
                if (m_noteHoldCount[note] <= 0 && !m_latchedNotes[note])
                {
                    continue;
                }

                m_noteHoldCount[note] = 0;
                m_latchedNotes[note] = false;

                SendNoteOffNow(static_cast<int32_t>(note));
                RefreshKeyGlow(static_cast<int32_t>(note));
            }

            m_arpeggiator.Reset();
            m_arpeggiatorSoundingNote = -1;

            // this resets pitch bend on the wire, so the cached values no longer reflect the
            // receiver and the next ribbon move has to be sent even if the value is unchanged
            m_lastPitchSent.reset();
            m_lastModSent.reset();

            m_output.SendAllNotesOff(TransmitGroupIndex(), TransmitChannelIndex());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop all notes.")
    }

    _Use_decl_annotations_
    void MainWindow::SendNoteOnNow(int32_t noteNumber, uint16_t velocity) noexcept
    {
        if (noteNumber < 0 || noteNumber > 127)
        {
            return;
        }

        m_output.SendNoteOn(TransmitGroupIndex(), TransmitChannelIndex(),
            static_cast<uint8_t>(noteNumber), velocity);
    }

    _Use_decl_annotations_
    void MainWindow::SendNoteOffNow(int32_t noteNumber) noexcept
    {
        if (noteNumber < 0 || noteNumber > 127)
        {
            return;
        }

        m_output.SendNoteOff(TransmitGroupIndex(), TransmitChannelIndex(),
            static_cast<uint8_t>(noteNumber));
    }

    _Use_decl_annotations_
    void MainWindow::SendKeyPressure(int32_t noteNumber, uint32_t pressure, double normalized) noexcept
    {
        try
        {
            if (noteNumber < 0 || noteNumber > 127)
            {
                return;
            }

            auto const& settings = native::AppSettings::Current();
            auto const group = TransmitGroupIndex();
            auto const channel = TransmitChannelIndex();
            auto const note = static_cast<uint8_t>(noteNumber);

            switch (settings.KeyPressure())
            {
            case native::KeyPressureMode::PerNoteController:
                m_output.SendPerNoteController(group, channel, note,
                    static_cast<uint8_t>(settings.PerNoteControllerIndex()), pressure);
                break;

            case native::KeyPressureMode::ChannelPressure:
                m_output.SendChannelPressure(group, channel, pressure);
                break;

            case native::KeyPressureMode::PolyPressure:
                m_output.SendPolyPressure(group, channel, note, pressure);
                break;

            case native::KeyPressureMode::ModWheel:
                // The mod ribbon owns the same controller, so this goes through the ribbon's
                // own path: it shows the value being sent and the two cannot drift apart.
                ApplyModValue(normalized, true);
                break;

            default:
                break;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send the key pressure.")
    }

    // ------------------------------------------------------------------------------------
    // Pointer input
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnKeyboardSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const&)
    {
        if (m_keys.empty())
        {
            RebuildKeyboard();
            return;
        }

        LayoutKeyboard();
    }

    _Use_decl_annotations_
    void MainWindow::OnKeyboardScrollChanged(
        foundation::IInspectable const&,
        primitives::RangeBaseValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressScrollHandler)
            {
                return;
            }

            m_keyboardScrollOffset = std::max(0.0, args.NewValue());

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to scroll the keyboard.")
    }

    _Use_decl_annotations_
    void MainWindow::OnKeyboardPointerPressed(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = KeyboardCanvas();
            auto const point = args.GetCurrentPoint(canvas);
            auto const position = point.Position();

            // playing a key is also how the player takes the computer keys back from a
            // control in the strip above
            FocusKeyboard();

            auto const index = native::HitTestKey(
                m_keyGeometry, position.X + m_keyboardScrollOffset, position.Y);

            if (!IsIndexValid(index, m_keyGeometry.size()))
            {
                return;
            }

            auto const& geometry = m_keyGeometry[static_cast<size_t>(index)];
            auto const noteNumber = TransposedNote(geometry.NoteNumber);

            canvas.CapturePointer(args.Pointer());

            ActivePointer active{};
            active.KeyIndex = index;
            active.NoteNumber = noteNumber;
            active.PressY = position.Y;
            active.Pressure = 0;

            m_activePointers[args.Pointer().PointerId()] = active;

            BeginNote(noteNumber, VelocityForKey(geometry, position.Y));

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle the key press.")
    }

    _Use_decl_annotations_
    void MainWindow::OnKeyboardPointerMoved(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const pointerId = args.Pointer().PointerId();
            auto const entry = m_activePointers.find(pointerId);

            if (entry == m_activePointers.end())
            {
                return;
            }

            auto const canvas = KeyboardCanvas();
            auto const position = args.GetCurrentPoint(canvas).Position();

            auto const index = native::HitTestKey(
                m_keyGeometry, position.X + m_keyboardScrollOffset, position.Y);

            // sliding sideways off one key and onto another plays the new one, the way a
            // finger dragged along a real keyboard does
            if (IsIndexValid(index, m_keyGeometry.size()) && index != entry->second.KeyIndex)
            {
                auto const& geometry = m_keyGeometry[static_cast<size_t>(index)];
                auto const noteNumber = TransposedNote(geometry.NoteNumber);

                EndNote(entry->second.NoteNumber);

                entry->second.KeyIndex = index;
                entry->second.NoteNumber = noteNumber;
                entry->second.PressY = position.Y;
                entry->second.Pressure = 0;

                BeginNote(noteNumber, VelocityForKey(geometry, position.Y));

                args.Handled(true);
                return;
            }

            if (!IsIndexValid(entry->second.KeyIndex, m_keyGeometry.size()))
            {
                return;
            }

            if (native::AppSettings::Current().KeyPressure() == native::KeyPressureMode::Off)
            {
                return;
            }

            auto const& geometry = m_keyGeometry[static_cast<size_t>(entry->second.KeyIndex)];
            auto const travel = std::max(1.0, geometry.Height * PressureTravelFactor);

            // dragging up the key, away from the player, presses harder
            auto const normalized = std::clamp((entry->second.PressY - position.Y) / travel, 0.0, 1.0);
            auto const pressure = NormalizedToUnsigned(normalized);

            if (pressure != entry->second.Pressure)
            {
                entry->second.Pressure = pressure;
                SendKeyPressure(entry->second.NoteNumber, pressure, normalized);
            }

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle the key drag.")
    }

    _Use_decl_annotations_
    void MainWindow::OnKeyboardPointerReleased(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const pointerId = args.Pointer().PointerId();
            auto const entry = m_activePointers.find(pointerId);

            if (entry == m_activePointers.end())
            {
                return;
            }

            auto const noteNumber = entry->second.NoteNumber;

            m_activePointers.erase(entry);

            EndNote(noteNumber);

            KeyboardCanvas().ReleasePointerCapture(args.Pointer());

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle the key release.")
    }

    // ------------------------------------------------------------------------------------
    // Computer keyboard input
    // ------------------------------------------------------------------------------------

    bool MainWindow::IsTextInputFocused() noexcept
    {
        try
        {
            auto const focused = xaml::Input::FocusManager::GetFocusedElement(RootGrid().XamlRoot());

            if (focused == nullptr)
            {
                return false;
            }

            return focused.try_as<controls::TextBox>() != nullptr ||
                focused.try_as<controls::NumberBox>() != nullptr ||
                focused.try_as<controls::ComboBox>() != nullptr ||
                focused.try_as<controls::AutoSuggestBox>() != nullptr;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check the focused element.")

        return false;
    }

    _Use_decl_annotations_
    void MainWindow::OnRootPreviewKeyDown(
        foundation::IInspectable const&,
        input::KeyRoutedEventArgs const& args)
    {
        try
        {
            if (!m_initialized)
            {
                return;
            }

            auto const key = static_cast<uint32_t>(args.Key());

            // the way back to the keys from whatever control has taken the focus
            if (key == VK_ESCAPE)
            {
                FocusKeyboard();

                args.Handled(true);
                return;
            }

            if (IsTextInputFocused())
            {
                return;
            }

            // switching Windows keyboard layouts changes the letters printed on the keys,
            // though not the keys the notes are on
            RefreshKeyLabelsIfLayoutChanged();

            if (key == VK_PRIOR || key == VK_NEXT)
            {
                auto& settings = native::AppSettings::Current();

                EndAllNotes();
                settings.BaseOctave(settings.BaseOctave() + (key == VK_PRIOR ? 1 : -1));

                if (m_settingsControlsInitialized)
                {
                    auto const previousSuppress = m_suppressSettingHandlers;
                    m_suppressSettingHandlers = true;
                    ShowBaseOctave(BaseOctaveBox(), settings.BaseOctave());
                    m_suppressSettingHandlers = previousSuppress;
                }

                RebuildKeyboard();
                UpdateOctaveDisplay();

                args.Handled(true);
                return;
            }

            auto const status = args.KeyStatus();

            // held keys repeat, and a repeat is not a new note
            if (status.WasKeyDown)
            {
                return;
            }

            // Alt is a menu accelerator, and AltGr is how several layouts reach their extra
            // characters. The extended keys share scan codes with the keys the notes are on.
            if (status.IsMenuKeyDown || status.IsExtendedKey)
            {
                return;
            }

            auto const semitones = native::ComputerKeyToSemitones(status.ScanCode);

            if (semitones < 0)
            {
                return;
            }

            if (m_computerKeyNotes.find(status.ScanCode) != m_computerKeyNotes.end())
            {
                return;
            }

            auto const noteNumber = TransposedNote(FirstNoteNumber() + semitones);

            m_computerKeyNotes[status.ScanCode] = noteNumber;

            auto const& settings = native::AppSettings::Current();

            // there is no strike position on a computer key, so the fixed velocity is used
            auto const velocity = settings.Velocity() == native::VelocityMode::Off
                ? uint16_t{ 0xFFFF }
                : static_cast<uint16_t>(native::ScaleUpValue(settings.FixedVelocity(), 7, 16));

            BeginNote(noteNumber, velocity);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle the computer key press.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRootPreviewKeyUp(
        foundation::IInspectable const&,
        input::KeyRoutedEventArgs const& args)
    {
        try
        {
            auto const scanCode = args.KeyStatus().ScanCode;
            auto const entry = m_computerKeyNotes.find(scanCode);

            if (entry == m_computerKeyNotes.end())
            {
                return;
            }

            auto const noteNumber = entry->second;

            m_computerKeyNotes.erase(entry);

            EndNote(noteNumber);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle the computer key release.")
    }

    void MainWindow::FocusKeyboard() noexcept
    {
        try
        {
            KeyboardCanvas().Focus(xaml::FocusState::Programmatic);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the focus to the keyboard.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRootFocusChanged(
        foundation::IInspectable const&,
        xaml::RoutedEventArgs const&)
    {
        UpdateComputerKeyState();
    }

    void MainWindow::UpdateComputerKeyState() noexcept
    {
        try
        {
            auto const keysPlay = !IsTextInputFocused();

            if (m_keyboardFrameBrush != nullptr && m_keyboardFrameFocusBrush != nullptr)
            {
                KeyboardFrame().BorderBrush(keysPlay ? m_keyboardFrameFocusBrush : m_keyboardFrameBrush);
            }

            ComputerKeysPausedHint().Visibility(
                keysPlay ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the computer key state.")
    }

    uint32_t MainWindow::ResolveKeyLabelLayout() const noexcept
    {
        auto const chosen = native::AppSettings::Current().ComputerKeyboardLayout();

        return chosen != 0 ? chosen : native::ActiveKeyboardLayoutIdentifier();
    }

    void MainWindow::RefreshKeyLabelsIfLayoutChanged() noexcept
    {
        try
        {
            if (!m_initialized || ResolveKeyLabelLayout() == m_keyLabelLayout)
            {
                return;
            }

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the computer key labels.")
    }

    // ------------------------------------------------------------------------------------
    // Ribbons
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnRibbonSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const&)
    {
        try
        {
            auto const canvas = PitchRibbonCanvas();

            PitchRibbonCenterMark().Width(std::max(0.0, canvas.ActualWidth() - (RibbonLightInset * 2)));
            controls::Canvas::SetLeft(PitchRibbonCenterMark(), RibbonLightInset);
            controls::Canvas::SetTop(PitchRibbonCenterMark(), (canvas.ActualHeight() / 2.0) - 1.0);

            UpdateRibbonsFromValues();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the ribbons.")
    }

    void MainWindow::UpdateRibbonsFromValues() noexcept
    {
        UpdateRibbonVisual(m_pitchRibbon, (m_pitchValue + 1.0) / 2.0);
        UpdateRibbonVisual(m_modRibbon, m_modValue);
    }

    // The mask is taken from the light itself, so the glow follows its rounded ends rather
    // than sitting behind it as a rectangle.
    _Use_decl_annotations_
    void MainWindow::EnsureRibbonGlow(RibbonVisuals& ribbon) noexcept
    {
        try
        {
            if (ribbon.GlowVisual != nullptr || ribbon.GlowHost == nullptr || ribbon.Light == nullptr)
            {
                return;
            }

            // an unmeasured shape has no alpha mask yet
            if (ribbon.Light.ActualWidth() <= 0.0 || ribbon.Light.ActualHeight() <= 0.0)
            {
                return;
            }

            namespace hosting = winrt::Microsoft::UI::Xaml::Hosting;

            auto const compositor =
                hosting::ElementCompositionPreview::GetElementVisual(ribbon.GlowHost).Compositor();

            auto shadow = compositor.CreateDropShadow();
            shadow.Color(m_glowColor);
            shadow.BlurRadius(RibbonGlowBlurRadius);
            shadow.Opacity(RibbonGlowOpacity);
            shadow.Mask(ribbon.Light.GetAlphaMask());

            auto sprite = compositor.CreateSpriteVisual();
            sprite.Shadow(shadow);

            hosting::ElementCompositionPreview::SetElementChildVisual(ribbon.GlowHost, sprite);

            ribbon.GlowVisual = sprite;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the ribbon glow.")
    }

    _Use_decl_annotations_
    void MainWindow::UpdateRibbonVisual(RibbonVisuals& ribbon, double normalized) noexcept
    {
        try
        {
            if (ribbon.Track == nullptr || ribbon.Light == nullptr)
            {
                return;
            }

            auto const width = std::max(0.0, ribbon.Track.ActualWidth() - (RibbonLightInset * 2));
            auto const travel = std::max(0.0, ribbon.Track.ActualHeight() - RibbonLightHeight);

            ribbon.Light.Width(width);
            ribbon.Light.Height(RibbonLightHeight);

            controls::Canvas::SetLeft(ribbon.Light, RibbonLightInset);

            // the top of the track is the high end of the value, the way a wheel reads
            auto const top = (1.0 - std::clamp(normalized, 0.0, 1.0)) * travel;

            controls::Canvas::SetTop(ribbon.Light, top);

            EnsureRibbonGlow(ribbon);

            if (ribbon.GlowHost != nullptr)
            {
                ribbon.GlowHost.Width(width);
                ribbon.GlowHost.Height(RibbonLightHeight);

                controls::Canvas::SetLeft(ribbon.GlowHost, RibbonLightInset);
                controls::Canvas::SetTop(ribbon.GlowHost, top);
            }

            if (ribbon.GlowVisual != nullptr)
            {
                ribbon.GlowVisual.Size({ static_cast<float>(width), static_cast<float>(RibbonLightHeight) });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the ribbon light.")
    }

    _Use_decl_annotations_
    double MainWindow::RibbonValueFromPoint(controls::Canvas const& canvas, double y, bool bipolar) const noexcept
    {
        auto const travel = std::max(1.0, canvas.ActualHeight() - RibbonLightHeight);
        auto const clamped = std::clamp(y - (RibbonLightHeight / 2.0), 0.0, travel);
        auto const normalized = 1.0 - (clamped / travel);

        return bipolar ? (normalized * 2.0) - 1.0 : normalized;
    }

    _Use_decl_annotations_
    void MainWindow::ApplyPitchValue(double value, bool send) noexcept
    {
        m_pitchValue = std::clamp(value, -1.0, 1.0);

        UpdateRibbonVisual(m_pitchRibbon, (m_pitchValue + 1.0) / 2.0);

        if (!send)
        {
            return;
        }

        auto const scaled = (m_pitchValue == 0.0)
            ? PitchBendCenter
            : NormalizedToUnsigned((m_pitchValue + 1.0) / 2.0);

        if (m_lastPitchSent.has_value() && m_lastPitchSent.value() == scaled)
        {
            return;
        }

        m_lastPitchSent = scaled;

        m_output.SendPitchBend(TransmitGroupIndex(), TransmitChannelIndex(), scaled);
    }

    _Use_decl_annotations_
    void MainWindow::ApplyModValue(double value, bool send) noexcept
    {
        m_modValue = std::clamp(value, 0.0, 1.0);

        UpdateRibbonVisual(m_modRibbon, m_modValue);

        if (!send)
        {
            return;
        }

        auto const scaled = NormalizedToUnsigned(m_modValue);

        if (m_lastModSent.has_value() && m_lastModSent.value() == scaled)
        {
            return;
        }

        m_lastModSent = scaled;

        m_output.SendControlChange(TransmitGroupIndex(), TransmitChannelIndex(),
            ModulationController, scaled);
    }

    _Use_decl_annotations_
    void MainWindow::OnPitchRibbonPointerPressed(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const position = args.GetCurrentPoint(PitchRibbonCanvas()).Position();

            m_pitchPointerId = args.Pointer().PointerId();
            m_pitchCaptured = PitchRibbonTrack().CapturePointer(args.Pointer());

            ApplyPitchValue(RibbonValueFromPoint(PitchRibbonCanvas(), position.Y, true), true);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start the pitch bend.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPitchRibbonPointerMoved(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (!m_pitchCaptured || args.Pointer().PointerId() != m_pitchPointerId)
            {
                return;
            }

            auto const position = args.GetCurrentPoint(PitchRibbonCanvas()).Position();

            ApplyPitchValue(RibbonValueFromPoint(PitchRibbonCanvas(), position.Y, true), true);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bend the pitch.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPitchRibbonPointerReleased(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (!m_pitchCaptured || args.Pointer().PointerId() != m_pitchPointerId)
            {
                return;
            }

            m_pitchCaptured = false;

            PitchRibbonTrack().ReleasePointerCapture(args.Pointer());

            // pitch springs back to center, the way a wheel does
            ApplyPitchValue(0.0, true);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release the pitch bend.")
    }

    _Use_decl_annotations_
    void MainWindow::OnModRibbonPointerPressed(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const position = args.GetCurrentPoint(ModRibbonCanvas()).Position();

            m_modPointerId = args.Pointer().PointerId();
            m_modCaptured = ModRibbonTrack().CapturePointer(args.Pointer());

            ApplyModValue(RibbonValueFromPoint(ModRibbonCanvas(), position.Y, false), true);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start the modulation.")
    }

    _Use_decl_annotations_
    void MainWindow::OnModRibbonPointerMoved(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (!m_modCaptured || args.Pointer().PointerId() != m_modPointerId)
            {
                return;
            }

            auto const position = args.GetCurrentPoint(ModRibbonCanvas()).Position();

            ApplyModValue(RibbonValueFromPoint(ModRibbonCanvas(), position.Y, false), true);

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the modulation.")
    }

    _Use_decl_annotations_
    void MainWindow::OnModRibbonPointerReleased(
        foundation::IInspectable const&,
        input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (!m_modCaptured || args.Pointer().PointerId() != m_modPointerId)
            {
                return;
            }

            m_modCaptured = false;

            ModRibbonTrack().ReleasePointerCapture(args.Pointer());

            // modulation stays where it was left, the way a wheel does
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release the modulation.")
    }

    // ------------------------------------------------------------------------------------
    // Command strip
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnOctaveDownClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto& settings = native::AppSettings::Current();

            EndAllNotes();
            settings.BaseOctave(settings.BaseOctave() - 1);

            if (m_settingsControlsInitialized)
            {
                auto const previousSuppress = m_suppressSettingHandlers;
                m_suppressSettingHandlers = true;
                ShowBaseOctave(BaseOctaveBox(), settings.BaseOctave());
                m_suppressSettingHandlers = previousSuppress;
            }

            RebuildKeyboard();
            UpdateOctaveDisplay();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to shift down an octave.")
    }

    _Use_decl_annotations_
    void MainWindow::OnOctaveUpClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto& settings = native::AppSettings::Current();

            EndAllNotes();
            settings.BaseOctave(settings.BaseOctave() + 1);

            if (m_settingsControlsInitialized)
            {
                auto const previousSuppress = m_suppressSettingHandlers;
                m_suppressSettingHandlers = true;
                ShowBaseOctave(BaseOctaveBox(), settings.BaseOctave());
                m_suppressSettingHandlers = previousSuppress;
            }

            RebuildKeyboard();
            UpdateOctaveDisplay();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to shift up an octave.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPanicClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        EndAllNotes();
        ApplyPitchValue(0.0, true);
        ApplyModValue(0.0, true);
    }

    // ------------------------------------------------------------------------------------
    // Bank and program
    // ------------------------------------------------------------------------------------

    void MainWindow::UpdatePatchDisplay() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            auto const title = CurrentProgramTitle();

            PatchButtonText().Text(title.empty()
                ? res::FormatString(L"PatchButtonFormat",
                    static_cast<int32_t>(settings.ProgramNumber()))
                : res::FormatString(L"PatchButtonNamedFormat",
                    static_cast<int32_t>(settings.ProgramNumber()),
                    title));

            // The strip is narrow enough to trim a long name, so the tooltip carries it in full.
            controls::ToolTipService::SetToolTip(PatchButton(), winrt::box_value(
                title.empty()
                    ? res::FormatString(L"PatchButtonToolTipFormat",
                        static_cast<int32_t>(settings.ProgramNumber()),
                        static_cast<int32_t>(settings.BankMsb()),
                        static_cast<int32_t>(settings.BankLsb()))
                    : res::FormatString(L"PatchButtonNamedToolTipFormat",
                        title,
                        static_cast<int32_t>(settings.ProgramNumber()),
                        static_cast<int32_t>(settings.BankMsb()),
                        static_cast<int32_t>(settings.BankLsb()))));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the bank and program.")
    }

    std::wstring MainWindow::CurrentProgramTitle() const noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            // the stored program is the 1-128 display value; the list holds wire values
            auto const program = static_cast<uint8_t>(settings.ProgramNumber() - 1);
            auto const bankMsb = static_cast<uint8_t>(settings.BankMsb());
            auto const bankLsb = static_cast<uint8_t>(settings.BankLsb());

            for (auto const& entry : m_programList)
            {
                if (entry.ProgramChange == program &&
                    entry.BankMsb == bankMsb &&
                    entry.BankLsb == bankLsb)
                {
                    return entry.Title;
                }
            }
        }
        catch (...)
        {
        }

        return {};
    }

    void MainWindow::SendPatchNow() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            m_output.SendProgramChange(
                TransmitGroupIndex(),
                TransmitChannelIndex(),
                static_cast<uint8_t>(settings.ProgramNumber()),
                static_cast<uint8_t>(settings.BankMsb()),
                static_cast<uint8_t>(settings.BankLsb()));

            // A drum kit can turn a channel into a drum channel and a melody program back again,
            // so what the device said about drums may have changed.
            if (m_programListQueryRan && m_programListResult != native::ProgramListResult::NoResponse)
            {
                StartDrumNoteMapQuery();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send the program change.")
    }

    void MainWindow::SendStartupPatchIfRequested() noexcept
    {
        try
        {
            if (!m_startupPatchSendPending)
            {
                return;
            }

            // whatever happens below, this only ever gets one go per app run
            m_startupPatchSendPending = false;

            auto const& settings = native::AppSettings::Current();

            if (!settings.SendPatchOnStartup())
            {
                return;
            }

            // the values belong to a chosen endpoint
            if (settings.EndpointDeviceId().empty())
            {
                return;
            }

            SendPatchNow();

            MIDIAPP_LOG_INFO(L"Sent the saved bank and program on startup.");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send the startup program change.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPatchFlyoutOpened(foundation::IInspectable const&, foundation::IInspectable const&)
    {
        try
        {
            if (m_patchControlsInitialized)
            {
                return;
            }

            auto const& settings = native::AppSettings::Current();

            m_suppressPatchHandlers = true;

            ProgramNumberBox().Value(settings.ProgramNumber());
            BankMsbBox().Value(settings.BankMsb());
            BankLsbBox().Value(settings.BankLsb());
            SendPatchOnStartupCheckBox().IsChecked(settings.SendPatchOnStartup());

            m_patchControlsInitialized = true;
            UpdateProgramListHeader();

            // the device may well have answered before this flyout was ever opened
            if (m_programListQueryRan)
            {
                ApplyProgramList(m_programListResult, m_programList);
            }
            else if (!settings.UseMidiCi())
            {
                SetStripText(ProgramListStatusText(), res::GetString(L"ProgramListMidiCiOff"));
            }
            else if (m_output.Connection() != nullptr)
            {
                SetStripText(ProgramListStatusText(), res::GetString(L"ProgramListSearching"));
            }

            ReleaseFlagWhenIdle(&MainWindow::m_suppressPatchHandlers);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fill in the bank and program controls.")
    }

    _Use_decl_annotations_
    void MainWindow::OnProgramNumberChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressPatchHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const program = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (program == native::AppSettings::Current().ProgramNumber())
            {
                return;
            }

            native::AppSettings::Current().ProgramNumber(program);

            UpdatePatchDisplay();
            SyncProgramListSelection();
            SendPatchNow();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the program.")
    }

    _Use_decl_annotations_
    void MainWindow::OnBankMsbChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressPatchHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const bank = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (bank == native::AppSettings::Current().BankMsb())
            {
                return;
            }

            native::AppSettings::Current().BankMsb(bank);

            UpdatePatchDisplay();
            SyncProgramListSelection();
            SendPatchNow();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the bank.")
    }

    _Use_decl_annotations_
    void MainWindow::OnBankLsbChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressPatchHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const bank = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (bank == native::AppSettings::Current().BankLsb())
            {
                return;
            }

            native::AppSettings::Current().BankLsb(bank);

            UpdatePatchDisplay();
            SyncProgramListSelection();
            SendPatchNow();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the bank.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSendPatchOnStartupChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressPatchHandlers)
            {
                return;
            }

            auto const checked = SendPatchOnStartupCheckBox().IsChecked();
            auto const send = checked != nullptr && checked.Value();

            if (send == native::AppSettings::Current().SendPatchOnStartup())
            {
                return;
            }

            native::AppSettings::Current().SendPatchOnStartup(send);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the startup program setting.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSendPatchClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        SendPatchNow();
    }

    // ------------------------------------------------------------------------------------
    // MIDI-CI program list
    // ------------------------------------------------------------------------------------

    void MainWindow::StartProgramListQuery() noexcept
    {
        try
        {
            if (m_programListRetryTimer != nullptr)
            {
                m_programListRetryTimer.Stop();
            }

            if (m_programListQuery != nullptr)
            {
                m_programListQuery->Cancel();
                m_programListQuery = nullptr;
            }

            m_programList.clear();
            m_programCategories.clear();
            m_programListQueryRan = false;
            m_programListResult = native::ProgramListResult::NoResponse;

            // The drum names belonged to the channel or device just left. Asked again once the
            // device has been found.
            ResetDrumNoteMap();

            // Whatever name was showing belonged to the list just thrown away.
            UpdatePatchDisplay();
            UpdateProgramListHeader();

            auto const session = m_ciPresence.Session();

            if (session == nullptr)
            {
                if (m_patchControlsInitialized)
                {
                    HideProgramLists();

                    // With MIDI-CI off there is no session, and the customer should know why the
                    // programs aren't listed rather than think the device has none.
                    SetStripText(ProgramListStatusText(),
                        native::AppSettings::Current().UseMidiCi()
                            ? winrt::hstring{}
                            : res::GetString(L"ProgramListMidiCiOff"));
                }

                return;
            }

            if (m_patchControlsInitialized)
            {
                HideProgramLists();
                SetStripText(ProgramListStatusText(), res::GetString(L"ProgramListSearching"));
            }

            auto const queue = m_dispatcherQueue;
            auto const weak = get_weak();

            // Devices answering this query are not arrivals, they are answering what was just
            // asked. Lifted again when the result comes back.
            m_ciPresence.SuppressAppeared(true);

            m_programListQuery = native::MidiCiProgramListQuery::Start(
                session,
                TransmitChannelIndex(),
                [weak, queue](native::ProgramListResult result, std::vector<native::ProgramListEntry> entries)
                {
                    // this arrives on the MIDI callback thread
                    if (queue == nullptr)
                    {
                        return;
                    }

                    auto shared = std::make_shared<std::vector<native::ProgramListEntry>>(std::move(entries));

                    queue.TryEnqueue([weak, result, shared]()
                        {
                            if (auto strong = weak.get())
                            {
                                strong->ApplyProgramList(result, std::move(*shared));
                            }
                        });
                },
                [weak, queue]()
                {
                    // The device says its channel list moved, so what it told us about this
                    // channel's programs may no longer be true. Arrives on a background thread.
                    if (queue == nullptr)
                    {
                        return;
                    }

                    queue.TryEnqueue([weak]()
                        {
                            if (auto strong = weak.get())
                            {
                                strong->StartProgramListQuery();
                            }
                        });
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to ask the device for its program list.")
    }

    _Use_decl_annotations_
    void MainWindow::ApplyProgramList(
        native::ProgramListResult result,
        std::vector<native::ProgramListEntry> entries) noexcept
    {
        try
        {
            m_programList = std::move(entries);
            m_programListResult = result;
            m_programListQueryRan = true;

            // Whoever answered is now known, so if any of them goes away and comes back it counts
            // as an arrival again.
            m_ciPresence.SuppressAppeared(false);

            // Discovery has run, so the device can now be asked about drums on this channel.
            if (result != native::ProgramListResult::NoResponse)
            {
                StartDrumNoteMapQuery();
            }

            m_programCategories = native::GroupProgramsByCategory(
                m_programList, std::wstring{ res::GetString(L"ProgramCategoryOther") });

            // The names arrived with the list, so the strip can stop saying just a number.
            UpdatePatchDisplay();

            // Decided here rather than in the flyout, because the patch button caption wants the
            // names whether or not the customer has ever opened it.
            UpdateProgramListRetry();

            // The query is deliberately kept: it may be holding a subscription, and letting go of
            // it here would leave nothing able to cancel that. StartProgramListQuery cancels the
            // previous one before starting another.

            if (!m_patchControlsInitialized)
            {
                // the flyout has never been opened, so it will pick this up when it is
                return;
            }

            if (m_programList.empty())
            {
                HideProgramLists();

                SetStripText(ProgramListStatusText(),
                    result == native::ProgramListResult::NoResponse
                        ? res::GetString(L"ProgramListNoResponse")
                        : res::GetString(L"ProgramListUnsupported"));

                return;
            }

            SetStripText(ProgramListStatusText(),
                res::FormatString(L"ProgramListCountFormat", static_cast<int32_t>(m_programList.size())));

            RefreshProgramViews();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the device's program list.")
    }

    void MainWindow::UpdateProgramListRetry() noexcept
    {
        try
        {
            // Only while nothing answered Discovery at all. A device that answered and has no
            // programs is a settled answer, and asking it again would be noise on the wire.
            auto const wanted =
                native::AppSettings::Current().UseMidiCi() &&
                native::AppSettings::Current().RetryProgramListQuery() &&
                m_output.Connection() != nullptr &&
                m_programListQueryRan &&
                m_programList.empty() &&
                m_programListResult == native::ProgramListResult::NoResponse;

            if (!wanted)
            {
                // The next time nothing answers starts from the short wait again.
                m_programListRetrySeconds = ProgramListRetrySeconds;

                if (m_programListRetryTimer != nullptr)
                {
                    m_programListRetryTimer.Stop();
                }

                return;
            }

            if (m_programListRetryTimer == nullptr)
            {
                if (m_dispatcherQueue == nullptr)
                {
                    return;
                }

                m_programListRetryTimer = m_dispatcherQueue.CreateTimer();
                m_programListRetryTimer.IsRepeating(false);

                auto const weak = get_weak();

                m_programListRetryTimer.Tick([weak](auto&&, auto&&)
                    {
                        if (auto strong = weak.get())
                        {
                            // The session is not recreated, so asking again costs nothing but the
                            // question and does not change this app's identifier.
                            strong->StartProgramListQuery();
                        }
                    });
            }

            m_programListRetryTimer.Interval(std::chrono::seconds(m_programListRetrySeconds));
            m_programListRetrySeconds = (std::min)(m_programListRetrySeconds * 2, ProgramListRetryMaximumSeconds);

            m_programListRetryTimer.Start();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to schedule another look for the device's programs.")
    }

    void MainWindow::HideProgramLists() noexcept
    {
        try
        {
            ProgramViewRadioButtons().Visibility(xaml::Visibility::Collapsed);
            ProgramListComboBox().Visibility(xaml::Visibility::Collapsed);
            ProgramCategoryGrid().Visibility(xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hide the program list.")
    }

    void MainWindow::RefreshProgramViews() noexcept
    {
        try
        {
            if (!m_patchControlsInitialized || m_programList.empty())
            {
                return;
            }

            // A device that publishes no categories gets no choice at all rather than a disabled
            // one, because there is nothing it could switch to.
            auto const canGroup = !m_programCategories.empty();
            auto const grouped = canGroup && native::AppSettings::Current().ProgramsByCategory();

            auto const suppress = m_suppressPatchHandlers;
            m_suppressPatchHandlers = true;

            ProgramViewRadioButtons().Visibility(
                canGroup ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            ProgramViewRadioButtons().SelectedIndex(grouped ? 1 : 0);

            ProgramListComboBox().Visibility(
                grouped ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            ProgramCategoryGrid().Visibility(
                grouped ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (grouped)
            {
                ProgramListComboBox().Items().Clear();

                auto categories = ProgramCategoryListView().Items();
                categories.Clear();

                for (auto const& group : m_programCategories)
                {
                    ::midiapp::AppendChoice(categories, winrt::hstring{ group.Name });
                }
            }
            else
            {
                ProgramCategoryListView().Items().Clear();
                CategoryProgramListView().Items().Clear();

                auto items = ProgramListComboBox().Items();
                items.Clear();

                for (auto const& entry : m_programList)
                {
                    // a collection title only appears when the device offered more than one
                    auto const label = entry.CollectionTitle.empty()
                        ? entry.Title
                        : entry.CollectionTitle + L" - " + entry.Title;

                    items.Append(winrt::make<ProgramChoice>(
                        winrt::hstring{ label }, winrt::hstring{ entry.Tags }));
                }
            }

            m_suppressPatchHandlers = suppress;

            SyncProgramListSelection();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the device's program list.")
    }

    _Use_decl_annotations_
    void MainWindow::FillCategoryPrograms(int32_t categoryIndex) noexcept
    {
        try
        {
            auto items = CategoryProgramListView().Items();
            items.Clear();

            if (categoryIndex < 0 || static_cast<size_t>(categoryIndex) >= m_programCategories.size())
            {
                return;
            }

            for (auto const index : m_programCategories[static_cast<size_t>(categoryIndex)].EntryIndexes)
            {
                if (index >= m_programList.size())
                {
                    continue;
                }

                auto const& entry = m_programList[index];

                // the category is already the heading here, so only the collection is worth adding
                auto const label = entry.CollectionTitle.empty()
                    ? entry.Title
                    : entry.CollectionTitle + L" - " + entry.Title;

                items.Append(winrt::make<ProgramChoice>(
                    winrt::hstring{ label }, winrt::hstring{ entry.Tags }));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the programs in that category.")
    }

    int32_t MainWindow::CurrentProgramIndex() const noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            // the stored program is the 1-128 display value; the list holds wire values
            auto const program = static_cast<uint8_t>(settings.ProgramNumber() - 1);
            auto const bankMsb = static_cast<uint8_t>(settings.BankMsb());
            auto const bankLsb = static_cast<uint8_t>(settings.BankLsb());

            for (size_t i = 0; i < m_programList.size(); i++)
            {
                auto const& entry = m_programList[i];

                if (entry.ProgramChange == program && entry.BankMsb == bankMsb && entry.BankLsb == bankLsb)
                {
                    return static_cast<int32_t>(i);
                }
            }
        }
        catch (...)
        {
        }

        return -1;
    }

    void MainWindow::SyncProgramListSelection() noexcept
    {
        try
        {
            if (!m_patchControlsInitialized || m_programList.empty())
            {
                return;
            }

            auto const match = CurrentProgramIndex();

            auto const suppress = m_suppressPatchHandlers;
            m_suppressPatchHandlers = true;

            if (ProgramCategoryGrid().Visibility() == xaml::Visibility::Visible)
            {
                int32_t categoryIndex{ -1 };
                int32_t withinIndex{ -1 };

                if (match >= 0)
                {
                    for (size_t group = 0; group < m_programCategories.size() && categoryIndex < 0; group++)
                    {
                        auto const& indexes = m_programCategories[group].EntryIndexes;

                        for (size_t position = 0; position < indexes.size(); position++)
                        {
                            if (indexes[position] == static_cast<size_t>(match))
                            {
                                categoryIndex = static_cast<int32_t>(group);
                                withinIndex = static_cast<int32_t>(position);
                                break;
                            }
                        }
                    }
                }

                // Something has to be showing on the right, so a program the device does not list
                // still leaves the first category open rather than two empty panes.
                if (categoryIndex < 0)
                {
                    categoryIndex = 0;
                }

                ProgramCategoryListView().SelectedIndex(categoryIndex);
                ProgramCategoryListView().ScrollIntoView(
                    ProgramCategoryListView().SelectedItem());

                FillCategoryPrograms(categoryIndex);

                CategoryProgramListView().SelectedIndex(withinIndex);

                if (withinIndex >= 0)
                {
                    CategoryProgramListView().ScrollIntoView(
                        CategoryProgramListView().SelectedItem());
                }
            }
            else
            {
                ProgramListComboBox().SelectedIndex(match);
            }

            m_suppressPatchHandlers = suppress;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to match the current program to the list.")
    }

    _Use_decl_annotations_
    void MainWindow::SelectProgram(size_t index) noexcept
    {
        try
        {
            if (index >= m_programList.size())
            {
                return;
            }

            auto const& entry = m_programList[index];

            auto& settings = native::AppSettings::Current();

            // the list carries wire values; the stored program is the 1-128 display value
            settings.ProgramNumber(static_cast<uint32_t>(entry.ProgramChange) + 1);
            settings.BankMsb(entry.BankMsb);
            settings.BankLsb(entry.BankLsb);

            auto const suppress = m_suppressPatchHandlers;
            m_suppressPatchHandlers = true;

            ProgramNumberBox().Value(settings.ProgramNumber());
            BankMsbBox().Value(settings.BankMsb());
            BankLsbBox().Value(settings.BankLsb());

            m_suppressPatchHandlers = suppress;

            UpdatePatchDisplay();
            SendPatchNow();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select that program.")
    }

    _Use_decl_annotations_
    void MainWindow::OnProgramListSelectionChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressPatchHandlers)
            {
                return;
            }

            auto const index = ProgramListComboBox().SelectedIndex();

            if (index >= 0)
            {
                SelectProgram(static_cast<size_t>(index));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select that program.")
    }

    _Use_decl_annotations_
    void MainWindow::OnProgramViewChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressPatchHandlers)
            {
                return;
            }

            auto const index = ProgramViewRadioButtons().SelectedIndex();

            // A radio group raises this with nothing selected while it is still being built, and
            // acting on that would write the flat view back over the customer's choice.
            if (index < 0)
            {
                return;
            }

            native::AppSettings::Current().ProgramsByCategory(index == 1);

            RefreshProgramViews();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change how the programs are shown.")
    }

    _Use_decl_annotations_
    void MainWindow::OnProgramCategoryChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressPatchHandlers)
            {
                return;
            }

            auto const categoryIndex = ProgramCategoryListView().SelectedIndex();
            auto const current = CurrentProgramIndex();

            auto const suppress = m_suppressPatchHandlers;
            m_suppressPatchHandlers = true;

            FillCategoryPrograms(categoryIndex);

            // Browsing a category must not change the patch, so the current program is only
            // highlighted when it happens to live in the one just opened.
            int32_t withinIndex{ -1 };

            if (categoryIndex >= 0 && current >= 0 &&
                static_cast<size_t>(categoryIndex) < m_programCategories.size())
            {
                auto const& indexes = m_programCategories[static_cast<size_t>(categoryIndex)].EntryIndexes;

                for (size_t position = 0; position < indexes.size(); position++)
                {
                    if (indexes[position] == static_cast<size_t>(current))
                    {
                        withinIndex = static_cast<int32_t>(position);
                        break;
                    }
                }
            }

            CategoryProgramListView().SelectedIndex(withinIndex);

            if (withinIndex >= 0)
            {
                CategoryProgramListView().ScrollIntoView(CategoryProgramListView().SelectedItem());
            }

            m_suppressPatchHandlers = suppress;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the programs in that category.")
    }

    _Use_decl_annotations_
    void MainWindow::OnCategoryProgramSelectionChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressPatchHandlers)
            {
                return;
            }

            auto const categoryIndex = ProgramCategoryListView().SelectedIndex();
            auto const withinIndex = CategoryProgramListView().SelectedIndex();

            if (categoryIndex < 0 || withinIndex < 0 ||
                static_cast<size_t>(categoryIndex) >= m_programCategories.size())
            {
                return;
            }

            auto const& indexes = m_programCategories[static_cast<size_t>(categoryIndex)].EntryIndexes;

            if (static_cast<size_t>(withinIndex) >= indexes.size())
            {
                return;
            }

            SelectProgram(indexes[static_cast<size_t>(withinIndex)]);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select that program.")
    }

    _Use_decl_annotations_
    void MainWindow::OnArpModeChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressArpHandlers)
            {
                return;
            }

            auto const index = ArpModeComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            auto const mode = static_cast<native::ArpeggiatorMode>(index);

            if (mode == native::AppSettings::Current().Arpeggiator())
            {
                return;
            }

            EndAllNotes();

            native::AppSettings::Current().Arpeggiator(mode);
            m_arpeggiator.Mode(mode);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the arpeggiator mode.")
    }

    _Use_decl_annotations_
    void MainWindow::OnArpRateChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressArpHandlers)
            {
                return;
            }

            auto const index = ArpRateComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            auto& settings = native::AppSettings::Current();
            auto const division = static_cast<native::ArpeggiatorDivision>(index);

            if (division == settings.ArpeggiatorRate())
            {
                return;
            }

            settings.ArpeggiatorRate(division);
            m_arpeggiator.Rate(settings.ArpeggiatorBpm(), settings.ArpeggiatorRate());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the arpeggiator rate.")
    }

    _Use_decl_annotations_
    void MainWindow::OnArpBpmChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressArpHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto& settings = native::AppSettings::Current();
            auto const bpm = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (bpm == settings.ArpeggiatorBpm())
            {
                return;
            }

            settings.ArpeggiatorBpm(bpm);
            m_arpeggiator.Rate(settings.ArpeggiatorBpm(), settings.ArpeggiatorRate());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the arpeggiator tempo.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLatchToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const checked = LatchToggle().IsChecked();
            auto const isOn = checked != nullptr && checked.Value();

            native::AppSettings::Current().Latch(isOn);

            if (isOn)
            {
                // a chord already under the player's hands becomes the latched chord
                for (size_t note = 0; note < m_noteHoldCount.size(); note++)
                {
                    if (m_noteHoldCount[note] > 0)
                    {
                        m_latchedNotes[note] = true;
                    }
                }

                return;
            }

            ReleaseLatchedNotes();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the latch.")
    }

    // ------------------------------------------------------------------------------------
    // Settings panel
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnSettingsToggleClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const checked = SettingsToggle().IsChecked();
            auto const isOn = checked != nullptr && checked.Value();

            if (isOn)
            {
                InitializeSettingsPanelControls();
            }

            SettingsPanel().Visibility(isOn ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (!isOn)
            {
                FocusKeyboard();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the settings.")
    }

    // ------------------------------------------------------------------------------------
    // Destination, group and channel
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnEndpointSelectionChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressConnectionHandlers)
            {
                return;
            }

            // an empty selection only comes from the list being rebuilt, never from a choice
            auto const choice = EndpointComboBox().SelectedItem().try_as<appshared::EndpointChoice>();

            if (choice == nullptr)
            {
                return;
            }

            auto& settings = native::AppSettings::Current();

            if (midiapp::EndpointIdsMatch(choice.EndpointDeviceId(), winrt::hstring{ settings.EndpointDeviceId() }))
            {
                return;
            }

            settings.EndpointDeviceId(std::wstring{ choice.EndpointDeviceId() });
            settings.EndpointName(std::wstring{ choice.DisplayName() });

            // It was picked from the list, so it is here. Without this the next refresh would
            // take it for a device arriving and connect a second time.
            m_endpointWasPresent = true;

            // Connecting first lets go of anything held, on the group it was played on, before
            // the new device's groups can change which group that is.
            ReconnectAsync();
            RefreshGroupList();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the destination.")
    }

    _Use_decl_annotations_
    void MainWindow::OnGroupSelectionChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressConnectionHandlers)
            {
                return;
            }

            if (auto const choice = GroupComboBox().SelectedItem().try_as<appshared::NamedChoice>())
            {
                ChangeTransmitGroup(static_cast<uint32_t>(choice.Value()));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the group.")
    }

    _Use_decl_annotations_
    void MainWindow::OnChannelSelectionChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressConnectionHandlers)
            {
                return;
            }

            auto const index = ChannelComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            auto const channelNumber = static_cast<uint32_t>(index) + 1;

            if (channelNumber == native::AppSettings::Current().TransmitChannelNumber())
            {
                return;
            }

            EndAllNotes();
            native::AppSettings::Current().TransmitChannelNumber(channelNumber);

            // a ChannelList declares different program collections per channel, so the list
            // that was fetched for the old channel no longer applies
            StartProgramListQuery();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the channel.")
    }

    // ------------------------------------------------------------------------------------
    // Keyboard and expression settings
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnBaseOctaveChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const octave = static_cast<int32_t>(std::lround(args.NewValue())) - ShownOctaveShift();

            if (octave == native::AppSettings::Current().BaseOctave())
            {
                return;
            }

            EndAllNotes();
            native::AppSettings::Current().BaseOctave(octave);

            RebuildKeyboard();
            UpdateOctaveDisplay();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the base octave.")
    }

    _Use_decl_annotations_
    void MainWindow::OnOctaveCountChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const count = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (count == native::AppSettings::Current().OctaveCount())
            {
                return;
            }

            EndAllNotes();
            native::AppSettings::Current().OctaveCount(count);

            RebuildKeyboard();
            UpdateOctaveDisplay();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the octave count.")
    }

    _Use_decl_annotations_
    void MainWindow::OnMinimumKeyWidthChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const width = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (width == native::AppSettings::Current().MinimumWhiteKeyWidth())
            {
                return;
            }

            EndAllNotes();
            native::AppSettings::Current().MinimumWhiteKeyWidth(width);

            m_keyboardScrollOffset = 0.0;

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the smallest key width.")
    }

    _Use_decl_annotations_
    void MainWindow::OnTransposeChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const transpose = static_cast<int32_t>(std::lround(args.NewValue()));

            if (transpose == native::AppSettings::Current().Transpose())
            {
                return;
            }

            EndAllNotes();
            native::AppSettings::Current().Transpose(transpose);

            LayoutKeyboard();
            UpdateOctaveDisplay();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the transposition.")
    }

    _Use_decl_annotations_
    void MainWindow::OnShowNoteNamesChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const checked = ShowNoteNamesCheckBox().IsChecked();
            auto const show = checked != nullptr && checked.Value();

            if (show == native::AppSettings::Current().ShowNoteNames())
            {
                return;
            }

            native::AppSettings::Current().ShowNoteNames(show);

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the note name display.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRetryProgramListChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const checked = RetryProgramListCheckBox().IsChecked();
            auto const retry = checked != nullptr && checked.Value();

            if (retry == native::AppSettings::Current().RetryProgramListQuery())
            {
                return;
            }

            native::AppSettings::Current().RetryProgramListQuery(retry);

            // Turning it on while nothing has answered should not wait for the next connection.
            if (retry)
            {
                StartProgramListQuery();
            }
            else
            {
                UpdateProgramListRetry();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change how the programs are looked for.")
    }

    void MainWindow::OpenMidiCi() noexcept
    {
        try
        {
            auto const connection = m_programsConnection.IsConnected()
                ? m_programsConnection.Connection()
                : m_output.Connection();

            auto const weak = get_weak();
            auto const queue = m_dispatcherQueue;

            // A new identifier for this app, or the device that sent the list going away, ends the
            // list's subscription and anything still being asked. Ask again from the start.
            m_ciPresence.OnMuidInvalidated(
                [weak, queue](uint32_t invalidated, uint32_t, bool isLocal)
                {
                    if (queue == nullptr)
                    {
                        return;
                    }

                    queue.TryEnqueue([weak, invalidated, isLocal]()
                        {
                            auto strong = weak.get();

                            if (strong == nullptr || strong->m_programListQuery == nullptr)
                            {
                                return;
                            }

                            if (isLocal || strong->m_programListQuery->ResponderMuid() == invalidated)
                            {
                                strong->StartProgramListQuery();
                            }
                        });
                });

            m_ciPresence.Open(connection, ProgramsGroupIndex(),
                [weak, queue]()
                {
                    if (queue == nullptr)
                    {
                        return;
                    }

                    queue.TryEnqueue([weak]()
                        {
                            if (auto strong = weak.get())
                            {
                                strong->StartProgramListQuery();
                            }
                        });
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start MIDI-CI.")
    }

    _Use_decl_annotations_
    void MainWindow::OnUseMidiCiChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const checked = UseMidiCiCheckBox().IsChecked();
            auto const use = checked != nullptr && checked.Value();

            if (use == native::AppSettings::Current().UseMidiCi())
            {
                return;
            }

            native::AppSettings::Current().UseMidiCi(use);
            RetryProgramListCheckBox().IsEnabled(use);

            if (use)
            {
                if (m_output.Connection() != nullptr)
                {
                    m_programListRetrySeconds = ProgramListRetrySeconds;
                    OpenMidiCi();
                }
            }
            else
            {
                if (m_programListQuery != nullptr)
                {
                    m_programListQuery->Cancel();
                    m_programListQuery = nullptr;
                }

                // Withdraws this app's identifier, so a device that found it stops asking.
                m_ciPresence.Close();
            }

            // Either asks now, or clears what an earlier answer left showing and says why.
            StartProgramListQuery();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn MIDI-CI on or off.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSingleWindowChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const checked = SingleWindowCheckBox().IsChecked();

            // Takes effect at the next launch. The window already open stays as it is.
            native::AppSettings::Current().SingleWindow(checked != nullptr && checked.Value());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether only one window opens.")
    }

    _Use_decl_annotations_
    void MainWindow::OnShowComputerKeysChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const checked = ShowComputerKeysCheckBox().IsChecked();
            auto const show = checked != nullptr && checked.Value();

            if (show == native::AppSettings::Current().ShowComputerKeys())
            {
                return;
            }

            native::AppSettings::Current().ShowComputerKeys(show);

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the computer key display.")
    }

    _Use_decl_annotations_
    void MainWindow::OnComputerKeyboardLayoutChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const index = ComputerKeyboardLayoutComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            // the first entry is automatic, so the rest are one ahead of the layout list
            auto const chosen = IsIndexValid(index - 1, m_keyboardLayoutChoices.size())
                ? m_keyboardLayoutChoices[static_cast<size_t>(index) - 1].Identifier
                : 0u;

            auto& settings = native::AppSettings::Current();

            if (chosen == settings.ComputerKeyboardLayout())
            {
                return;
            }

            settings.ComputerKeyboardLayout(chosen);

            LayoutKeyboard();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the computer keyboard layout.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRibbonPositionChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const index = RibbonPositionComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            auto const position = static_cast<native::RibbonPosition>(index);

            if (position == native::AppSettings::Current().Ribbons())
            {
                return;
            }

            native::AppSettings::Current().Ribbons(position);

            UpdateRibbonLayout();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the ribbons.")
    }

    _Use_decl_annotations_
    void MainWindow::OnVelocityModeChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const index = VelocityModeComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            auto const mode = static_cast<native::VelocityMode>(index);

            if (mode == native::AppSettings::Current().Velocity())
            {
                return;
            }

            native::AppSettings::Current().Velocity(mode);

            UpdateVelocityLayout();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the velocity mode.")
    }

    _Use_decl_annotations_
    void MainWindow::OnVelocityMinimumChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto& settings = native::AppSettings::Current();

            settings.VelocityMinimum(static_cast<uint32_t>(std::lround(args.NewValue())));

            if (settings.VelocityMaximum() < settings.VelocityMinimum())
            {
                settings.VelocityMaximum(settings.VelocityMinimum());

                auto const previousSuppress = m_suppressSettingHandlers;
                m_suppressSettingHandlers = true;
                VelocityMaximumBox().Value(settings.VelocityMaximum());
                m_suppressSettingHandlers = previousSuppress;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the softest velocity.")
    }

    _Use_decl_annotations_
    void MainWindow::OnVelocityMaximumChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto& settings = native::AppSettings::Current();

            settings.VelocityMaximum(static_cast<uint32_t>(std::lround(args.NewValue())));

            if (settings.VelocityMaximum() < settings.VelocityMinimum())
            {
                settings.VelocityMinimum(settings.VelocityMaximum());

                auto const previousSuppress = m_suppressSettingHandlers;
                m_suppressSettingHandlers = true;
                VelocityMinimumBox().Value(settings.VelocityMinimum());
                m_suppressSettingHandlers = previousSuppress;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the hardest velocity.")
    }

    _Use_decl_annotations_
    void MainWindow::OnFixedVelocityChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            native::AppSettings::Current().FixedVelocity(static_cast<uint32_t>(std::lround(args.NewValue())));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the fixed velocity.")
    }

    _Use_decl_annotations_
    void MainWindow::OnKeyPressureChanged(
        foundation::IInspectable const&,
        controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const index = KeyPressureComboBox().SelectedIndex();

            if (index < 0)
            {
                return;
            }

            auto const mode = static_cast<native::KeyPressureMode>(index);

            if (mode == native::AppSettings::Current().KeyPressure())
            {
                return;
            }

            EndAllNotes();
            native::AppSettings::Current().KeyPressure(mode);

            UpdateVelocityLayout();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the key pressure mode.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPerNoteControllerChanged(
        controls::NumberBox const&,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_suppressSettingHandlers || std::isnan(args.NewValue()))
            {
                return;
            }

            auto const controllerIndex = static_cast<uint32_t>(std::lround(args.NewValue()));

            if (controllerIndex == native::AppSettings::Current().PerNoteControllerIndex())
            {
                return;
            }

            native::AppSettings::Current().PerNoteControllerIndex(controllerIndex);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the per-note controller.")
    }

    // ------------------------------------------------------------------------------------
    // Chrome plumbing
    // ------------------------------------------------------------------------------------

    _Use_decl_annotations_
    void MainWindow::OnRootSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const&)
    {
        m_chrome.UpdateTitleBarInsets();
    }

    _Use_decl_annotations_
    void MainWindow::OnAlwaysOnTopToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const checked = AlwaysOnTopToggle().IsChecked();

            native::AppSettings::Current().AlwaysOnTop(checked != nullptr && checked.Value());

            m_chrome.ApplyAlwaysOnTop();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the always on top setting.")
    }

    _Use_decl_annotations_
    void MainWindow::OnAppearanceClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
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

            auto& settings = native::AppSettings::Current();
            auto const weak = get_weak();

            midiapp::AppearanceColorChoice blackKeys{};
            blackKeys.TabLabel = res::GetString(L"SettingsBlackKeysTab");
            blackKeys.CustomColorCheckBox = res::GetString(L"SettingsBlackKeysCustomColorCheckBox");
            blackKeys.ColorPickerName = res::GetString(L"SettingsBlackKeysColorPickerName");
            blackKeys.UseCustomColor = settings.UseCustomBlackKeyColor();
            blackKeys.ColorArgb = settings.BlackKeyColorArgb();
            blackKeys.Changed = [weak](bool useCustomColor, uint32_t colorArgb)
                {
                    native::AppSettings::Current().UseCustomBlackKeyColor(useCustomColor);
                    native::AppSettings::Current().BlackKeyColorArgb(colorArgb);

                    if (auto strong = weak.get())
                    {
                        strong->ApplyKeyColors();
                    }
                };

            midiapp::AppearanceColorChoice whiteKeys{};
            whiteKeys.TabLabel = res::GetString(L"SettingsWhiteKeysTab");
            whiteKeys.CustomColorCheckBox = res::GetString(L"SettingsWhiteKeysCustomColorCheckBox");
            whiteKeys.ColorPickerName = res::GetString(L"SettingsWhiteKeysColorPickerName");
            whiteKeys.UseCustomColor = settings.UseCustomWhiteKeyColor();
            whiteKeys.ColorArgb = settings.WhiteKeyColorArgb();
            whiteKeys.Changed = [weak](bool useCustomColor, uint32_t colorArgb)
                {
                    native::AppSettings::Current().UseCustomWhiteKeyColor(useCustomColor);
                    native::AppSettings::Current().WhiteKeyColorArgb(colorArgb);

                    if (auto strong = weak.get())
                    {
                        strong->ApplyKeyColors();
                    }
                };

            midiapp::AppearanceColorTabs colorTabs{};
            colorTabs.TabsName = res::GetString(L"SettingsColorTabsName");
            colorTabs.WindowTabLabel = res::GetString(L"SettingsWindowColorTab");
            colorTabs.Colors.push_back(blackKeys);
            colorTabs.Colors.push_back(whiteKeys);

            midiapp::ShowAppearanceFlyout(
                AppearanceButton(),
                settings,
                strings,
                [weak]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->m_chrome.ApplyTheme();
                    }
                },
                nullptr,
                nullptr,
                colorTabs);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the appearance settings.")
    }
}
