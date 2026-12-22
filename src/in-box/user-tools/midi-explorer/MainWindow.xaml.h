// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"

#include "AppSettings.h"
#include "ScratchPadParser.h"
#include "ExplorerLink.h"
#include "CiPage.h"
#include "MidiSysEx7Assembler.h"
#include "MidiCiProfileBuilderPane.h"
#include "CommandRegistry.h"

namespace docking
{
    class LayoutStore;
    namespace ui
    {
        class DockManager;
        struct HostAppearanceTarget;
    }
}

namespace winrt::midiexplorer::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        void OnRootLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnViewportSizeChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::SizeChangedEventArgs const& args);

        void OnEndpointSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnGroupSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnEndpointChoiceLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnModeChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnEditorTextChanged(foundation::IInspectable const& sender, controls::TextChangedEventArgs const& args);
        void OnEditorSelectionChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRunningStatusToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnAddNoteOn(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddNoteOff(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddControlChange(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddProgramChange(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddPitchBend(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddChannelPressure(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddAllNotesOff(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddIdentityRequest(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddEmptySysEx(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCiInsertClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCiUmpInsertClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void FillCiInsertChoices() noexcept;
        std::vector<uint8_t> ChosenCiInsertPayload(controls::ComboBox const& box) noexcept;

        void OnAddMidi2NoteOn(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddMidi2NoteOff(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddMidi2ControlChange(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddMidi1UmpNoteOn(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddMidi1UmpNoteOff(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddMidi1UmpControlChange(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddEndpointDiscovery(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddSysEx7Complete(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddSysEx7Start(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddSysEx7Continue(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAddSysEx7End(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnClearClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSendAllClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSendSelectionClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSettingsClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // MainWindowExplorer.cpp: the shared connection, the page switch and Replies
        void OnPageChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnRepliesClearClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRepliesHideTimingClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnShowRepliesToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // called before Activate so the window never appears at the wrong size first
        void RestoreWindowPlacement() noexcept;
        void ReleaseDocking() noexcept { m_dockManager.reset(); }

    private:
        void InitializeWindowChrome() noexcept;
        void InitializeCollections() noexcept;
        void InitializeControlsFromSettings() noexcept;
        void ApplyStartupOptions() noexcept;

        void StartEndpointWatcher() noexcept;
        void StopEndpointWatcher() noexcept;
        void RefreshEndpointList() noexcept;
        void RefreshGroupList() noexcept;

        winrt::hstring SelectedEndpointDeviceId() noexcept;
        uint8_t SelectedGroupNumber() noexcept;
        uint8_t SelectedChannelNumber() noexcept;

        ::midiexplorer::ScratchPadMode CurrentMode() noexcept;
        void ApplyModeToLayout() noexcept;

        void UpdateParseStatus() noexcept;
        void UpdateCommandStates() noexcept;
        void UpdateWindowTitle() noexcept;

        void AppendText(std::wstring const& text) noexcept;
        void AppendPacket(midi2::IMidiUniversalPacket const& packet) noexcept;
        // the SysEx7 builder takes the raw status nibble: 0 complete, 1 start, 2 continue, 3 end
        void AddSysEx7Packet(uint8_t status) noexcept;
        midi2::MidiGroup UmpGroup() noexcept;
        midi2::MidiChannel UmpChannel() noexcept;
        void SendText(winrt::hstring const& text, bool isSelection) noexcept;
        void ShowSendResult(winrt::hstring const& message, bool isError) noexcept;

        void ShowMessageAsync(winrt::hstring title, winrt::hstring message);

        // MainWindowExplorer.cpp
        void InitializeExplorer() noexcept;
        void ShutdownExplorer() noexcept;
        void OpenLinkForSelection() noexcept;
        void OnLinkReceived() noexcept;
        bool IsCiPage() noexcept;
        void ApplyPage() noexcept;
        void StartReplies() noexcept;
        void AddReplies(std::span<::midiexplorer::ReceivedUmp const> messages) noexcept;
        void AddReplyRow(winrt::hstring const& title, winrt::hstring const& detail, std::wstring const& bytes, std::vector<uint8_t> const& ciPayload, uint64_t timestamp) noexcept;
        void EditOnMessagesPage(std::wstring const& text, bool umpWords) noexcept;
        void OpenMonitorForSelection() noexcept;
        xaml::UIElement MakeSettingsExtras(xaml::UIElement const& middleC, xaml::UIElement const& midiCi) noexcept;

        // MainWindowDocking.cpp
        void StartDocking() noexcept;
        void FinishDocking() noexcept;
        void SaveLayout() noexcept;
        void SetExplorerTitle(_In_ winrt::hstring const& title);
        std::function<void()> AttachHostAppearance(_In_ docking::ui::HostAppearanceTarget const& target);
        void OpenProfileBuilder() noexcept;

        // MainWindowProfileBuilder.cpp
        std::vector<::midiapp::ci::builder::BuilderEndpoint> ProfileBuilderEndpoints() noexcept;
        xaml::UIElement ProfileBuilderContent();
        void RefreshProfileBuilder() noexcept;
        void FeedProfileBuilder(_In_ std::span<::midiexplorer::ReceivedUmp const> messages) noexcept;

        midiapp::WindowChrome m_chrome{};

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcherQueue{ nullptr };

        midi2::MidiSession m_session{ nullptr };

        midi2enum::MidiEndpointDeviceWatcher m_watcher{ nullptr };
        winrt::event_token m_watcherAddedToken{};
        winrt::event_token m_watcherRemovedToken{};
        winrt::event_token m_watcherUpdatedToken{};

        collections::IObservableVector<appshared::EndpointChoice> m_endpoints{ nullptr };
        collections::IObservableVector<appshared::NamedChoice> m_groups{ nullptr };
        std::vector<midi2enum::MidiEndpointDeviceInformation> m_endpointDevices{};

        ::midiexplorer::ParsedInput m_lastParse{};

        ::midiexplorer::ExplorerLink m_link{};
        std::unique_ptr<::midiexplorer::CiPage> m_ciPage{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_ciTimer{ nullptr };

        // Replies: only what arrives after a send, on the group in use
        int32_t m_linkGroup{ -1 };
        bool m_repliesActive{ false };
        uint64_t m_repliesSince{ 0 };
        ::midiapp::MidiSystemExclusive7Assembler m_repliesAssembler{};

        // Made the first time it's opened, and kept until the window closes, so its draft lasts.
        ::midiapp::ci::builder::BuilderPane m_builder{};
        bool m_builderLearning{ false };
        std::weak_ptr<midiapp::WindowChrome> m_floatingChrome{};
        commandkit::CommandRegistry m_commands{};
        std::shared_ptr<docking::LayoutStore> m_layoutStore{};
        std::shared_ptr<docking::ui::DockManager> m_dockManager{};
        bool m_closing{ false };

        bool m_initialized{ false };
        bool m_suppressSelectionHandling{ false };
        bool m_suppressModeHandling{ false };
        bool m_startupOptionsApplied{ false };
        winrt::hstring m_selectionText{};
    };
}

namespace winrt::midiexplorer::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
