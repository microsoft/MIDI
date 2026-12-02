// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "UsbTestPanel.g.h"

#include "UsbDeviceTest.h"

namespace winrt::miditroubleshooter::implementation
{
    struct UsbTestPanel : UsbTestPanelT<UsbTestPanel>
    {
        UsbTestPanel();

        // What the page needs from the window it's in.
        struct Host
        {
            bool Elevated{ false };

            std::function<foundation::IAsyncOperation<bool>(winrt::hstring const&, winrt::hstring const&)> Confirm{};

            // asks first, then restarts the service and reports in the page's own status line
            std::function<foundation::IAsyncAction(winrt::hstring const&, controls::TextBlock const&, controls::ProgressRing const&)> OfferServiceRestart{};

            // an installed driver is known to stop Windows when its device is unplugged
            std::function<bool()> KnownCrashDriverInstalled{};
        };

        void Initialize(_In_ Host host) noexcept;

        // the page has just been shown
        void OnShown() noexcept;

        // the window is closing: stops the test and the trace session
        void Shutdown() noexcept;

        void OnRefreshDevicesClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnStartClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnCancelClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        winrt::fire_and_forget OnRestartServiceClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // What one run of the test shares with its event handlers and its worker threads, any of
        // which can outlive the page.
        struct TestState
        {
            std::wstring EndpointId{};
            std::wstring EndpointName{};

            std::atomic<bool> Cancel{ false };
            std::atomic<uint32_t> Messages{ 0 };
            std::atomic<bool> Removed{ false };
            std::atomic<bool> Readded{ false };
            std::atomic<bool> ConnectionSawDisconnect{ false };

            std::mutex Lock{};
            std::wstring ReaddedId{};

            midi2enum::MidiEndpointDeviceWatcher Watcher{ nullptr };
            midi2::MidiSession Session{ nullptr };
        };

    private:
        struct Device
        {
            std::wstring Id{};
            std::wstring Name{};
        };

        struct Step
        {
            winrt::hstring Text{};
            int32_t Severity{ 4 };
            winrt::hstring PillText{};
        };

        winrt::fire_and_forget RefreshDevicesAsync() noexcept;
        winrt::fire_and_forget RunTestAsync() noexcept;

        // waits on a background thread until the condition is true, the test is stopped or the
        // time runs out, then comes back to the UI thread
        foundation::IAsyncOperation<bool> WaitForAsync(
            _In_ std::shared_ptr<TestState> state,
            _In_ std::function<bool()> condition,
            _In_ std::chrono::seconds const limit);

        foundation::IAsyncAction CleanUpAsync(_In_ std::shared_ptr<TestState> state);

        void SetRunning(_In_ bool running) noexcept;
        void ShowInstruction(_In_ winrt::hstring const& text, _In_ bool busy) noexcept;
        void AddStep(_In_ std::wstring_view const textKey, _In_ int32_t const severity) noexcept;
        void AddStepText(_In_ winrt::hstring const& text, _In_ int32_t const severity) noexcept;
        void RenderSteps() noexcept;
        void ShowVerdict(_In_ controls::InfoBarSeverity const severity, _In_ std::wstring_view const titleKey, _In_ winrt::hstring const& message, _In_ bool offerRestart) noexcept;

        Host m_host{};
        std::vector<Device> m_devices{};
        std::vector<Step> m_steps{};

        std::shared_ptr<TestState> m_state{};
        std::unique_ptr<::miditroubleshooter::usbtest::ServiceEventWatcher> m_events{};

        bool m_initialized{ false };
        bool m_running{ false };
        bool m_closing{ false };
        bool m_devicesLoaded{ false };
    };
}

namespace winrt::miditroubleshooter::factory_implementation
{
    struct UsbTestPanel : UsbTestPanelT<UsbTestPanel, implementation::UsbTestPanel>
    {
    };
}
