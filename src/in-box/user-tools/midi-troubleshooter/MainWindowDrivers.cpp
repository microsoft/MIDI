// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "StringResources.h"

namespace native = ::miditroubleshooter;
namespace res = ::miditroubleshooter::resources;

namespace winrt::miditroubleshooter::implementation
{
    namespace
    {
        // The data context of a control inside a DataTemplate is the row it was realized for.
        miditroubleshooter::DriverDeviceItem ItemFromSender(_In_ foundation::IInspectable const& sender) noexcept
        {
            try
            {
                auto const element = sender.try_as<xaml::FrameworkElement>();

                if (element == nullptr)
                {
                    return nullptr;
                }

                return element.DataContext().try_as<miditroubleshooter::DriverDeviceItem>();
            }
            catch (...)
            {
                return nullptr;
            }
        }

        winrt::hstring DriverDescription(_In_ native::HardwareDeviceInfo const& device) noexcept
        {
            switch (device.CurrentDriver)
            {
            case native::DeviceDriverKind::UniversalMidiPacket:
                return res::GetString(L"DriverKindUmp");

            case native::DeviceDriverKind::ClassicUsbAudio:
                return res::GetString(L"DriverKindClassic");

            case native::DeviceDriverKind::UsbAudio2:
                return res::GetString(L"DriverKindUsbAudio2");

            case native::DeviceDriverKind::Vendor:
                return res::FormatString(L"DriverKindVendorFormat",
                    device.DriverProvider.empty() ?
                        res::GetString(L"ValueUnknown") : winrt::hstring{ device.DriverProvider });

            default:
                return res::GetString(L"DriverKindUnknown");
            }
        }

        // the short tag for the driver a device uses, and its StatusPill severity
        winrt::hstring DriverShortName(_In_ native::HardwareDeviceInfo const& device) noexcept
        {
            switch (device.CurrentDriver)
            {
            case native::DeviceDriverKind::UniversalMidiPacket: return res::GetString(L"DriverShortUmp");
            case native::DeviceDriverKind::ClassicUsbAudio:     return res::GetString(L"DriverShortClassic");
            case native::DeviceDriverKind::UsbAudio2:           return res::GetString(L"DriverShortUsbAudio2");
            case native::DeviceDriverKind::Vendor:              return res::GetString(L"DriverShortVendor");
            default:                                            return res::GetString(L"DriverShortUnknown");
            }
        }

        int32_t DriverPillSeverity(_In_ native::HardwareDeviceInfo const& device) noexcept
        {
            switch (device.CurrentDriver)
            {
            case native::DeviceDriverKind::UniversalMidiPacket: return 3;
            case native::DeviceDriverKind::Vendor:              return 5;
            default:                                            return 4;
            }
        }

        void ApplyKorgPackageCard(
            _In_ std::vector<native::DriverPackageInfo> const& packages,
            _In_ controls::Button const& button,
            _In_ controls::TextBlock const& status,
            _In_ miditroubleshooter::StatusPill const& pill,
            _In_ std::wstring_view const notInstalledKey,
            _In_ bool const elevated) noexcept
        {
            try
            {
                button.IsEnabled(!packages.empty() && elevated);

                pill.Severity(packages.empty() ? 0 : 1);
                pill.Text(res::GetString(packages.empty() ? L"KorgPillNotInstalled" : L"KorgPillInstalled"));

                // Uninstall is the page's main job only when there is something to uninstall.
                auto const styleKey = winrt::box_value(packages.empty() ? L"DefaultButtonStyle" : L"AccentButtonStyle");

                if (auto const style = xaml::Application::Current().Resources().TryLookup(styleKey))
                {
                    button.Style(style.as<xaml::Style>());
                }

                if (packages.empty())
                {
                    status.Text(res::GetString(notInstalledKey));
                    return;
                }

                std::wstring names{};

                for (auto const& package : packages)
                {
                    auto const item = package.DisplayName.empty() ?
                        package.PublishedName :
                        std::wstring{ res::FormatString(L"KorgDriverPackageNameFormat", package.PublishedName, package.DisplayName) };

                    names = names.empty() ?
                        item :
                        std::wstring{ res::FormatString(L"KorgDriverPackageListFormat", names, item) };
                }

                status.Text(res::FormatString(
                    L"KorgDriverFoundFormat",
                    static_cast<uint32_t>(packages.size()),
                    winrt::hstring{ names }));
            }
            MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show a driver package card.")
        }

