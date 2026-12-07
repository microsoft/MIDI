// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================
//
// Window chrome, the poll which keeps both pages honest, and the folding of what the service
// reports into the rows on screen. Everything the customer can act on lives in
// MainWindowActions.cpp.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "NavIconPictures.h"
#include "MainWindow.g.cpp"

#include "App.xaml.h"
#include "PopupBackdrop.h"
#include "SpinButtons.h"
#include "StringResources.h"
#include "resource.h"

// Capability key names, so a build of the transport without mute or list support is detected
// rather than failing one operation at a time. Pure preprocessor defines; the SDK includes the
// same header.
#include "json_defs.h"

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

namespace native = ::midiloopbacksetup;
namespace res = ::midiloopbacksetup::resources;
namespace animation = ::winrt::Microsoft::UI::Xaml::Media::Animation;

namespace winrt::midiloopbacksetup::implementation
{
    namespace
    {
        // Long enough to read, short enough that it is gone before it becomes untrue.
        constexpr std::chrono::seconds StatusMessageLifetime{ 8 };

        // sorts after every real position, so an entry with no stored position lands at the end
        constexpr int32_t UnorderedPosition = std::numeric_limits<int32_t>::max();

        winrt::hstring Lowered(_In_ winrt::hstring const& value) noexcept
        {
            try
            {
                std::wstring copy{ value };

                std::transform(copy.begin(), copy.end(), copy.begin(),
                    [](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });

                return winrt::hstring{ copy };
            }
            catch (...)
            {
                return value;
            }
        }

        // The association id is the row's identity. It travels through the UI as the unbraced
        // lowercase form, which is also what the configuration file entries normalize to.
        // to_hstring produces the braced form, so the braces come back off here.
        winrt::hstring AssociationKey(_In_ winrt::guid const& value) noexcept
        {
            try
            {
                std::wstring text{ Lowered(winrt::to_hstring(value)) };

                if (text.size() >= 2 && text.front() == L'{' && text.back() == L'}')
                {
                    text = text.substr(1, text.size() - 2);
                }

                return winrt::hstring{ text };
            }
            catch (...)
            {
                return {};
            }
        }

