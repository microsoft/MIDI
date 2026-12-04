// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"
#include "NavIcons.h"

#include "AppSettings.h"
#include "CommandLineOptions.h"
#include "DriverTools.h"
#include "OverviewPanel.xaml.h"
#include "RegistryRepair.h"
#include "ReportFile.h"
#include "ReproLog.h"
#include "ServiceControl.h"
#include "SystemInfo.h"
#include "SystemSettingsPanel.xaml.h"
#include "TroubleshooterItems.h"
#include "WindowChrome.h"

namespace winrt::miditroubleshooter::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        // runs before Activate, so it cannot touch the chrome instance
        void RestoreWindowPlacement();

        void OnRootLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRootSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);

        void OnAlwaysOnTopToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAppearanceButtonClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnCaptureStateClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnNavigationSelectionChanged(
            controls::NavigationView const& sender,
            controls::NavigationViewSelectionChangedEventArgs const& args);

        void OnRestartElevatedClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // API mode
        void OnApiModeSelectionChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnApplyApiModeClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // the "Change the API mode" button on the pages Legacy MIDI mode doesn't use
        void OnGoToApiModeClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // Diagnostics
        winrt::fire_and_forget OnRunMidiDiagClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRunMidiKsInfoClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCopyMidiDiagClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCopyMidiKsInfoClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnSaveMidiDiagClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnSaveMidiDiagZipClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnViewMidiDiagReportClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnSaveMidiKsInfoClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnSaveServiceDumpClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // Capture
        winrt::fire_and_forget OnStartCaptureClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnStopCaptureClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnCancelCaptureClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // Service health
        winrt::fire_and_forget OnRefreshServiceHealthClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRestartServiceClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnSetAutomaticStartClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnSetManualStartClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // Transports
        winrt::fire_and_forget OnToggleTransportClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRestartServiceForTransportsClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // Registry
        winrt::fire_and_forget OnRefreshRegistryClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRepairRegistryClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // Drivers
        winrt::fire_and_forget OnRefreshDriversClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnUseUmpDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnUseClassicDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRemoveKorgDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRemoveKorgBleDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRemoveInMusicDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRemoveEsiDriverClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // Active sessions: the copy button on a connection row
        void OnCopyEndpointIdClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

    private:
        // Everything the service knows, gathered off the UI thread in one pass.
        struct ServiceSnapshot
        {
            bool Gathered{ false };

            ::miditroubleshooter::ServiceStatus Service{};

            collections::IVectorView<midi2rept::MidiServiceSessionInfo> Sessions{ nullptr };
            collections::IVectorView<midi2rept::MidiServiceTransportPluginInfo> LoadedTransports{ nullptr };

            // what the registry says should exist, so a transport that failed to load still
            // shows up rather than silently vanishing
            std::vector<::miditroubleshooter::TransportRegistrationInfo> RegisteredTransports{};
        };

        void ShowPage(uint32_t const pageIndex) noexcept;
        controls::NavigationViewItem NavigationItemForPage(uint32_t const pageIndex) noexcept;
        uint32_t PageIndexForTag(winrt::hstring const& tag) noexcept;

        void ApplySystemInformation() noexcept;
        void ApplyElevationState() noexcept;

        void StartRefreshTimer() noexcept;
        void StopRefreshTimer() noexcept;

        // true when a page that polls the service is showing
        bool ServiceHealthPageVisible() const noexcept;

        winrt::fire_and_forget RequestServiceRefreshAsync() noexcept;
        static ServiceSnapshot GatherServiceSnapshot() noexcept;

        void ApplyServiceSnapshot(ServiceSnapshot const& snapshot) noexcept;
        void ApplySessions(ServiceSnapshot const& snapshot) noexcept;
        void ApplyTransports(ServiceSnapshot const& snapshot) noexcept;
        void ApplyServiceStatus(ServiceSnapshot const& snapshot) noexcept;

        void ApplyRegistryScan(::miditroubleshooter::RegistryScan const& scan) noexcept;
        void ApplyDriverDevices(
            _In_ std::vector<::miditroubleshooter::HardwareDeviceInfo> const& devices,
            _In_ std::vector<::miditroubleshooter::DriverPackageInfo> const& korgUsbPackages,
            _In_ std::vector<::miditroubleshooter::DriverPackageInfo> const& korgBlePackages,
            _In_ ::miditroubleshooter::FlaggedDriverPackages const& flaggedPackages) noexcept;

        // the old vendor driver packages the Drivers page offers to uninstall
        enum class OldDriverSet
        {
            KorgUsb,
            KorgBle,
            InMusic,
            EsiMidiPort
        };

        foundation::IAsyncAction RemoveOldDriverPackagesAsync(_In_ OldDriverSet const set);

        void LoadApiMode() noexcept;

        // The Overview page, in MainWindowOverview.cpp. Every check the dashboard shows runs in
        // the background when the window opens, and each page's own refresh feeds it too.
        void InitializeOverviewPage() noexcept;
        void RunStartupChecks() noexcept;
        winrt::fire_and_forget RefreshCrashSummaryAsync() noexcept;
        void UpdateOverview() noexcept;
        void UpdateNavigationBadges() noexcept;
        void NavigateToTag(_In_ winrt::hstring const& tag) noexcept;

        // each fills its part of m_overview; defined next to the page that owns the data
        void SummarizeServiceForOverview(_In_ ServiceSnapshot const& snapshot) noexcept;
        void SummarizeRegistryForOverview(_In_ ::miditroubleshooter::RegistryScan const& scan) noexcept;
        void SummarizeDevicesForOverview(
            _In_ std::vector<::miditroubleshooter::HardwareDeviceInfo> const& devices,
            _In_ bool korgUsbInstalled,
            _In_ bool korgBleInstalled,
            _In_ ::miditroubleshooter::FlaggedDriverPackages const& flaggedPackages) noexcept;
        void SummarizeApiModeForOverview(_In_ ::miditroubleshooter::ApiMode mode) noexcept;
        void SummarizeSystemSettingsForOverview(_In_ SystemSettingsPanel::Summary const& summary) noexcept;

        // the Registry page's summary card and group headers, in MainWindowRegistry.cpp
        void ApplyRegistrySummary(_In_ ::miditroubleshooter::RegistryScan const& scan) noexcept;

        // the Transports page's summary card, in MainWindowService.cpp
        void ApplyTransportsSummary(
            _In_ uint32_t total,
            _In_ uint32_t inWindows,
            _In_ uint32_t preview,
            _In_ uint32_t turnedOff,
            _In_ uint32_t problems,
            _In_ bool awaitingRestart,
            _In_ bool serviceRunning) noexcept;

        OverviewState m_overview{};

        // yes / cancel confirmation, used before anything that changes the machine
        foundation::IAsyncOperation<bool> ConfirmAsync(winrt::hstring const& title, winrt::hstring const& message);

        // Offers a restart rather than taking one. Nothing here reboots without an answer.
        foundation::IAsyncAction OfferRestartAsync(winrt::hstring const& message);

        // The cheapest step that the driver change actually needs, from nothing at all through to
        // a reboot. Only the reboot and the service restart are worth a dialog with an action.
        foundation::IAsyncAction OfferDriverChangeFollowUpAsync(
            ::miditroubleshooter::DriverChangeFollowUp const followUp);

        void ShowDriverFollowUp(
            controls::InfoBarSeverity const severity,
            std::wstring_view const titleKey,
            std::wstring_view const messageKey) noexcept;

        // Retires a "restart the MIDI service" banner once the service has actually restarted,
        // from wherever the customer did it.
        void OnMidiServiceRestarted() noexcept;

        // Asks first, listing the applications that would lose their connections, and reports the
        // outcome in the page's own status line.
        foundation::IAsyncAction OfferServiceRestartAsync(
            _In_ winrt::hstring const message,
            _In_ controls::TextBlock const statusText,
            _In_ controls::ProgressRing const progressRing);

        // False when the action needs administrator rights the app does not have. It has
        // already told the customer by the time it returns.
        bool RequireElevation() noexcept;

        // The Crash dumps page, in MainWindowCrashDumps.cpp. Another MIDI tool's crash arrives
        // either on this app's own command line or, when it was already open, from the copy the
        // crash handler started, as a WM_COPYDATA.
        void InitializeCrashDumpsPage() noexcept;
        void ApplyCrashStartupOptions() noexcept;
        void ShowCrashReport(_In_ ::miditroubleshooter::CommandLineOptions const& options) noexcept;
        bool RelaunchElevatedForServiceDump() noexcept;

        // "Capture MIDI state now": see MainWindowEmergencyCapture.cpp
        void InitializeStateCapture() noexcept;
        bool RelaunchElevatedForStateCapture() noexcept;
        winrt::fire_and_forget CaptureMidiStateAsync() noexcept;
        foundation::IAsyncAction ShowCaptureResultAsync(_In_ winrt::hstring const message);
        bool m_capturingState{ false };

        static LRESULT CALLBACK CrashHandoffSubclassProcedure(
            _In_ HWND window,
            _In_ UINT message,
            _In_ WPARAM wParam,
            _In_ LPARAM lParam,
            _In_ UINT_PTR subclassId,
            _In_ DWORD_PTR referenceData) noexcept;

        // the crash the page is showing, so an elevated copy can carry it on
        ::miditroubleshooter::CommandLineOptions m_crashReport{};

        winrt::fire_and_forget SaveTextAsync(winrt::hstring const& suggestedName, winrt::hstring const& text) noexcept;

        enum class DiagnosticReport
        {
            MidiDiag,
            MidiKsInfo
        };

        winrt::fire_and_forget RunDiagnosticReportAsync(_In_ DiagnosticReport const report) noexcept;

        // busy while either report is running
        void UpdateDiagnosticsCursor() noexcept;

        // Opens the report viewer on this report, or shows it in the viewer that's already open.
        void ShowReportViewer(_In_ ::miditroubleshooter::LoadedReport report) noexcept;

        // The Win32 save dialog rather than Windows.Storage.Pickers: the WinRT picker never
        // completes in an elevated process, and this tool normally runs elevated. Blocks until
        // the dialog is dismissed, and returns an empty string when the customer cancels.
        std::wstring ShowSaveFileDialog(
            std::wstring const& fileTypeLabel,
            std::wstring const& extension,
            std::wstring const& suggestedFileName) noexcept;

        void CopyToClipboard(winrt::hstring const& text) noexcept;

        void AppendCaptureLog(std::vector<std::wstring> const& lines) noexcept;

        // Idle: nothing is happening. Working: a step is in flight and nothing on the page may
        // be touched. Running: tracing is live and the customer is reproducing the problem.
        // Stop and Cancel are only offered in Running, because until the capture has actually
        // started they have nothing to act on and do nothing at all when clicked.
        enum class CaptureUiState
        {
            Idle,
            Working,
            Running
        };

        void SetCaptureUiState(CaptureUiState const state) noexcept;

        void ShowTimeTravelNoticeIfNeeded(::miditroubleshooter::CaptureStepResult const& result) noexcept;

        HWND WindowHandle() noexcept;

        midiapp::WindowChrome m_chrome{};
        midiapp::NavIcons m_navIcons{};

        // only one dialog can be open at a time, and a second ShowAsync throws
        controls::ContentDialog m_openDialog{ nullptr };

        collections::IObservableVector<miditroubleshooter::SessionItem> m_sessions{
            winrt::single_threaded_observable_vector<miditroubleshooter::SessionItem>() };

        // the transports in System32, and the ones installed anywhere else (the preview transports)
        collections::IObservableVector<miditroubleshooter::TransportItem> m_transports{
            winrt::single_threaded_observable_vector<miditroubleshooter::TransportItem>() };

        collections::IObservableVector<miditroubleshooter::TransportItem> m_previewTransports{
            winrt::single_threaded_observable_vector<miditroubleshooter::TransportItem>() };

        collections::IObservableVector<miditroubleshooter::RegistryEntryItem> m_drivers32Entries{
            winrt::single_threaded_observable_vector<miditroubleshooter::RegistryEntryItem>() };

        collections::IObservableVector<miditroubleshooter::RegistryEntryItem> m_drivers32WowEntries{
            winrt::single_threaded_observable_vector<miditroubleshooter::RegistryEntryItem>() };

        collections::IObservableVector<miditroubleshooter::RegistryEntryItem> m_serviceRootEntries{
            winrt::single_threaded_observable_vector<miditroubleshooter::RegistryEntryItem>() };

        collections::IObservableVector<miditroubleshooter::RegistryEntryItem> m_transportRegistryEntries{
            winrt::single_threaded_observable_vector<miditroubleshooter::RegistryEntryItem>() };

        collections::IObservableVector<miditroubleshooter::RegistryEntryItem> m_mmcssTaskEntries{
            winrt::single_threaded_observable_vector<miditroubleshooter::RegistryEntryItem>() };

        collections::IObservableVector<miditroubleshooter::DriverDeviceItem> m_driverDevices{
            winrt::single_threaded_observable_vector<miditroubleshooter::DriverDeviceItem>() };

        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_refreshTimer{ nullptr };

        ::miditroubleshooter::SystemInformation m_systemInformation{};

        // what the Drivers page banner is currently asking for, so it can be retired when done
        ::miditroubleshooter::DriverChangeFollowUp m_driverFollowUp{
            ::miditroubleshooter::DriverChangeFollowUp::None };

        // the repair the last scan proposed, so the button applies exactly what was shown
        ::miditroubleshooter::RegistryScan m_registryScan{};

        ::miditroubleshooter::ReproCapture m_capture{};
        std::vector<::miditroubleshooter::DriverPackageInfo> m_korgUsbPackages{};
        std::vector<::miditroubleshooter::DriverPackageInfo> m_korgBlePackages{};
        std::vector<::miditroubleshooter::DriverPackageInfo> m_inMusicPackages{};
        std::vector<::miditroubleshooter::DriverPackageInfo> m_esiPackages{};

        // Whether each transport switched from this page was loaded when the running service
        // started. The registry stops saying so the moment it changes, and the service only
        // reads it at startup. Keyed by transport id; cleared when the service process changes.
        std::unordered_map<std::wstring, bool> m_transportLoadedAtServiceStart{};
        uint32_t m_transportRecordProcessId{ 0 };
        uint64_t m_transportRecordStartTime{ 0 };

        // The service describes only the transports that are enabled, so a transport switched
        // off keeps the name and description it was last reported with.
        struct TransportDescription
        {
            winrt::hstring Name{};
            winrt::hstring Code{};
            winrt::hstring Description{};
            winrt::hstring Detail{};
        };

        std::unordered_map<std::wstring, TransportDescription> m_transportDescriptions{};

        winrt::hstring m_midiDiagOutput{};
        winrt::hstring m_midiKsInfoOutput{};

        // At most one, closed when this window closes.
        miditroubleshooter::ReportViewerWindow m_reportViewer{ nullptr };

        bool m_midiDiagRunning{ false };
        bool m_midiKsInfoRunning{ false };

        uint32_t m_currentPageIndex{ 0 };

        bool m_loaded{ false };
        bool m_closing{ false };
        bool m_elevated{ false };

        // a capture step is in flight, so another one cannot be started on top of it
        bool m_captureBusy{ false };

        // suppresses the Checked handler while the radio buttons are being set from the registry
        bool m_settingApiModeSelection{ false };

        // a tick is skipped rather than queued when the previous refresh is still running
        std::atomic<bool> m_refreshInFlight{ false };

        std::atomic<bool> m_busy{ false };
    };
}

namespace winrt::miditroubleshooter::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