        void ApplyInMusicPackageCard(
            _In_ std::vector<native::DriverPackageInfo> const& packages,
            _In_ controls::Button const& button,
            _In_ controls::TextBlock const& status,
            _In_ miditroubleshooter::StatusPill const& pill,
            _In_ bool const elevated) noexcept
        {
            try
            {
                auto const crashes = std::any_of(packages.begin(), packages.end(),
                    [](native::DriverPackageInfo const& package) { return package.KnownToCrash; });

                button.IsEnabled(!packages.empty() && elevated);

                pill.Severity(packages.empty() ? 0 : crashes ? 2 : 1);
                pill.Text(res::GetString(packages.empty() ? L"KorgPillNotInstalled" : L"KorgPillInstalled"));

                auto const styleKey = winrt::box_value(packages.empty() ? L"DefaultButtonStyle" : L"AccentButtonStyle");

                if (auto const style = xaml::Application::Current().Resources().TryLookup(styleKey))
                {
                    button.Style(style.as<xaml::Style>());
                }

                if (packages.empty())
                {
                    status.Text(res::GetString(L"InMusicDriverNotInstalled"));
                    return;
                }

                std::wstring names{};

                for (auto const& package : packages)
                {
                    auto const item = std::wstring{ res::FormatString(L"InMusicDriverPackageFormat",
                        package.PublishedName,
                        package.DisplayName.empty() ? package.Provider : package.DisplayName,
                        package.DriverYear) };

                    names = names.empty() ?
                        item :
                        std::wstring{ res::FormatString(L"KorgDriverPackageListFormat", names, item) };
                }

                std::wstring text{ res::FormatString(L"KorgDriverFoundFormat", static_cast<uint32_t>(packages.size()), winrt::hstring{ names }) };

                if (crashes)
                {
                    text += L" ";
                    text += res::GetString(L"InMusicDriverKnownToCrash");
                }

                status.Text(winrt::hstring{ text });
            }
            MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the inMusic driver package card.")
        }

