// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The USB device test. It opens a USB MIDI device for input, checks that MIDI arrives, then
// asks the customer to unplug the device or turn it off while it's still open, and watches
// what happens:
//
// - Windows reports the device removed
// - closing the connection finishes, rather than hanging inside the driver
// - the MIDI service still answers
// - the MIDI service didn't log that it gave up on a driver call (needs administrator rights)
// - the device comes back when it's plugged in again, and MIDI arrives again
//
// Every call that goes near the driver runs on a worker thread with a time limit, because a
// driver with this problem can block that call forever.

#include "pch.h"
#include "UsbTestPanel.xaml.h"
#if __has_include("UsbTestPanel.g.cpp")
#include "UsbTestPanel.g.cpp"
#endif

#include "BackgroundWork.h"
#include "ServiceControl.h"
#include "StringResources.h"

#include <winrt/Windows.Devices.Midi2.Diagnostics.h>

namespace native = ::miditroubleshooter;
namespace usbtest = ::miditroubleshooter::usbtest;
namespace res = ::miditroubleshooter::resources;

namespace winrt::miditroubleshooter::implementation
{
    namespace
    {
        // StatusPill severities
        constexpr int32_t StepPassed = 0;
        constexpr int32_t StepCheck = 1;
        constexpr int32_t StepFailed = 2;
        constexpr int32_t StepInfo = 3;
        constexpr int32_t StepSkipped = 4;

        constexpr auto DataWait{ std::chrono::seconds{ 60 } };
        constexpr auto UnplugWait{ std::chrono::seconds{ 90 } };
        constexpr auto ReplugWait{ std::chrono::seconds{ 90 } };