        bool TryParseAssociationKey(_In_ winrt::hstring const& text, _Out_ winrt::guid& value) noexcept
        {
            value = winrt::guid{};

            if (text.empty())
            {
                return false;
            }

            try
            {
                value = winrt::guid{ std::wstring_view{ text } };
                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        bool Contains(_In_ std::vector<std::wstring> const& values, _In_ winrt::hstring const& value) noexcept
        {
            return std::find(values.begin(), values.end(), std::wstring{ value }) != values.end();
        }

        std::unordered_map<std::wstring, int32_t> PositionsOf(_In_ std::vector<std::wstring> const& ids) noexcept
        {
            std::unordered_map<std::wstring, int32_t> positions{};

            try
            {
                for (auto const& id : ids)
                {
                    // the first position wins if the stored list ever names a row twice
                    positions.try_emplace(id, static_cast<int32_t>(positions.size()));
                }
            }
            catch (...)
            {
                positions.clear();
            }

            return positions;
        }

        // "My Loopback (A)" and "My Loopback (B)" are one thing to the customer, so the card is
        // headed with the shared part when there is one, and with both names when the two sides
        // were named separately.
        winrt::hstring PairDisplayName(
            _In_ winrt::hstring const& nameA,
            _In_ winrt::hstring const& nameB) noexcept
        {
            try
            {
                std::wstring const a{ nameA };
                std::wstring const b{ nameB };

                if (a.empty() && b.empty())
                {
                    return res::GetString(L"UnnamedLoopback");
                }

                if (a.empty()) return nameB;
                if (b.empty()) return nameA;

                if (a == b)
                {
                    return nameA;
                }

                constexpr std::wstring_view suffixA{ L" (A)" };
                constexpr std::wstring_view suffixB{ L" (B)" };

                if (a.size() > suffixA.size() && b.size() > suffixB.size() &&
                    a.ends_with(suffixA) && b.ends_with(suffixB))
                {
                    auto const rootA = a.substr(0, a.size() - suffixA.size());
                    auto const rootB = b.substr(0, b.size() - suffixB.size());

                    if (rootA == rootB)
                    {
                        return winrt::hstring{ rootA };
                    }
                }

                return res::FormatString(L"LoopbackPairNameFormat", nameA, nameB);
            }
            catch (...)
            {
                return nameA;
            }
        }

        // Names the things this build of the transport cannot do, as a readable list, so the page
        // can say so once instead of leaving buttons which are simply absent. Empty when it can do
        // them all. The list command is deliberately not in here: when it is missing the tool
        // rebuilds the list by enumerating the endpoints, so the customer sees no difference.
        winrt::hstring MissingFeatureList(
            _In_ bool const canMute,
            _In_ bool const canCustomize,
            _In_ bool const canSetImage) noexcept
        {
            try
            {
                std::vector<winrt::hstring> missing{};

                if (!canMute)
                {
                    missing.push_back(res::GetString(L"FeatureNameMute"));
                }

                if (!canCustomize)
                {
                    missing.push_back(res::GetString(L"FeatureNameCustomize"));
                }

                if (!canSetImage)
                {
                    missing.push_back(res::GetString(L"FeatureNameImage"));
                }

                std::wstring text{};

                for (auto const& name : missing)
                {
                    if (!text.empty())
                    {
                        text += res::GetString(L"FeatureListSeparator");
                    }

                    text += name;
                }

                return winrt::hstring{ text };
            }
            catch (...)
            {
                return {};
            }
        }
    }

    MainWindow::MainWindow()
    {
        InitializeComponent();
    }

    void MainWindow::RestoreWindowPlacement()
    {
        // static, because this runs before the chrome is initialized
        midiapp::WindowChrome::RestorePlacement(*this, native::AppSettings::Current(), 1080, 820);
    }

    _Use_decl_annotations_
    void MainWindow::OnRootLoaded(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            Title(res::GetString(L"AppTitle"));
            AppTitleTextBlock().Text(res::GetString(L"AppTitle"));

            midiapp::ApplyPreviewBadgeVisibility(PreviewChiclet());

            midiapp::MakeLiveStatusRegion(LoopbackStatusText());
            midiapp::MakeLiveStatusRegion(BasicLoopbackStatusText());
            midiapp::MakeLiveStatusRegion(CreateLoopbackStatusText());
            midiapp::MakeLiveStatusRegion(CreateBasicLoopbackStatusText());
            midiapp::MakeLiveStatusRegion(EditLoopbackStatusText());
            midiapp::MakeLiveStatusRegion(EditBasicLoopbackStatusText());

            midiapp::WindowChromeElements elements{};

            elements.Window = *this;
            elements.Root = RootGrid();
            elements.Fill = WindowFill();
            elements.Tint = WindowTint();
            elements.TitleBar = AppTitleBar();
            elements.LeftInset = TitleBarLeftInsetColumn();
            elements.RightInset = TitleBarRightInsetColumn();

            m_chrome.Initialize(elements, native::AppSettings::Current());

            // the colored pictures in the left menu, which follow the theme
            m_navIcons.Add(BasicLoopbacksNavigationItem(), midiapp::navpictures::BasicLoopback);
            m_navIcons.Add(LoopbacksNavigationItem(), midiapp::navpictures::Midi2Loopback);
            m_navIcons.Start(RootGrid());

            // Lists and other pop-ups take on the context menus' tinted look, so they match the window.
            midiapp::UseMenuBackdropForLists();

            // Now that there is a window, a later launch has something to bring forward.
            ::midiapp::SingleInstance::PublishMainWindow(m_chrome.WindowHandle());
            m_chrome.SetWindowIconFromResource(IDI_APPICON);

            // 32px source for a 16px slot, so it stays crisp on a high DPI display
            AppTitleBarIcon().Source(midiapp::WindowChrome::LoadIconImageSource(IDI_APPICON, 32));

            midiapp::EmbeddedAssets::SetSvgFromResource(BasicLoopbackDiagram(), IDR_BASIC_LOOPBACK_DIAGRAM);
            midiapp::EmbeddedAssets::SetSvgFromResource(LoopbackDiagram(), IDR_LOOPBACK_DIAGRAM);

            AlwaysOnTopToggle().IsChecked(native::AppSettings::Current().AlwaysOnTop());

            {
                midiapp::ServiceUnavailableStrings serviceStrings{};
                serviceStrings.Title = res::GetString(L"MidiServiceUnavailableTitle");
                serviceStrings.LegacyApiModeMessage = res::GetString(L"MidiServiceUnavailableLegacyMessage");
                serviceStrings.UnavailableMessage = res::GetString(L"MidiServiceUnavailableMessage");
                serviceStrings.CloseButton = res::GetString(L"MidiServiceUnavailableClose");

                // Explains once, at startup, why nothing works when the service can't be used.
                // Before the configuration calls below, which can fail when it can't.
                midiapp::EnsureMidiServiceOrExplainAsync(RootGrid().XamlRoot(), serviceStrings);
            }

            // A PC which has only ever had a transport package installed has no configuration
            // file registered, and without one nothing done here can be persisted.
            midi2svc::MidiServiceTransportPluginConfigManager::EnsureConfigurationFile();

            LoopbacksListView().ItemsSource(m_loopbacks);
            BasicLoopbacksListView().ItemsSource(m_basicLoopbacks);
            ImportDevicesList().ItemsSource(m_importDevices);

#ifdef _DEBUG
            // Developer switch: the SDK reads and saves this file instead of the PC's own. Release
            // builds of the SDK have no override, so the switch does nothing there. The startup
            // options were parsed before the window existed.
            if (auto const& options = App::StartupOptions(); !options.ConfigFilePath.empty())
            {
                midi2svc::MidiServiceTransportPluginConfigManager::ConfigFilePathOverride(
                    winrt::hstring{ options.ConfigFilePath });
            }
#endif

            m_loopbackOrder = PositionsOf(native::AppSettings::Current().LoopbackOrder());
            m_basicLoopbackOrder = PositionsOf(native::AppSettings::Current().BasicLoopbackOrder());

            ShowLoopbackPage(
                native::AppSettings::Current().SelectedPageIndex() != native::AppSettings::PageIndexBasicLoopbacks);

            MainNavigation().SelectedItem(
                native::AppSettings::Current().SelectedPageIndex() == native::AppSettings::PageIndexBasicLoopbacks ?
                BasicLoopbacksNavigationItem().as<foundation::IInspectable>() :
                LoopbacksNavigationItem().as<foundation::IInspectable>());

            // The title bar gear is first in tab order, so focus would otherwise start there.
            if (auto const selected = MainNavigation().SelectedItem().try_as<xaml::UIElement>())
            {
                selected.Focus(xaml::FocusState::Programmatic);
            }

            Closed([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->m_closing = true;
                        strong->StopRefreshTimer();
                        strong->m_chrome.SavePlacement();
                        strong->m_chrome.Shutdown();
                    }
                });

            m_loaded = true;

#ifdef _DEBUG
            if (auto const overridePath = midi2svc::MidiServiceTransportPluginConfigManager::ConfigFilePathOverride();
                !overridePath.empty())
            {
                auto const notice = res::FormatString(L"ConfigFileOverrideNotice", overridePath);

                SetLoopbackStatus(notice);
                SetBasicLoopbackStatus(notice);
            }
#endif

            StartRefreshTimer();

            RequestRefreshAsync();
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to finish loading the window.")
    }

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
            auto const isChecked = AlwaysOnTopToggle().IsChecked();