        // Both Windows MIDI Services SDK applications and WinMM applications register a session:
        // wdmaud2.drv runs in the application's own process, so the service records the real
        // process. The session name is what tells the two apart. Blocking, so it runs on a
        // background thread.
        std::vector<std::wstring> ActiveMidiClientDescriptions() noexcept
        {
            std::vector<std::wstring> clients{};

            try
            {
                auto const sessions = midi2rept::MidiReporting::GetActiveSessions();

                if (sessions == nullptr)
                {
                    return clients;
                }

                for (auto const& session : sessions)
                {
                    auto const sessionName = session.SessionName();

                    std::wstring description{ sessionName.empty() ?
                        res::FormatString(
                            L"SessionProcessFormat",
                            session.ProcessName(),
                            static_cast<uint64_t>(session.ProcessId())) :
                        res::FormatString(
                            L"DriverChangeServiceRestartClientFormat",
                            session.ProcessName(),
                            static_cast<uint64_t>(session.ProcessId()),
                            sessionName) };

                    if (std::find(clients.begin(), clients.end(), description) == clients.end())
                    {
                        clients.push_back(std::move(description));
                    }
                }
            }
            MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to list the active MIDI sessions.")

            return clients;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncAction MainWindow::OfferDriverChangeFollowUpAsync(
        native::DriverChangeFollowUp const followUp)
    {
        auto lifetime = get_strong();

        m_driverFollowUp = followUp;

        try
        {
            switch (followUp)
            {
            case native::DriverChangeFollowUp::RestartWindows:
                ShowDriverFollowUp(
                    controls::InfoBarSeverity::Warning,
                    L"DriverFollowUpRestartWindowsTitle",
                    L"DriverChangeRestartMessage");

                co_await OfferRestartAsync(res::GetString(L"DriverChangeRestartMessage"));
                break;

            case native::DriverChangeFollowUp::RestartMidiService:
                ShowDriverFollowUp(
                    controls::InfoBarSeverity::Warning,
                    L"DriverFollowUpRestartServiceTitle",
                    L"DriverChangeServiceRestartMessage");

                co_await OfferServiceRestartAsync(
                    res::GetString(L"DriverChangeServiceRestartMessage"),
                    DriversStatusText(),
                    DriversProgressRing());
                break;

            case native::DriverChangeFollowUp::ReplugDevice:
                ShowDriverFollowUp(
                    controls::InfoBarSeverity::Warning,
                    L"DriverFollowUpReplugTitle",
                    L"DriverChangeReplugMessage");

                if (m_openDialog == nullptr)
                {
                    ReplugDeviceDialogText().Text(res::GetString(L"DriverChangeReplugMessage"));
                    ReplugDeviceDialog().XamlRoot(Content().XamlRoot());

                    m_openDialog = ReplugDeviceDialog();

                    co_await ReplugDeviceDialog().ShowAsync();

                    m_openDialog = nullptr;
                }
                break;

            default:
                ShowDriverFollowUp(
                    controls::InfoBarSeverity::Success,
                    L"DriverFollowUpNoneTitle",
                    L"DriverChangeNothingNeeded");
                break;
            }
        }
        catch (...)
        {
            m_openDialog = nullptr;

            MIDI_TSHOOT_LOG_GENERAL_EXCEPTION(L"Unable to offer the follow-up for a driver change.");
        }
    }

    _Use_decl_annotations_
    void MainWindow::ShowDriverFollowUp(
        controls::InfoBarSeverity const severity,
        std::wstring_view const titleKey,
        std::wstring_view const messageKey) noexcept
    {
        try
        {
            DriverFollowUpInfoBar().Severity(severity);
            DriverFollowUpInfoBar().Title(res::GetString(titleKey));
            DriverFollowUpInfoBar().Message(res::GetString(messageKey));
            DriverFollowUpInfoBar().IsOpen(true);
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the driver change outcome.")
    }

    void MainWindow::OnMidiServiceRestarted() noexcept
    {
        try
        {
            if (m_driverFollowUp != native::DriverChangeFollowUp::RestartMidiService)
            {
                return;
            }

            m_driverFollowUp = native::DriverChangeFollowUp::None;

            // A banner the customer already dismissed does not come back just to say it is done.
            if (!DriverFollowUpInfoBar().IsOpen())
            {
                return;
            }

            ShowDriverFollowUp(
                controls::InfoBarSeverity::Success,
                L"DriverFollowUpNoneTitle",
                L"DriverChangeServiceRestartedMessage");
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to retire the driver change outcome.")
    }

    _Use_decl_annotations_
    foundation::IAsyncAction MainWindow::OfferServiceRestartAsync(
        winrt::hstring const message,
        controls::TextBlock const statusText,
        controls::ProgressRing const progressRing)
    {
        auto lifetime = get_strong();

        if (m_openDialog != nullptr)
        {
            co_return;
        }

        try
        {
            std::vector<std::wstring> clients{};

            co_await native::RunOnBackgroundAsync([&clients]()
                {
                    clients = ActiveMidiClientDescriptions();
                });

            if (m_closing)
            {
                co_return;
            }

            std::wstring text{ message };

            if (!clients.empty())
            {
                text += L"\r\n\r\n";
                text += res::GetString(L"DriverChangeServiceRestartClientsIntro");

                for (auto const& client : clients)
                {
                    text += L"\r\n\x2022 ";
                    text += client;
                }

                text += L"\r\n\r\n";
                text += res::GetString(L"DriverChangeServiceRestartClientsOutro");
            }

            RestartServiceDialogText().Text(winrt::hstring{ text });
            RestartServiceDialog().XamlRoot(Content().XamlRoot());

            m_openDialog = RestartServiceDialog();

            auto const answer = co_await RestartServiceDialog().ShowAsync();

            m_openDialog = nullptr;

            // Later is a real answer. The change is already in place either way.
            if (answer != controls::ContentDialogResult::Primary || m_closing)
            {
                co_return;
            }

            progressRing.IsActive(true);
            statusText.Text(res::GetString(L"ServiceRestarting"));

            auto const clearRing = wil::scope_exit([this, progressRing]() noexcept
                {
                    try
                    {
                        if (!m_closing)
                        {
                            progressRing.IsActive(false);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            native::ServiceOperationResult restart{};

            co_await native::RunOnBackgroundAsync([&restart]()
                {
                    restart = native::RestartMidiService();
                });

            if (m_closing)
            {
                co_return;
            }

            statusText.Text(restart.Succeeded ?
                res::GetString(L"ServiceRestarted") :
                res::FormatString(L"ServiceRestartFailedFormat", winrt::hstring{ restart.ErrorMessage }));

            if (restart.Succeeded)
            {
                OnMidiServiceRestarted();
            }
        }
        catch (...)
        {
            m_openDialog = nullptr;

            MIDI_TSHOOT_LOG_GENERAL_EXCEPTION(L"Unable to offer a restart of the service.");
        }
    }

    _Use_decl_annotations_
    void MainWindow::ApplyDriverDevices(
        std::vector<native::HardwareDeviceInfo> const& devices,
        std::vector<native::DriverPackageInfo> const& korgUsbPackages,
        std::vector<native::DriverPackageInfo> const& korgBlePackages,
        native::FlaggedDriverPackages const& flaggedPackages) noexcept
    {
        try
        {
            m_driverDevices.Clear();

            for (auto const& device : devices)
            {
                auto item = winrt::make<DriverDeviceItem>();

                auto const infName = device.DriverInfName.empty() ?
                    res::GetString(L"ValueUnknown") : winrt::hstring{ device.DriverInfName };
                auto const version = device.DriverVersion.empty() ?
                    res::GetString(L"ValueUnknown") : winrt::hstring{ device.DriverVersion };

                auto const driverText = res::FormatString(L"DriverCurrentFormat",
                    DriverDescription(device), infName, version);

                auto const onUmp = device.CurrentDriver == native::DeviceDriverKind::UniversalMidiPacket;
                auto const onClassic = device.CurrentDriver == native::DeviceDriverKind::ClassicUsbAudio;

                // Vendor drivers say who made them; the two class drivers need no more than their name.
                auto const driverDetail = device.CurrentDriver == native::DeviceDriverKind::Vendor ?
                    res::FormatString(L"DriverDetailVendorFormat",
                        device.DriverProvider.empty() ? res::GetString(L"ValueUnknown") : winrt::hstring{ device.DriverProvider },
                        infName, version) :
                    res::FormatString(L"DriverDetailFormat", infName, version);

                winrt::get_self<DriverDeviceItem>(item)->Initialize(
                    winrt::hstring{ device.InstanceId },
                    device.Name.empty() ?
                        winrt::hstring{ device.InstanceId } : winrt::hstring{ device.Name },
                    winrt::hstring{ device.InstanceId },
                    driverText,
                    device.HasProblem ?
                        res::FormatString(L"DriverProblemFormat", static_cast<uint32_t>(device.ProblemCode)) :
                        winrt::hstring{},
                    // the driver already in use is not something to switch to
                    device.CanUseUniversalMidiPacketDriver && !onUmp,
                    device.CanUseClassicDriver && !onClassic);

                winrt::get_self<DriverDeviceItem>(item)->SetDriverCard(
                    DriverShortName(device),
                    DriverPillSeverity(device),
                    driverDetail,
                    res::GetString(onUmp ? L"UsingUmpDriverText" : L"UseUmpDriverText"),
                    res::GetString(onClassic ? L"UsingClassicDriverText" : L"UseClassicDriverText"));

                m_driverDevices.Append(item);
            }

            m_korgUsbPackages = korgUsbPackages;
            m_korgBlePackages = korgBlePackages;

            ApplyKorgPackageCard(
                korgUsbPackages, RemoveKorgDriverButton(), KorgDriverStatusText(), KorgUsbPill(),
                L"KorgDriverNotInstalled", m_elevated);

            ApplyKorgPackageCard(
                korgBlePackages, RemoveKorgBleDriverButton(), KorgBleDriverStatusText(), KorgBlePill(),
                L"KorgBleDriverNotInstalled", m_elevated);

            m_inMusicPackages = flaggedPackages.OldInMusic;

            ApplyInMusicPackageCard(
                m_inMusicPackages, RemoveInMusicDriverButton(), InMusicDriverStatusText(), InMusicPill(), m_elevated);

            m_esiPackages = flaggedPackages.EsiMidiPort;

            ApplyKorgPackageCard(
                m_esiPackages, RemoveEsiDriverButton(), EsiDriverStatusText(), EsiPill(),
                L"EsiDriverNotInstalled", m_elevated);

            DriversStatusText().Text(devices.empty() ?
                res::GetString(L"DriversNoDevices") :
                res::FormatString(L"DriversDeviceCountFormat", static_cast<uint32_t>(devices.size())));

            SummarizeDevicesForOverview(devices, !korgUsbPackages.empty(), !korgBlePackages.empty(), flaggedPackages);
            UpdateOverview();
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the driver devices.")
    }

    _Use_decl_annotations_
    void MainWindow::SummarizeDevicesForOverview(
        std::vector<native::HardwareDeviceInfo> const& devices,
        bool const korgUsbInstalled,
        bool const korgBleInstalled,
        native::FlaggedDriverPackages const& flaggedPackages) noexcept
    {
        auto& summary = m_overview.DeviceCounts;

        summary = {};
        summary.Known = true;
        summary.Total = static_cast<uint32_t>(devices.size());
        summary.KorgUsbInstalled = korgUsbInstalled;
        summary.KorgBleInstalled = korgBleInstalled;
        summary.OldInMusicPackages = static_cast<uint32_t>(flaggedPackages.OldInMusic.size());
        summary.InMusicKnownToCrash = std::any_of(flaggedPackages.OldInMusic.begin(), flaggedPackages.OldInMusic.end(),
            [](native::DriverPackageInfo const& package) { return package.KnownToCrash; });
        summary.EsiMidiPortInstalled = !flaggedPackages.EsiMidiPort.empty();

        for (auto const& device : devices)
        {
            switch (device.CurrentDriver)
            {
            case native::DeviceDriverKind::UniversalMidiPacket: summary.NewDriver++; break;
            case native::DeviceDriverKind::ClassicUsbAudio:     summary.ClassicDriver++; break;
            default:                                            summary.OtherDriver++; break;
            }

            if (device.HasProblem)
            {
                summary.WithProblems++;
            }
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnRefreshDriversClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        try
        {
            RefreshDriversButton().IsEnabled(false);
            DriversProgressRing().IsActive(true);
            DriversStatusText().Text(res::GetString(L"DriversScanning"));

            // Runs on the closing and the exception paths too, so a scan that goes wrong cannot
            // leave the page spinning with its refresh button dead.
            auto const clearBusy = wil::scope_exit([this]() noexcept
                {
                    try
                    {
                        if (!m_closing)
                        {
                            DriversProgressRing().IsActive(false);
                            RefreshDriversButton().IsEnabled(true);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            std::vector<native::HardwareDeviceInfo> devices{};
            std::vector<native::DriverPackageInfo> korgUsbPackages{};
            std::vector<native::DriverPackageInfo> korgBlePackages{};
            native::FlaggedDriverPackages flaggedPackages{};

            co_await native::RunOnBackgroundAsync([&devices, &korgUsbPackages, &korgBlePackages, &flaggedPackages]()
                {
                    devices = native::EnumerateMidiHardwareDevices();
                    korgUsbPackages = native::FindKorgDriverPackages(native::KorgDriverKind::UsbMidi);
                    korgBlePackages = native::FindKorgDriverPackages(native::KorgDriverKind::BleMidi);
                    flaggedPackages = native::FindFlaggedDriverPackages();
                });

            if (m_closing)
            {
                co_return;
            }

            ApplyDriverDevices(devices, korgUsbPackages, korgBlePackages, flaggedPackages);
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to enumerate the devices.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnUseUmpDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        auto const item = ItemFromSender(sender);

        if (item == nullptr || item.IsBusy())
        {
            co_return;
        }

        try
        {
            if (!RequireElevation())
            {
                co_return;
            }

            auto const confirmed = co_await ConfirmAsync(
                res::GetString(L"DriverChangeConfirmTitle"),
                res::FormatString(L"DriverChangeToUmpConfirmFormat", item.Name()));

            if (!confirmed)
            {
                co_return;
            }

            auto const instanceId = std::wstring{ item.InstanceId() };

            item.IsBusy(true);

            // fires on the closing and the exception paths too, so neither the row nor the page
            // can be left marked busy with no way back other than a refresh
            auto const clearBusy = wil::scope_exit([this, &item]() noexcept
                {
                    try
                    {
                        item.IsBusy(false);

                        if (!m_closing)
                        {
                            DriversProgressRing().IsActive(false);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            DriversProgressRing().IsActive(true);
            DriverFollowUpInfoBar().IsOpen(false);
            m_driverFollowUp = native::DriverChangeFollowUp::None;
            DriversStatusText().Text(res::GetString(L"DriverChanging"));

            native::DriverOperationResult result{};

            co_await native::RunOnBackgroundAsync([&result, &instanceId]()
                {
                    result = native::SetDeviceDriver(instanceId, native::DeviceDriverKind::UniversalMidiPacket);
                });

            if (m_closing)
            {
                co_return;
            }

            DriversStatusText().Text(winrt::hstring{ result.Message });

            OnRefreshDriversClick(nullptr, nullptr);

            if (result.Succeeded)
            {
                co_await OfferDriverChangeFollowUpAsync(result.FollowUp);
            }
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to switch the device to the new class driver.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnUseClassicDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        auto const item = ItemFromSender(sender);

        if (item == nullptr || item.IsBusy())
        {
            co_return;
        }

        try
        {
            if (!RequireElevation())
            {
                co_return;
            }

            auto const confirmed = co_await ConfirmAsync(
                res::GetString(L"DriverChangeConfirmTitle"),
                res::FormatString(L"DriverChangeToClassicConfirmFormat", item.Name()));

            if (!confirmed)
            {
                co_return;
            }

            auto const instanceId = std::wstring{ item.InstanceId() };

            item.IsBusy(true);

            // fires on the closing and the exception paths too, so neither the row nor the page
            // can be left marked busy with no way back other than a refresh
            auto const clearBusy = wil::scope_exit([this, &item]() noexcept
                {
                    try
                    {
                        item.IsBusy(false);

                        if (!m_closing)
                        {
                            DriversProgressRing().IsActive(false);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            DriversProgressRing().IsActive(true);
            DriverFollowUpInfoBar().IsOpen(false);
            m_driverFollowUp = native::DriverChangeFollowUp::None;
            DriversStatusText().Text(res::GetString(L"DriverChanging"));

            native::DriverOperationResult result{};

            co_await native::RunOnBackgroundAsync([&result, &instanceId]()
                {
                    result = native::SetDeviceDriver(instanceId, native::DeviceDriverKind::ClassicUsbAudio);
                });

            if (m_closing)
            {
                co_return;
            }

            DriversStatusText().Text(winrt::hstring{ result.Message });

            OnRefreshDriversClick(nullptr, nullptr);

            if (result.Succeeded)
            {
                co_await OfferDriverChangeFollowUpAsync(result.FollowUp);
            }
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to switch the device to the classic class driver.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnRemoveKorgDriverClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        co_await RemoveOldDriverPackagesAsync(OldDriverSet::KorgUsb);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnRemoveKorgBleDriverClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        co_await RemoveOldDriverPackagesAsync(OldDriverSet::KorgBle);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnRemoveInMusicDriverClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        co_await RemoveOldDriverPackagesAsync(OldDriverSet::InMusic);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnRemoveEsiDriverClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        co_await RemoveOldDriverPackagesAsync(OldDriverSet::EsiMidiPort);
    }

    _Use_decl_annotations_
    foundation::IAsyncAction MainWindow::RemoveOldDriverPackagesAsync(OldDriverSet const set)
    {
        auto lifetime = get_strong();

        auto const isInMusic = set == OldDriverSet::InMusic;
        auto const isEsi = set == OldDriverSet::EsiMidiPort;

        try
        {
            if (!RequireElevation())
            {
                co_return;
            }

            auto const packages =
                set == OldDriverSet::KorgBle ? m_korgBlePackages :
                isInMusic ? m_inMusicPackages :
                isEsi ? m_esiPackages :
                m_korgUsbPackages;

            if (packages.empty())
            {
                co_return;
            }

            std::wstring message{ res::GetString(L"KorgRemoveConfirmIntro") };

            for (auto const& package : packages)
            {
                message += L"\r\n";
                message += res::FormatString(L"KorgRemoveConfirmItemFormat",
                    package.DisplayName.empty() ? package.PublishedName : package.DisplayName,
                    package.PublishedName);
            }

            message += L"\r\n\r\n";

            message +=
                set == OldDriverSet::KorgBle ? res::GetString(L"KorgBleRemoveConfirmOutro") :
                isInMusic ? res::GetString(L"InMusicRemoveConfirmOutro") :
                isEsi ? res::GetString(L"EsiRemoveConfirmOutro") :
                res::GetString(L"KorgRemoveConfirmOutro");

            auto const confirmed = co_await ConfirmAsync(
                res::GetString(isInMusic ? L"InMusicRemoveConfirmTitle" : isEsi ? L"EsiRemoveConfirmTitle" : L"KorgRemoveConfirmTitle"),
                winrt::hstring{ message });

            if (!confirmed)
            {
                co_return;
            }

            RemoveKorgDriverButton().IsEnabled(false);
            RemoveKorgBleDriverButton().IsEnabled(false);
            RemoveInMusicDriverButton().IsEnabled(false);
            RemoveEsiDriverButton().IsEnabled(false);
            DriversProgressRing().IsActive(true);
            DriversStatusText().Text(res::GetString(isInMusic ? L"InMusicRemoving" : isEsi ? L"EsiRemoving" : L"KorgRemoving"));

            // The buttons are put back by the refresh below, which reads what is still
            // installed. Only the ring has to be unwound by hand.
            auto const clearRing = wil::scope_exit([this]() noexcept
                {
                    try
                    {
                        if (!m_closing)
                        {
                            DriversProgressRing().IsActive(false);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            native::DriverOperationResult result{};

            co_await native::RunOnBackgroundAsync([&result, &packages]()
                {
                    result = native::RemoveDriverPackages(packages);
                });

            if (m_closing)
            {
                co_return;
            }

            std::wstring status{ result.Message };

            for (auto const& detail : result.Details)
            {
                status += L"  ";
                status += detail;
            }

            DriversStatusText().Text(winrt::hstring{ status });

            OnRefreshDriversClick(nullptr, nullptr);

            if (result.FollowUp == native::DriverChangeFollowUp::RestartWindows)
            {
                co_await OfferRestartAsync(res::GetString(
                    isInMusic ? L"InMusicRemoveRestartMessage" : isEsi ? L"EsiRemoveRestartMessage" : L"KorgRemoveRestartMessage"));
            }
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to remove an old driver package.")
    }
}