        // The service waits 10 seconds for a worker before it gives up on it, so closing gets
        // a little longer than that.
        constexpr auto CloseLimit{ std::chrono::milliseconds{ 15'000 } };
        constexpr auto PingLimit{ std::chrono::milliseconds{ 15'000 } };

        bool EqualsNoCase(_In_ std::wstring_view const left, _In_ std::wstring_view const right) noexcept
        {
            return left.size() == right.size() &&
                ::CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
        }

        // The kernel streaming transports: USB MIDI devices, on the in-box drivers or a vendor's.
        bool IsUsbTransport(_In_ winrt::hstring const& transportCode) noexcept
        {
            return EqualsNoCase(transportCode, L"KS") || EqualsNoCase(transportCode, L"KSA");
        }

        // Blocking. Opens the endpoint for input and counts what arrives.
        bool OpenConnection(
            _In_ std::shared_ptr<UsbTestPanel::TestState> const& state,
            _In_ std::wstring const& endpointId,
            _In_ winrt::hstring const& sessionName) noexcept
        {
            try
            {
                auto session = midi2::MidiSession::Create(sessionName);

                if (session == nullptr)
                {
                    return false;
                }

                auto connection = session.CreateEndpointConnection(endpointId);

                if (connection == nullptr)
                {
                    session.Close();
                    return false;
                }

                std::weak_ptr<UsbTestPanel::TestState> weak{ state };

                // handlers only count: they run on the service's callback threads
                connection.MessageReceived([weak](auto&&, auto&&)
                    {
                        if (auto strong = weak.lock())
                        {
                            strong->Messages++;
                        }
                    });

                connection.EndpointDeviceDisconnected([weak](auto&&, auto&&)
                    {
                        if (auto strong = weak.lock())
                        {
                            strong->ConnectionSawDisconnect = true;
                        }
                    });

                if (!connection.Open())
                {
                    session.Close();
                    return false;
                }

                std::scoped_lock lock{ state->Lock };
                state->Session = session;

                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        // Blocking. False when closing hung in the driver.
        bool CloseConnection(_In_ std::shared_ptr<UsbTestPanel::TestState> const& state) noexcept
        {
            midi2::MidiSession session{ nullptr };

            {
                std::scoped_lock lock{ state->Lock };
                session = std::exchange(state->Session, nullptr);
            }

            if (session == nullptr)
            {
                return true;
            }

            return usbtest::RunWithTimeLimit([session]()
                {
                    session.Close();
                }, CloseLimit);
        }

        // Blocking. Watches for the device leaving, and for it coming back once it has left.
        void StartWatcher(_In_ std::shared_ptr<UsbTestPanel::TestState> const& state) noexcept
        {
            try
            {
                auto watcher = midi2enum::MidiEndpointDeviceWatcher::Create();

                std::weak_ptr<UsbTestPanel::TestState> weak{ state };

                watcher.Removed([weak](auto&&, midi2enum::MidiEndpointDeviceInformationRemovedEventArgs const& args)
                    {
                        try
                        {
                            auto strong = weak.lock();
                            auto const device = args.RemovedDevice();

                            if (strong != nullptr && device != nullptr && EqualsNoCase(device.EndpointDeviceId(), strong->EndpointId))
                            {
                                strong->Removed = true;
                            }
                        }
                        catch (...)
                        {
                        }
                    });

                // The same port usually brings back the same id. Another port can give the
                // device another one, so its name counts too.
                watcher.Added([weak](auto&&, midi2enum::MidiEndpointDeviceInformationAddedEventArgs const& args)
                    {
                        try
                        {
                            auto strong = weak.lock();
                            auto const device = args.AddedDevice();

                            if (strong == nullptr || device == nullptr || !strong->Removed)
                            {
                                return;
                            }

                            if (EqualsNoCase(device.EndpointDeviceId(), strong->EndpointId) ||
                                EqualsNoCase(device.Name(), strong->EndpointName))
                            {
                                std::scoped_lock lock{ strong->Lock };
                                strong->ReaddedId = device.EndpointDeviceId();
                                strong->Readded = true;
                            }
                        }
                        catch (...)
                        {
                        }
                    });

                watcher.Start();

                std::scoped_lock lock{ state->Lock };
                state->Watcher = watcher;
            }
            catch (...)
            {
            }
        }

        void StopWatcher(_In_ std::shared_ptr<UsbTestPanel::TestState> const& state) noexcept
        {
            try
            {
                midi2enum::MidiEndpointDeviceWatcher watcher{ nullptr };

                {
                    std::scoped_lock lock{ state->Lock };
                    watcher = std::exchange(state->Watcher, nullptr);
                }

                if (watcher != nullptr)
                {
                    watcher.Stop();
                }
            }
            catch (...)
            {
            }
        }

        winrt::hstring StepPillText(_In_ int32_t const severity) noexcept
        {
            switch (severity)
            {
            case StepPassed:  return res::GetString(L"UsbTestPillPassed");
            case StepCheck:   return res::GetString(L"UsbTestPillCheck");
            case StepFailed:  return res::GetString(L"UsbTestPillFailed");
            case StepInfo:    return res::GetString(L"UsbTestPillInfo");
            default:          return res::GetString(L"UsbTestPillSkipped");
            }
        }
    }

    UsbTestPanel::UsbTestPanel()
    {
        InitializeComponent();
    }

    _Use_decl_annotations_
    void UsbTestPanel::Initialize(Host host) noexcept
    {
        try
        {
            m_host = std::move(host);

            midiapp::MakeLiveStatusRegion(InstructionText());
            midiapp::MakeLiveStatusRegion(DeviceStatusText());

            m_initialized = true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the USB device test page.")
    }

    void UsbTestPanel::OnShown() noexcept
    {
        if (m_initialized && !m_devicesLoaded && !m_running)
        {
            RefreshDevicesAsync();
        }
    }

    void UsbTestPanel::Shutdown() noexcept
    {
        m_closing = true;
        m_initialized = false;

        try
        {
            if (m_state)
            {
                m_state->Cancel = true;
            }

            // a trace session left running would keep going until Windows restarts
            if (m_events)
            {
                m_events->Close();
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void UsbTestPanel::OnRefreshDevicesClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (!m_running)
        {
            RefreshDevicesAsync();
        }
    }

    _Use_decl_annotations_
    void UsbTestPanel::OnStartClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (!m_running)
        {
            RunTestAsync();
        }
    }

    _Use_decl_annotations_
    void UsbTestPanel::OnCancelClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (m_state)
        {
            m_state->Cancel = true;
            CancelButton().IsEnabled(false);
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget UsbTestPanel::OnRestartServiceClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        try
        {
            if (m_host.OfferServiceRestart)
            {
                co_await m_host.OfferServiceRestart(res::GetString(L"UsbTestRestartServiceMessage"), ServiceStatusText(), BusyRing());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to restart the MIDI service after the USB device test.")
    }

    winrt::fire_and_forget UsbTestPanel::RefreshDevicesAsync() noexcept
    {
        auto lifetime = get_strong();

        try
        {
            RefreshDevicesButton().IsEnabled(false);
            DeviceStatusText().Text(res::GetString(L"UsbTestFindingDevices"));

            std::vector<Device> devices{};

            co_await native::RunOnBackgroundAsync([&devices]()
                {
                    try
                    {
                        auto const endpoints = midi2enum::MidiEndpointDeviceInformation::FindAll(
                            midi2enum::MidiEndpointDeviceInformationSortOrder::Name,
                            midi2enum::MidiEndpointDeviceInformationFilters::AllStandardEndpoints);

                        for (auto const& endpoint : endpoints)
                        {
                            if (IsUsbTransport(endpoint.GetTransportSuppliedInfo().TransportCode()))
                            {
                                devices.push_back({ std::wstring{ endpoint.EndpointDeviceId() }, std::wstring{ endpoint.Name() } });
                            }
                        }
                    }
                    catch (...)
                    {
                    }
                });

            if (m_closing)
            {
                co_return;
            }

            m_devices = std::move(devices);
            m_devicesLoaded = true;

            auto const previous = DeviceCombo().SelectedIndex();

            DeviceCombo().Items().Clear();

            for (auto const& device : m_devices)
            {
                ::midiapp::AppendEndpointChoice(DeviceCombo().Items(), winrt::hstring{ device.Name }, winrt::hstring{ device.Id });
            }

            if (!m_devices.empty())
            {
                DeviceCombo().SelectedIndex(previous >= 0 && previous < static_cast<int32_t>(m_devices.size()) ? previous : 0);
            }

            DeviceStatusText().Text(m_devices.empty() ?
                res::GetString(L"UsbTestNoDevices") :
                res::FormatString(L"UsbTestDeviceCountFormat", static_cast<uint32_t>(m_devices.size())));

            StartButton().IsEnabled(!m_devices.empty());
            RefreshDevicesButton().IsEnabled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the USB MIDI devices.")
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<bool> UsbTestPanel::WaitForAsync(
        std::shared_ptr<TestState> state,
        std::function<bool()> condition,
        std::chrono::seconds const limit)
    {
        auto lifetime = get_strong();

        bool met{ false };

        co_await native::RunOnBackgroundAsync([&met, &state, &condition, limit]()
            {
                auto const deadline = std::chrono::steady_clock::now() + limit;

                while (!(met = condition()) && !state->Cancel.load() && std::chrono::steady_clock::now() < deadline)
                {
                    ::Sleep(100);
                }
            });

        co_return met;
    }

    _Use_decl_annotations_
    foundation::IAsyncAction UsbTestPanel::CleanUpAsync(std::shared_ptr<TestState> state)
    {
        auto lifetime = get_strong();

        auto* const events = m_events.get();

        co_await native::RunOnBackgroundAsync([&state, events]()
            {
                StopWatcher(state);
                CloseConnection(state);

                if (events != nullptr)
                {
                    events->Stop();
                }
            });
    }

    winrt::fire_and_forget UsbTestPanel::RunTestAsync() noexcept
    {
        auto lifetime = get_strong();

        try
        {
            auto const index = DeviceCombo().SelectedIndex();

            if (index < 0 || index >= static_cast<int32_t>(m_devices.size()))
            {
                co_return;
            }

            auto const device = m_devices[static_cast<size_t>(index)];

            std::wstring message{ res::FormatString(L"UsbTestConfirmFormat", device.Name) };

            if (m_host.KnownCrashDriverInstalled && m_host.KnownCrashDriverInstalled())
            {
                message += L"\r\n\r\n";
                message += res::GetString(L"UsbTestConfirmKnownCrash");
            }

            if (!m_host.Confirm || !co_await m_host.Confirm(res::GetString(L"UsbTestConfirmTitle"), winrt::hstring{ message }) || m_closing)
            {
                co_return;
            }

            auto state = std::make_shared<TestState>();
            state->EndpointId = device.Id;
            state->EndpointName = device.Name;

            m_state = state;
            m_steps.clear();
            RenderSteps();
            VerdictBar().IsOpen(false);
            RestartServiceButton().Visibility(xaml::Visibility::Collapsed);
            ServiceStatusText().Text({});
            ResultsSection().Visibility(xaml::Visibility::Visible);
            SetRunning(true);

            auto const clearRunning = wil::scope_exit([this]() noexcept
                {
                    try
                    {
                        if (!m_closing)
                        {
                            SetRunning(false);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            ShowInstruction(res::GetString(L"UsbTestOpening"), true);

            // ------------------------------------------------------------------ open

            m_events = std::make_unique<usbtest::ServiceEventWatcher>();

            auto const elevated = m_host.Elevated;
            auto* const events = m_events.get();
            auto const sessionName = res::GetString(L"UsbTestSessionName");

            bool eventsStarted{ false };
            bool opened{ false };
            uint32_t serviceProcessId{ 0 };
            uint32_t threadsBefore{ 0 };

            co_await native::RunOnBackgroundAsync([&]()
                {
                    eventsStarted = elevated && events->Start();

                    serviceProcessId = native::QueryMidiServiceStatus().ProcessId;
                    threadsBefore = usbtest::ProcessThreadCount(serviceProcessId);

                    StartWatcher(state);
                    opened = OpenConnection(state, device.Id, sessionName);
                });

            if (m_closing)
            {
                co_return;
            }

            AddStep(L"UsbTestStepOpen", opened ? StepPassed : StepFailed);

            if (!opened)
            {
                co_await CleanUpAsync(state);
                ShowInstruction({}, false);
                ShowVerdict(controls::InfoBarSeverity::Error, L"UsbTestVerdictOpenFailedTitle", res::GetString(L"UsbTestVerdictOpenFailedMessage"), false);
                co_return;
            }

            // --------------------------------------------------------------- MIDI in

            ShowInstruction(res::GetString(L"UsbTestPlayNotes"), true);

            auto const gotData = co_await WaitForAsync(state, [state]() { return state->Messages.load() > 0; }, DataWait);

            if (m_closing)
            {
                co_return;
            }

            if (state->Cancel)
            {
                co_await CleanUpAsync(state);
                ShowInstruction(res::GetString(L"UsbTestStopped"), false);
                co_return;
            }

            AddStep(gotData ? L"UsbTestStepDataPassed" : L"UsbTestStepDataNone", gotData ? StepPassed : StepCheck);

            // ---------------------------------------------------------------- unplug

            ShowInstruction(res::GetString(L"UsbTestUnplugNow"), true);

            auto const removed = co_await WaitForAsync(state, [state]() { return state->Removed.load(); }, UnplugWait);

            if (m_closing)
            {
                co_return;
            }

            if (state->Cancel)
            {
                co_await CleanUpAsync(state);
                ShowInstruction(res::GetString(L"UsbTestStopped"), false);
                co_return;
            }

            AddStep(removed ? L"UsbTestStepRemovedPassed" : L"UsbTestStepRemovedFailed", removed ? StepPassed : StepCheck);

            // ------------------------------------------- close, and ask the service

            ShowInstruction(res::GetString(L"UsbTestClosing"), true);

            bool closedInTime{ false };
            auto const answered = std::make_shared<std::atomic<bool>>(false);
            bool pingFinished{ false };
            uint32_t threadsAfter{ 0 };

            co_await native::RunOnBackgroundAsync([&]()
                {
                    closedInTime = CloseConnection(state);

                    pingFinished = usbtest::RunWithTimeLimit([answered]()
                        {
                            auto const response = midi2::Diagnostics::MidiDiagnostics::PingService(3, 2000);
                            *answered = response != nullptr && response.Success();
                        }, PingLimit);

                    // the service's own wait for a stuck worker is over by now
                    threadsAfter = usbtest::ProcessThreadCount(serviceProcessId);
                });

            if (m_closing)
            {
                co_return;
            }

            AddStep(closedInTime ? L"UsbTestStepClosedPassed" : L"UsbTestStepClosedFailed", closedInTime ? StepPassed : StepFailed);

            auto const serviceAnswered = pingFinished && answered->load();

            AddStep(serviceAnswered ? L"UsbTestStepServicePassed" : L"UsbTestStepServiceFailed", serviceAnswered ? StepPassed : StepFailed);

            // ---------------------------------------------------------------- replug

            bool readded{ false };
            bool dataAgain{ false };
            bool reopened{ false };

            if (removed && closedInTime)
            {
                ShowInstruction(res::GetString(L"UsbTestPlugBackIn"), true);

                readded = co_await WaitForAsync(state, [state]() { return state->Readded.load(); }, ReplugWait);

                if (m_closing)
                {
                    co_return;
                }

                if (state->Cancel)
                {
                    co_await CleanUpAsync(state);
                    ShowInstruction(res::GetString(L"UsbTestStopped"), false);
                    co_return;
                }

                AddStep(readded ? L"UsbTestStepBackPassed" : L"UsbTestStepBackFailed", readded ? StepPassed : StepCheck);

                if (readded)
                {
                    std::wstring readdedId{};

                    {
                        std::scoped_lock lock{ state->Lock };
                        readdedId = state->ReaddedId;
                    }

                    state->Messages = 0;

                    // the device needs a moment after it arrives before it can be opened
                    co_await native::RunOnBackgroundAsync([&]()
                        {
                            ::Sleep(1500);
                            reopened = OpenConnection(state, readdedId, sessionName);
                        });

                    if (m_closing)
                    {
                        co_return;
                    }

                    if (reopened)
                    {
                        ShowInstruction(res::GetString(L"UsbTestPlayNotesAgain"), true);

                        dataAgain = co_await WaitForAsync(state, [state]() { return state->Messages.load() > 0; }, DataWait);

                        if (m_closing)
                        {
                            co_return;
                        }
                    }

                    AddStep(dataAgain ? L"UsbTestStepDataAgainPassed" : L"UsbTestStepDataAgainFailed", dataAgain ? StepPassed : StepCheck);
                }
            }
            else
            {
                AddStep(L"UsbTestStepBackSkipped", StepSkipped);
            }

            ShowInstruction(res::GetString(L"UsbTestFinishing"), true);

            co_await CleanUpAsync(state);

            if (m_closing)
            {
                co_return;
            }

            ShowInstruction({}, false);

            // ------------------------------------------------- what the service logged

            auto const abandoned = eventsStarted ? m_events->AbandonedWorkerCount() : 0;

            if (!eventsStarted)
            {
                AddStep(L"UsbTestStepLogNotChecked", StepSkipped);
            }
            else if (abandoned > 0)
            {
                AddStepText(res::FormatString(L"UsbTestStepLogAbandonedFormat", abandoned), StepFailed);
            }
            else
            {
                AddStepText(res::FormatString(L"UsbTestStepLogErrorsFormat", m_events->ErrorCount()),
                    m_events->ErrorCount() > 0 ? StepInfo : StepPassed);
            }

            if (threadsBefore > 0 && threadsAfter > 0)
            {
                AddStepText(res::FormatString(L"UsbTestStepThreadsFormat", threadsBefore, threadsAfter), StepInfo);
            }

            // ---------------------------------------------------------------- verdict

            if (!closedInTime || !serviceAnswered || abandoned > 0)
            {
                ShowVerdict(controls::InfoBarSeverity::Error, L"UsbTestVerdictStuckTitle", res::GetString(L"UsbTestVerdictStuckMessage"), true);
            }
            else if (!removed)
            {
                ShowVerdict(controls::InfoBarSeverity::Warning, L"UsbTestVerdictNotRemovedTitle", res::GetString(L"UsbTestVerdictNotRemovedMessage"), false);
            }
            else if (!readded)
            {
                ShowVerdict(controls::InfoBarSeverity::Warning, L"UsbTestVerdictNotBackTitle", res::GetString(L"UsbTestVerdictNotBackMessage"), false);
            }
            else if (!dataAgain)
            {
                ShowVerdict(controls::InfoBarSeverity::Warning, L"UsbTestVerdictNoDataAgainTitle", res::GetString(L"UsbTestVerdictNoDataAgainMessage"), false);
            }
            else
            {
                ShowVerdict(controls::InfoBarSeverity::Success, L"UsbTestVerdictPassedTitle", res::GetString(L"UsbTestVerdictPassedMessage"), false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run the USB device test.")
    }

    _Use_decl_annotations_
    void UsbTestPanel::SetRunning(bool const running) noexcept
    {
        try
        {
            m_running = running;

            StartButton().IsEnabled(!running && !m_devices.empty());
            CancelButton().IsEnabled(running);
            DeviceCombo().IsEnabled(!running);
            RefreshDevicesButton().IsEnabled(!running);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the USB device test buttons.")
    }

    _Use_decl_annotations_
    void UsbTestPanel::ShowInstruction(winrt::hstring const& text, bool const busy) noexcept
    {
        try
        {
            InstructionText().Text(text);
            BusyRing().IsActive(busy);
            InstructionCard().Visibility(text.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the USB device test instruction.")
    }

    _Use_decl_annotations_
    void UsbTestPanel::AddStep(std::wstring_view const textKey, int32_t const severity) noexcept
    {
        AddStepText(res::GetString(textKey), severity);
    }

    _Use_decl_annotations_
    void UsbTestPanel::AddStepText(winrt::hstring const& text, int32_t const severity) noexcept
    {
        try
        {
            m_steps.push_back({ text, severity, StepPillText(severity) });
            RenderSteps();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a USB device test step.")
    }

    void UsbTestPanel::RenderSteps() noexcept
    {
        try
        {
            auto const list = StepsList();
            list.Children().Clear();

            auto const cardStyle = xaml::Application::Current().Resources().Lookup(winrt::box_value(L"CardStyle")).as<xaml::Style>();
            auto const textStyle = xaml::Application::Current().Resources().Lookup(winrt::box_value(L"RowTitleStyle")).as<xaml::Style>();

            for (auto const& step : m_steps)
            {
                controls::Grid grid{};
                grid.ColumnSpacing(16);

                controls::ColumnDefinition textColumn{};
                textColumn.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                controls::ColumnDefinition pillColumn{};
                pillColumn.Width(xaml::GridLengthHelper::Auto());

                grid.ColumnDefinitions().Append(textColumn);
                grid.ColumnDefinitions().Append(pillColumn);

                controls::TextBlock text{};
                text.Style(textStyle);
                text.TextWrapping(xaml::TextWrapping::Wrap);
                text.VerticalAlignment(xaml::VerticalAlignment::Center);
                text.Text(step.Text);

                miditroubleshooter::StatusPill pill{};
                pill.Severity(step.Severity);
                pill.Text(step.PillText);
                pill.VerticalAlignment(xaml::VerticalAlignment::Center);
                controls::Grid::SetColumn(pill, 1);

                xaml::Automation::AutomationProperties::SetName(grid,
                    res::FormatString(L"UsbTestStepAccessibleFormat", step.PillText, step.Text));

                grid.Children().Append(text);
                grid.Children().Append(pill);

                controls::Border card{};
                card.Style(cardStyle);
                card.Child(grid);

                list.Children().Append(card);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the USB device test steps.")
    }

    _Use_decl_annotations_
    void UsbTestPanel::ShowVerdict(
        controls::InfoBarSeverity const severity,
        std::wstring_view const titleKey,
        winrt::hstring const& message,
        bool const offerRestart) noexcept
    {
        try
        {
            VerdictBar().Severity(severity);
            VerdictBar().Title(res::GetString(titleKey));
            VerdictBar().Message(message);
            VerdictBar().IsOpen(true);

            RestartServiceButton().Visibility(offerRestart ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the USB device test result.")
    }
}