            native::AppSettings::Current().AlwaysOnTop(isChecked != nullptr && isChecked.Value());

            m_chrome.ApplyAlwaysOnTop();
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to change the always on top setting.")
    }

    _Use_decl_annotations_
    void MainWindow::OnAppearanceButtonClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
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

            // the refresh interval belongs with the other settings rather than in a panel of
            // its own, so it goes into the shared flyout's extra content slot
            controls::StackPanel extra{};
            extra.Spacing(4);
            extra.Margin(xaml::Thickness{ 0, 12, 0, 0 });

            controls::TextBlock label{};
            label.Text(res::GetString(L"SettingsRefreshIntervalLabel"));

            controls::NumberBox box{};
            box.Minimum(static_cast<double>(native::AppSettings::MinimumRefreshIntervalSeconds));
            box.Maximum(static_cast<double>(native::AppSettings::MaximumRefreshIntervalSeconds));
            box.Value(static_cast<double>(native::AppSettings::Current().RefreshIntervalSeconds()));
            midiapp::UseTouchSpinButtons(box);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            box.Width(160);
            xaml::Automation::AutomationProperties::SetName(box, res::GetString(L"SettingsRefreshIntervalLabel"));

            box.ValueChanged([weak = get_weak()](controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const&)
                {
                    auto strong = weak.get();

                    if (strong == nullptr)
                    {
                        return;
                    }

                    auto const value = sender.Value();

                    // an empty NumberBox reports NaN
                    if (value != value)
                    {
                        return;
                    }

                    native::AppSettings::Current().RefreshIntervalSeconds(static_cast<uint32_t>(value));

                    strong->StartRefreshTimer();
                });

            controls::TextBlock help{};
            help.Text(res::GetString(L"SettingsRefreshIntervalHelp"));
            help.TextWrapping(xaml::TextWrapping::Wrap);
            help.FontSize(12);

            extra.Children().Append(label);
            extra.Children().Append(box);
            extra.Children().Append(help);

