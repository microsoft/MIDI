// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"

#include "AppSettings.h"
#include "SysExBuffer.h"
#include "SysExFileFacts.h"
#include "MidiSysExIdList.h"

namespace winrt::midisysextool::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        void OnRootLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRootSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);

        void OnEndpointSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnGroupSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnEndpointChoiceLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnTaskModeChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnTransferSettingChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnAlwaysOnTopToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnBrowseSendFileClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnPrimaryClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSaveClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnClearClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSettingsClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnDumpContainerContentChanging(controls::ListViewBase const& sender, controls::ContainerContentChangingEventArgs const& args);

        // called before Activate so the window never appears at the wrong size first
        void RestoreWindowPlacement() noexcept;

    private:
        void InitializeWindowChrome() noexcept;
        void InitializeCollections() noexcept;
        void InitializeControlsFromSettings() noexcept;

        void StartEndpointWatcher() noexcept;
        void StopEndpointWatcher() noexcept;
        void RefreshEndpointList() noexcept;
        void RefreshGroupList() noexcept;

        winrt::hstring SelectedEndpointDeviceId() noexcept;
        uint8_t SelectedGroupNumber() noexcept;

        bool IsReceiveTask() noexcept;
        void ApplyTaskToLayout() noexcept;

        void UpdateCommandStates() noexcept;
        void UpdateWindowTitle() noexcept;
        void UpdateStatus() noexcept;

        // opens a connection on the selected endpoint, reusing the one already open when it
        // still points at the same device. The service calls run on the thread pool.
        winrt::Windows::Foundation::IAsyncOperation<bool> EnsureConnectionAsync();
        void CloseConnection() noexcept;

        winrt::fire_and_forget SendFileAsync();
        void CancelSend() noexcept;
        void ShowSendProgress(uint64_t bytesRead, uint64_t messagesSent) noexcept;
        void ResetSendProgressBar() noexcept;

        // MainWindowSendStatus.cpp: reads the chosen file to show what's in it, and keeps the
        // status in the middle of the send page up to date
        winrt::fire_and_forget CheckSendFileAsync();
        bool IsSendFileReady() const noexcept;
        void ShowFileFacts() noexcept;
        void UpdateSendStatus() noexcept;
        void EnsureSysExIdsLoaded() noexcept;

        winrt::fire_and_forget StartReceivingAsync();
        void StopReceiving() noexcept;
        void DrainPendingReceive() noexcept;

        void ResetDisplay() noexcept;
        void RefreshDisplay() noexcept;
        void AppendRows() noexcept;
        void ScheduleDisplayRefresh() noexcept;
        void UpdateRowBrushes() noexcept;

        winrt::fire_and_forget SaveReceivedAsync();
        void SetLibraryFolder(std::wstring const& folder) noexcept;

        void ShowMessageAsync(winrt::hstring title, winrt::hstring message);

        midiapp::WindowChrome m_chrome{};

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcherQueue{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_displayTimer{ nullptr };

        midi2::MidiSession m_session{ nullptr };
        midi2::MidiEndpointConnection m_connection{ nullptr };
        winrt::hstring m_connectedEndpointId{};

        // A disconnect handed to the thread pool. An open waits for it, so a device that takes
        // one client at a time is free again first.
        foundation::IAsyncAction m_pendingDisconnect{ nullptr };
        bool m_connecting{ false };
        bool m_closed{ false };

        // Filled on the receive callback threads and emptied by the display timer, so a dump
        // costs one trip to the UI thread per refresh rather than one per packet.
        struct PendingReceive
        {
            std::mutex Lock{};
            std::vector<uint8_t> Bytes{};
            std::vector<uint32_t> Words{};
            uint64_t DroppedBytes{ 0 };
            bool RefreshScheduled{ false };
        };

        std::shared_ptr<PendingReceive> m_pending{ std::make_shared<PendingReceive>() };

        midi2sysex::MidiSystemExclusiveReceiver m_receiver{ nullptr };
        winrt::event_token m_receiverToken{};
        winrt::event_token m_messageReceivedToken{};

        foundation::IAsyncOperationWithProgress<bool, midi2sysex::MidiSystemExclusiveSendProgress> m_sendOperation{ nullptr };

        midi2enum::MidiEndpointDeviceWatcher m_watcher{ nullptr };
        winrt::event_token m_watcherAddedToken{};
        winrt::event_token m_watcherRemovedToken{};
        winrt::event_token m_watcherUpdatedToken{};

        collections::IObservableVector<appshared::EndpointChoice> m_endpoints{ nullptr };
        collections::IObservableVector<appshared::NamedChoice> m_groups{ nullptr };
        std::vector<midi2enum::MidiEndpointDeviceInformation> m_endpointDevices{};

        collections::IObservableVector<midisysextool::SysExRow> m_rows{ nullptr };

        // F0 and F7, picked from the live theme rather than a resource lookup
        media::SolidColorBrush m_framingBrush{ nullptr };
        media::SolidColorBrush m_dataBrush{ nullptr };

        ::midisysextool::SysExBuffer m_buffer{};

        // how much of the buffer has already been turned into rows
        size_t m_renderedByteCount{ 0 };
        size_t m_renderedWordCount{ 0 };
        bool m_displayTruncated{ false };

        // tracks whether a SysEx is open, so out of sequence packets can be flagged
        bool m_rowInsideMessage{ false };

        uint64_t m_sendTotalBytes{ 0 };
        uint64_t m_sendBytesRead{ 0 };
        uint64_t m_sendPacketsSent{ 0 };

        // How the last send ended. It stays on screen until another file is chosen or another
        // send starts, so the result isn't lost the moment the transfer finishes.
        enum class SendResult : uint8_t
        {
            None = 0,
            Succeeded = 1,
            Canceled = 2,
            Failed = 3
        };

        SendResult m_sendResult{ SendResult::None };
        winrt::hstring m_sendResultDetail{};

        // false when a send failed before any data went out, so there's no progress to show
        bool m_sendBegan{ false };

        std::optional<::midisysextool::SysExFileFacts> m_sendFileFacts{};
        bool m_checkingFile{ false };
        bool m_fileReadFailed{ false };

        // a check still reading an older file throws its result away
        uint32_t m_fileCheckGeneration{ 0 };

        midiapp::MidiSysExIdList m_sysExIds{};
        bool m_sysExIdsLoaded{ false };
        bool m_isSending{ false };

        bool m_initialized{ false };
        bool m_suppressSelectionHandling{ false };
        bool m_suppressModeHandling{ false };
        bool m_startupOptionsApplied{ false };

        std::wstring m_sendFilePath{};

        // a dump can outrun the display, so rows are added on a timer rather than per event
        static constexpr int64_t DisplayRefreshMilliseconds = 100;

        // bounds the row list no matter how large the dump; the buffer still keeps every byte
        static constexpr size_t MaximumDisplayRows = 20000;
    };
}

namespace winrt::midisysextool::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
