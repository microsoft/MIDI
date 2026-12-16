// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "App.xaml.g.h"

namespace midiglass
{
    class SettingsWindowHost;
}

namespace settingskit::ui
{
    class CustomTab;
    class SettingsPage;
}

namespace winrt::midiglass::implementation
{
    struct App : AppT<App>
    {
        App();

        void OnLaunched(xaml::LaunchActivatedEventArgs const& args);

        // One process, however many windows. Two copies would each open their own connection to
        // the same instrument and neither would know what the other had sent, so a running layout
        // and a Panic have to mean the same thing across all of them.
        //
        // Not projected. Opening a layout that is already running brings its window forward
        // rather than starting a second copy of it.
        static void OpenRuntimeWindow(_In_ std::wstring const& filePath);

        // The editor is one window at a time. Editing the same layout in two windows is a
        // conflict nobody needs, and a second request focuses the first. A settings pane, when
        // named, is opened once the window is up.
        static void OpenEditorWindow(
            _In_ std::wstring const& filePath,
            _In_ std::wstring const& settingsPane = {});

        static void ActivateLibraryWindow();

        // The Appearance settings belong to the whole app, so a change made in one window
        // reaches the library and every editor. Their visuals built in code share one set of
        // theme brushes, which is only right while they're all in the same theme. Runtime
        // windows keep the theme they opened with, and build nothing from those brushes.
        static void ApplyAppearanceToAllWindows() noexcept;
        static void ApplyValueDisplayToAllWindows() noexcept;

        // Middle C changed: every editor names notes again.
        static void ApplyNoteNamesToAllWindows() noexcept;

        // The Settings window: one for the app. Opening it again brings it forward. anchor is the
        // window it's opened from, to center it over the first time.
        static void OpenSettingsWindow(_In_opt_ HWND anchor) noexcept;
        static void CloseSettingsWindow() noexcept;

        // Lets go of the Settings window after it closed. Ignored unless host is the one open.
        static void ReleaseSettingsWindow(_In_opt_ ::midiglass::SettingsWindowHost const* host) noexcept;

        // A setting changed outside the Settings window (the library's pin button, say): Settings
        // shows the new value.
        static void SettingChangedElsewhere(_In_ std::wstring const& id) noexcept;

        // A setting changed in the Settings window: every window that shows it follows.
        static void ApplySettingChangeEverywhere(_In_ std::wstring const& id) noexcept;

        // The Settings window's pin was clicked: Always on top follows it, the library follows,
        // and Settings shows the new value. Does nothing when the setting already matches.
        static void AlwaysOnTopFromPin(_In_ bool pinned) noexcept;

        // The keyboard shortcuts changed in Settings: every editor window takes them.
        static void ApplyShortcutOverrides(_In_ std::wstring const& json) noexcept;

        // A layout file was replaced by one from another PC. A window running it offers to load
        // the new copy rather than swapping the surface in the middle of a performance.
        static void NotifyLayoutUpdated(_In_ std::wstring const& filePath);

        // Closes the window running this layout and opens it again from the file.
        static void ReloadRuntimeWindow(_In_ std::wstring const& filePath);

        // The id a layout has for scripts and MCP clients while the app runs, so they never see
        // a file path. The same path always gets the same id until the app closes.
        static std::wstring LayoutIdFor(_In_ std::wstring const& filePath);

        // A runtime window has this layout open, so it's sending MIDI.
        static bool IsLayoutRunning(_In_ std::wstring const& filePath) noexcept;

        // The Settings window's MCP clients tab, or null for any other tab.
        static std::shared_ptr<settingskit::ui::CustomTab> MakeMcpSettingsTab(_Inout_ settingskit::ui::SettingsPage& page);

        // The app is closing: MCP clients are disconnected before any window goes.
        static void CloseMcp() noexcept;

    private:
        void OnUnhandledException(
            foundation::IInspectable const& sender,
            xaml::UnhandledExceptionEventArgs const& args);

        xaml::Window m_window{ nullptr };
    };
}