            midiapp::ShowAppearanceFlyout(
                AppearanceButton(),
                native::AppSettings::Current(),
                strings,
                [weak = get_weak()]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->m_chrome.ApplyTheme();
                    }
                },
                extra);
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to open the settings.")
    }

    _Use_decl_annotations_
    void MainWindow::OnNavigationSelectionChanged(
        controls::NavigationView const&,
        controls::NavigationViewSelectionChangedEventArgs const& args)
    {
        try
        {
            if (!m_loaded)
            {
                return;
            }

            auto const item = args.SelectedItem().try_as<controls::NavigationViewItem>();

            auto const isBasic = item != nullptr &&
                item.Tag() != nullptr &&
                winrt::unbox_value_or<winrt::hstring>(item.Tag(), L"") == L"bloop";

            ShowLoopbackPage(!isBasic);

            native::AppSettings::Current().SelectedPageIndex(
                isBasic ? native::AppSettings::PageIndexBasicLoopbacks : native::AppSettings::PageIndexLoopbacks);

            RequestRefreshAsync();
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to change pages.")
    }

    void MainWindow::ShowLoopbackPage(bool const showLoopbacks) noexcept
    {
        try
        {
            LoopbacksPanel().Visibility(showLoopbacks ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            BasicLoopbacksPanel().Visibility(showLoopbacks ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MainWindow::ShowTransientStatus(
        xaml::Controls::TextBlock const& target,
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer& timer,
        winrt::hstring const& text) noexcept
    {
        try
        {
            if (target == nullptr)
            {
                return;
            }

            if (timer != nullptr)
            {
                timer.Stop();
            }

            target.Opacity(1.0);
            target.Text(text);

            if (text.empty())
            {
                return;
            }

            auto queue = DispatcherQueue();

            if (queue == nullptr)
            {
                return;
            }

            if (timer == nullptr)
            {
                timer = queue.CreateTimer();

                if (timer == nullptr)
                {
                    return;
                }

                timer.IsRepeating(false);
            }

            timer.Interval(StatusMessageLifetime);

            timer.Tick([weak = get_weak(), target](auto&& sender, auto&&)
                {
                    sender.Stop();

                    auto strong = weak.get();

                    if (strong == nullptr || strong->m_closing)
                    {
                        return;
                    }

                    try
                    {
                        animation::DoubleAnimation fade{};

                        fade.To(0.0);
                        fade.Duration(winrt::Microsoft::UI::Xaml::DurationHelper::FromTimeSpan(
                            std::chrono::milliseconds{ 600 }));

                        animation::Storyboard::SetTarget(fade, target);
                        animation::Storyboard::SetTargetProperty(fade, L"Opacity");

                        animation::Storyboard storyboard{};
                        storyboard.Children().Append(fade);

                        storyboard.Completed([target](auto&&, auto&&)
                            {
                                try
                                {
                                    target.Text(L"");
                                    target.Opacity(1.0);
                                }
                                catch (...)
                                {
                                }
                            });

                        storyboard.Begin();
                    }
                    catch (...)
                    {
                    }
                });

            timer.Start();
        }
        catch (...)
        {
        }
    }

    void MainWindow::SetLoopbackStatus(winrt::hstring const& text) noexcept
    {
        ShowTransientStatus(LoopbackStatusText(), m_loopbackStatusTimer, text);
    }

    void MainWindow::SetBasicLoopbackStatus(winrt::hstring const& text) noexcept
    {
        ShowTransientStatus(BasicLoopbackStatusText(), m_basicLoopbackStatusTimer, text);
    }


    // ------------------------------------------------------------------------------------
    // refresh
    // ------------------------------------------------------------------------------------

    void MainWindow::StartRefreshTimer() noexcept
    {
        try
        {
            StopRefreshTimer();

            auto queue = DispatcherQueue();

            if (queue == nullptr)
            {
                return;
            }

            m_refreshTimer = queue.CreateTimer();

            if (m_refreshTimer == nullptr)
            {
                return;
            }

            m_refreshTimer.Interval(
                std::chrono::seconds{ native::AppSettings::Current().RefreshIntervalSeconds() });

            m_refreshTimer.Tick([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->RequestRefreshAsync();
                    }
                });

            m_refreshTimer.Start();
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to start the refresh timer.")
    }

    void MainWindow::StopRefreshTimer() noexcept
    {
        try
        {
            if (m_refreshTimer != nullptr)
            {
                m_refreshTimer.Stop();
                m_refreshTimer = nullptr;
            }
        }
        catch (...)
        {
        }
    }

    MainWindow::ServiceSnapshot MainWindow::GatherSnapshot() noexcept
    {
        ServiceSnapshot snapshot{};

        try
        {
            snapshot.Loopback.Available = midi2loop::MidiLoopbackManager::IsTransportAvailable();

            if (snapshot.Loopback.Available)
            {
                auto const transportId = midi2loop::MidiLoopbackManager::TransportId();

                // Asking is cheap and it is the only way to tell a current transport from an
                // older one. Everything the transport cannot do is left off the page rather than
                // offered and then failed one operation at a time. The list command is not asked
                // about: the SDK falls back to enumerating the endpoints when it is missing.
                snapshot.Loopback.CanMute = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_MUTE_ENDPOINT);

                snapshot.Loopback.CanSetImage = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CREATE_WITH_IMAGE);

                snapshot.Loopback.CanCustomize = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CUSTOMIZE_ENDPOINT);

                snapshot.Loopback.CanProtectFromFeedback = midi2loop::MidiLoopbackManager::IsFeedbackProtectionAvailable();

                // either side answering means the pair is there, which is what the settings app
                // used to check before offering to make one
                snapshot.Loopback.DefaultExists =
                    midi2loop::MidiLoopbackManager::DoesLoopbackAExist(native::DefaultLoopbackUniqueId) ||
                    midi2loop::MidiLoopbackManager::DoesLoopbackBExist(native::DefaultLoopbackUniqueId);

                // The SDK falls back to enumerating the endpoints when the transport has no list
                // command, so this is asked for unconditionally.
                snapshot.LoopbackEntries = midi2loop::MidiLoopbackManager::GetActiveLoopbackEntries();

                if (auto const savedEntries = midi2loop::MidiLoopbackManager::GetSavedLoopbackEntries(); savedEntries != nullptr)
                {
                    for (auto const& saved : savedEntries)
                    {
                        if (saved != nullptr)
                        {
                            snapshot.Loopback.SavedIds.push_back(std::wstring{ AssociationKey(saved.AssociationId()) });
                        }
                    }
                }
            }

            snapshot.BasicLoopback.Available = midi2bloop::MidiBasicLoopbackManager::IsTransportAvailable();

            if (snapshot.BasicLoopback.Available)
            {
                auto const transportId = midi2bloop::MidiBasicLoopbackManager::TransportId();

                snapshot.BasicLoopback.CanList = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_LIST_ENTRIES);

                snapshot.BasicLoopback.CanMute = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_MUTE_ENDPOINT);

                snapshot.BasicLoopback.CanSetImage = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CREATE_WITH_IMAGE);

                snapshot.BasicLoopback.CanCustomize = midi2svc::MidiServiceTransportPluginConfigManager::QueryCapability(
                    transportId, MIDI_CONFIG_JSON_TRANSPORT_COMMAND_CAPABILITY_CUSTOMIZE_ENDPOINT);

                snapshot.BasicLoopback.CanProtectFromFeedback = midi2bloop::MidiBasicLoopbackManager::IsFeedbackProtectionAvailable();

                snapshot.BasicLoopback.DefaultExists =
                    midi2bloop::MidiBasicLoopbackManager::DoesLoopbackExist(native::DefaultBasicLoopbackUniqueId);

                if (snapshot.BasicLoopback.CanList)
                {
                    snapshot.BasicLoopbackEntries = midi2bloop::MidiBasicLoopbackManager::GetActiveLoopbackEntries();
                }

                if (auto const savedEntries = midi2bloop::MidiBasicLoopbackManager::GetSavedLoopbackEntries(); savedEntries != nullptr)
                {
                    for (auto const& saved : savedEntries)
                    {
                        if (saved != nullptr)
                        {
                            snapshot.BasicLoopback.SavedIds.push_back(std::wstring{ AssociationKey(saved.AssociationId()) });
                        }
                    }
                }
            }

            snapshot.Gathered = true;
        }
        catch (...)
        {
        }

        return snapshot;
    }

    winrt::fire_and_forget MainWindow::RequestRefreshAsync() noexcept
    {
        // GatherSnapshot and the flag below are members, and both are touched after the thread
        // switch, so this has to outlive a close which happens while the gather is running.
        auto strongThis = get_strong();

        if (m_closing || m_reordering || m_refreshInProgress.exchange(true))
        {
            co_return;
        }

        auto weak = get_weak();
        auto queue = DispatcherQueue();

        // every one of the calls below blocks on the service, so none of them may run here
        co_await winrt::resume_background();

        auto snapshot = GatherSnapshot();

        if (queue == nullptr)
        {
            m_refreshInProgress = false;

            co_return;
        }

        // The flag is cleared in the lambda, so a queue which refuses the work has to clear it
        // here or every later refresh is skipped and the page silently stops updating.
        if (!queue.TryEnqueue([weak, snapshot = std::move(snapshot)]()
            {
                auto strong = weak.get();

                if (strong == nullptr)
                {
                    return;
                }

                if (!strong->m_closing && !strong->m_reordering)
                {
                    strong->ApplySnapshot(snapshot);
                }

                strong->m_refreshInProgress = false;
            }))
        {
            m_refreshInProgress = false;
        }
    }

    void MainWindow::ApplySnapshot(ServiceSnapshot const& snapshot) noexcept
    {
        try
        {
            ApplyLoopbacks(snapshot);
            ApplyBasicLoopbacks(snapshot);

            SelectUsablePageOnce(snapshot);
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to show the current set of loopbacks.")
    }

    // Basic loopbacks lead because that is the familiar kind, but landing on a page whose
    // transport this PC does not have would be a dead end, so the first snapshot is allowed to
    // move the selection once. After that the customer's choice stands, even if it is a page
    // with nothing on it.
    void MainWindow::SelectUsablePageOnce(ServiceSnapshot const& snapshot) noexcept
    {
        try
        {
            if (m_appliedPageFallback || !snapshot.Gathered)
            {
                return;
            }

            m_appliedPageFallback = true;

            // Opened from a feedback notification: start where the muted loopback is, if only one
            // page has one. Otherwise the usual rules below apply.
            if (App::StartupOptions().ShowFeedback)
            {
                bool loopbackHasFeedback{ false };
                bool basicHasFeedback{ false };

                if (snapshot.Loopback.CanProtectFromFeedback && snapshot.LoopbackEntries != nullptr)
                {
                    for (auto const& entry : snapshot.LoopbackEntries)
                    {
                        if (entry != nullptr && entry.IsMutedForFeedback())
                        {
                            loopbackHasFeedback = true;
                            break;
                        }
                    }
                }

                if (snapshot.BasicLoopback.CanProtectFromFeedback && snapshot.BasicLoopbackEntries != nullptr)
                {
                    for (auto const& entry : snapshot.BasicLoopbackEntries)
                    {
                        if (entry != nullptr && entry.IsMutedForFeedback())
                        {
                            basicHasFeedback = true;
                            break;
                        }
                    }
                }

                if (loopbackHasFeedback != basicHasFeedback)
                {
                    MainNavigation().SelectedItem(loopbackHasFeedback ?
                        LoopbacksNavigationItem().as<foundation::IInspectable>() :
                        BasicLoopbacksNavigationItem().as<foundation::IInspectable>());

                    return;
                }
            }

            auto const basicUsable = snapshot.BasicLoopback.Available && snapshot.BasicLoopback.CanList;
            auto const loopbackUsable = snapshot.Loopback.Available;

            auto const showingBasic =
                BasicLoopbacksPanel().Visibility() == xaml::Visibility::Visible;

            if (showingBasic && !basicUsable && loopbackUsable)
            {
                MainNavigation().SelectedItem(LoopbacksNavigationItem().as<foundation::IInspectable>());
            }
            else if (!showingBasic && !loopbackUsable && basicUsable)
            {
                MainNavigation().SelectedItem(BasicLoopbacksNavigationItem().as<foundation::IInspectable>());
            }
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to choose the opening page.")
    }

    void MainWindow::ApplyLoopbacks(ServiceSnapshot const& snapshot) noexcept
    {
        try
        {
            auto const& transport = snapshot.Loopback;

            // Listing, creating and deleting have been in the in-box transport since it shipped,
            // so the page works wherever the transport is present at all. Anything added since is
            // offered only when the transport says it has it, because a machine takes weeks to
            // pick up a servicing update and must not be left with a dead page in the meantime.
            auto const usable = transport.Available;

            if (!transport.Available)
            {
                LoopbackUnavailableBar().Severity(controls::InfoBarSeverity::Error);
                LoopbackUnavailableBar().Title(res::GetString(L"LoopbackUnavailableTitle"));
                LoopbackUnavailableBar().Message(res::GetString(L"LoopbackMissingMessage"));
                LoopbackUnavailableBar().IsOpen(true);
            }
            else if (auto const missing = MissingFeatureList(
                transport.CanMute, transport.CanCustomize, transport.CanSetImage); !missing.empty())
            {
                LoopbackUnavailableBar().Severity(controls::InfoBarSeverity::Informational);
                LoopbackUnavailableBar().Title(res::GetString(L"LoopbackLimitedTitle"));
                LoopbackUnavailableBar().Message(res::FormatString(L"LoopbackLimitedMessageFormat", missing));
                LoopbackUnavailableBar().IsOpen(true);
            }
            else
            {
                LoopbackUnavailableBar().IsOpen(false);
            }

            LoopbacksListView().Visibility(usable ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            CreateLoopbackButton().IsEnabled(usable);

            LoopbackImagePanel().Visibility(
                transport.CanSetImage ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            EditLoopbackImagePanel().Visibility(
                transport.CanSetImage ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            m_loopbackCanProtectFromFeedback = transport.CanProtectFromFeedback;

            LoopbackFeedbackPanel().Visibility(
                transport.CanProtectFromFeedback ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            EditLoopbackFeedbackPanel().Visibility(
                transport.CanProtectFromFeedback ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            // there is only ever one default pair, so the offer disappears once it exists
            CreateDefaultLoopbackButton().Visibility(
                (usable && !transport.DefaultExists) ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (!usable)
            {
                m_loopbacks.Clear();
                NoLoopbacksText().Visibility(xaml::Visibility::Collapsed);
                LoopbackFeedbackBar().IsOpen(false);

                return;
            }

            bool anyMutedForFeedback{ false };

            std::vector<native::LoopbackRowData> incoming{};

            if (snapshot.LoopbackEntries != nullptr)
            {
                for (auto const& entry : snapshot.LoopbackEntries)
                {
                    if (entry == nullptr || entry.EndpointA() == nullptr || entry.EndpointB() == nullptr)
                    {
                        continue;
                    }

                    native::LoopbackRowData row{};

                    row.AssociationId = AssociationKey(entry.AssociationId());

                    row.NameA = entry.EndpointA().Name();
                    row.DescriptionA = entry.EndpointA().Description();
                    row.EndpointDeviceIdA = entry.EndpointA().EndpointDeviceId();

                    row.NameB = entry.EndpointB().Name();
                    row.DescriptionB = entry.EndpointB().Description();
                    row.EndpointDeviceIdB = entry.EndpointB().EndpointDeviceId();

                    // the pair shares one picture; the A side is where it is stored
                    row.ImageFileName = entry.EndpointA().ImageFileName();

                    row.HasSecondEndpoint = true;
                    row.DisplayName = PairDisplayName(row.NameA, row.NameB);

                    row.IsMuted = entry.IsMuted();

                    // an older transport never reports these, and the SDK then says it is off
                    row.IsMutedForFeedback = transport.CanProtectFromFeedback && entry.IsMutedForFeedback();
                    row.IsFeedbackProtectionOn = transport.CanProtectFromFeedback &&
                        entry.FeedbackProtection() == midi2loop::MidiLoopbackFeedbackProtection::Mute;
                    row.FeedbackText = FeedbackStatusText(row.IsMutedForFeedback, entry.FeedbackDetectedTime());
                    anyMutedForFeedback = anyMutedForFeedback || row.IsMutedForFeedback;

                    row.MuteButtonLabel = res::GetString(row.IsMuted ? L"UnmuteButtonText" : L"MuteButtonText");
                    row.MuteButtonAccessibleName = res::FormatString(
                        row.IsMuted ? L"UnmuteButtonAccessibleNameFormat" : L"MuteButtonAccessibleNameFormat",
                        row.DisplayName);
                    row.DeleteButtonAccessibleName = res::FormatString(
                        L"DeleteButtonAccessibleNameFormat", row.DisplayName);
                    row.EditButtonAccessibleName = res::FormatString(
                        L"EditButtonAccessibleNameFormat", row.DisplayName);

                    row.IsPersisted = Contains(transport.SavedIds, row.AssociationId);
                    row.PersistenceText = res::GetString(
                        row.IsPersisted ? L"LoopbackIsPersistedText" : L"LoopbackIsTransientText");

                    incoming.push_back(row);
                }
            }

            ReconcileRows(m_loopbacks, incoming, m_loopbackOrder, transport.CanMute, transport.CanCustomize);

            LoopbackFeedbackBar().IsOpen(anyMutedForFeedback);

            NoLoopbacksText().Visibility(
                m_loopbacks.Size() == 0 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to show the current loopbacks.")
    }

    void MainWindow::ApplyBasicLoopbacks(ServiceSnapshot const& snapshot) noexcept
    {
        try
        {
            auto const& transport = snapshot.BasicLoopback;

            auto const usable = transport.Available && transport.CanList;

            BasicLoopbackUnavailableBar().Message(res::GetString(
                transport.Available ? L"BasicLoopbackTooOldMessage" : L"BasicLoopbackMissingMessage"));

            BasicLoopbackUnavailableBar().IsOpen(!usable);
            BasicLoopbacksListView().Visibility(usable ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            CreateBasicLoopbackButton().IsEnabled(usable);
            ImportLoopbacksButton().IsEnabled(usable);

            BasicLoopbackImagePanel().Visibility(
                transport.CanSetImage ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            EditBasicLoopbackImagePanel().Visibility(
                transport.CanSetImage ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            m_basicLoopbackCanProtectFromFeedback = transport.CanProtectFromFeedback;

            BasicLoopbackFeedbackPanel().Visibility(
                transport.CanProtectFromFeedback ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            EditBasicLoopbackFeedbackPanel().Visibility(
                transport.CanProtectFromFeedback ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            CreateDefaultBasicLoopbackButton().Visibility(
                (usable && !transport.DefaultExists) ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (!usable)
            {
                m_basicLoopbacks.Clear();
                NoBasicLoopbacksText().Visibility(xaml::Visibility::Collapsed);
                BasicLoopbackFeedbackBar().IsOpen(false);

                return;
            }

            bool anyMutedForFeedback{ false };

            std::vector<native::LoopbackRowData> incoming{};

            if (snapshot.BasicLoopbackEntries != nullptr)
            {
                for (auto const& entry : snapshot.BasicLoopbackEntries)
                {
                    if (entry == nullptr)
                    {
                        continue;
                    }

                    native::LoopbackRowData row{};

                    row.AssociationId = AssociationKey(entry.AssociationId());

                    row.NameA = entry.Name();
                    row.DescriptionA = entry.Description();
                    row.EndpointDeviceIdA = entry.EndpointDeviceId();
                    row.ImageFileName = entry.ImageFileName();

                    row.HasSecondEndpoint = false;
                    row.DisplayName = row.NameA.empty() ? res::GetString(L"UnnamedLoopback") : row.NameA;

                    row.IsMuted = entry.IsMuted();

                    row.IsMutedForFeedback = transport.CanProtectFromFeedback && entry.IsMutedForFeedback();
                    row.IsFeedbackProtectionOn = transport.CanProtectFromFeedback &&
                        entry.FeedbackProtection() == midi2bloop::MidiBasicLoopbackFeedbackProtection::Mute;
                    row.FeedbackText = FeedbackStatusText(row.IsMutedForFeedback, entry.FeedbackDetectedTime());
                    anyMutedForFeedback = anyMutedForFeedback || row.IsMutedForFeedback;

                    row.MuteButtonLabel = res::GetString(row.IsMuted ? L"UnmuteButtonText" : L"MuteButtonText");
                    row.MuteButtonAccessibleName = res::FormatString(
                        row.IsMuted ? L"UnmuteButtonAccessibleNameFormat" : L"MuteButtonAccessibleNameFormat",
                        row.DisplayName);
                    row.DeleteButtonAccessibleName = res::FormatString(
                        L"DeleteButtonAccessibleNameFormat", row.DisplayName);
                    row.EditButtonAccessibleName = res::FormatString(
                        L"EditButtonAccessibleNameFormat", row.DisplayName);

                    row.IsPersisted = Contains(transport.SavedIds, row.AssociationId);
                    row.PersistenceText = res::GetString(
                        row.IsPersisted ? L"LoopbackIsPersistedText" : L"LoopbackIsTransientText");

                    row.MessageCount = entry.MessageCount();
                    row.HasMessageCount = true;

                    incoming.push_back(row);
                }
            }

            ReconcileRows(m_basicLoopbacks, incoming, m_basicLoopbackOrder, transport.CanMute, transport.CanCustomize);

            BasicLoopbackFeedbackBar().IsOpen(anyMutedForFeedback);

            NoBasicLoopbacksText().Visibility(
                m_basicLoopbacks.Size() == 0 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to show the current basic loopbacks.")
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::FeedbackStatusText(
        bool const isMutedForFeedback,
        foundation::DateTime const& detectedTime) noexcept
    {
        if (!isMutedForFeedback)
        {
            return {};
        }

        try
        {
            auto const ticks = detectedTime.time_since_epoch().count();

            SYSTEMTIME utc{};
            SYSTEMTIME local{};

            // a DateTime and a FILETIME count the same ticks from the same epoch
            FILETIME fileTime{};
            fileTime.dwLowDateTime = static_cast<DWORD>(static_cast<uint64_t>(ticks) & 0xFFFFFFFF);
            fileTime.dwHighDateTime = static_cast<DWORD>(static_cast<uint64_t>(ticks) >> 32);

            if (ticks <= 0 ||
                !::FileTimeToSystemTime(&fileTime, &utc) ||
                !::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
            {
                return res::GetString(L"MutedForFeedbackText");
            }

            wchar_t date[80]{};
            wchar_t time[80]{};

            if (::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, date, ARRAYSIZE(date), nullptr) == 0 ||
                ::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, time, ARRAYSIZE(time)) == 0)
            {
                return res::GetString(L"MutedForFeedbackText");
            }

            return res::FormatString(L"MutedForFeedbackTextFormat", std::wstring{ date }, std::wstring{ time });
        }
        catch (...)
        {
            return res::GetString(L"MutedForFeedbackText");
        }
    }

    _Use_decl_annotations_
    void MainWindow::ReconcileRows(
        collections::IObservableVector<midiloopbacksetup::LoopbackItem> const& rows,
        std::vector<native::LoopbackRowData> const& incoming,
        std::unordered_map<std::wstring, int32_t> const& displayOrders,
        bool const canMute,
        bool const canCustomize) noexcept
    {
        try
        {
            // update in place or add
            for (auto const& data : incoming)
            {
                midiloopbacksetup::LoopbackItem item{ nullptr };

                for (auto const& existing : rows)
                {
                    if (existing != nullptr && existing.AssociationId() == data.AssociationId)
                    {
                        item = existing;
                        break;
                    }
                }

                if (item == nullptr)
                {
                    auto created = winrt::make_self<LoopbackItem>();
                    created->InternalInitialize(data.AssociationId);

                    item = *created;

                    rows.Append(item);
                }

                auto const self = winrt::get_self<LoopbackItem>(item);

                if (self != nullptr)
                {
                    self->InternalUpdate(data);
                }

                item.CanMute(canMute);
                item.CanCustomize(canCustomize);
            }

            // anything the service no longer reports has been removed, here or elsewhere
            for (int32_t i = static_cast<int32_t>(rows.Size()) - 1; i >= 0; i--)
            {
                auto const existing = rows.GetAt(static_cast<uint32_t>(i));

                auto const stillPresent = existing != nullptr &&
                    std::any_of(incoming.begin(), incoming.end(),
                        [&existing](native::LoopbackRowData const& data)
                        {
                            return data.AssociationId == existing.AssociationId();
                        });

                if (!stillPresent)
                {
                    rows.RemoveAt(static_cast<uint32_t>(i));
                }
            }

            // the customer's arrangement first, then alphabetical for anything never placed
            auto const positionOf = [&](winrt::hstring const& id) -> int32_t
                {
                    if (auto const found = displayOrders.find(std::wstring{ id }); found != displayOrders.end())
                    {
                        return found->second;
                    }

                    return UnorderedPosition;
                };

            std::vector<midiloopbacksetup::LoopbackItem> sorted{};

            for (auto const& row : rows)
            {
                sorted.push_back(row);
            }

            std::stable_sort(sorted.begin(), sorted.end(),
                [&](midiloopbacksetup::LoopbackItem const& left, midiloopbacksetup::LoopbackItem const& right)
                {
                    auto const leftPosition = positionOf(left.AssociationId());
                    auto const rightPosition = positionOf(right.AssociationId());

                    if (leftPosition != rightPosition)
                    {
                        return leftPosition < rightPosition;
                    }

                    return std::wstring{ Lowered(left.DisplayName()) } < std::wstring{ Lowered(right.DisplayName()) };
                });

            for (uint32_t index = 0; index < sorted.size(); index++)
            {
                sorted[index].DisplayOrder(static_cast<int32_t>(index));

                if (rows.GetAt(index) != sorted[index])
                {
                    // moving rather than replacing, so the item keeps its container and the row
                    // does not flash on every poll
                    uint32_t current{ 0 };

                    if (rows.IndexOf(sorted[index], current))
                    {
                        rows.RemoveAt(current);
                    }

                    rows.InsertAt(index, sorted[index]);
                }
            }
        }
        MIDI_LOOPSETUP_CATCH_AND_LOG(L"Unable to update the list of loopbacks.")
    }
}
