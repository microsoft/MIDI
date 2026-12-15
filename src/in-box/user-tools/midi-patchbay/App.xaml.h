// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "App.xaml.g.h"
#include "CommandLineOptions.h"

namespace midipatchbay
{
    class SettingsWindowHost;
}

namespace settingskit::ui
{
    class CustomTab;
    class SettingsPage;
}

namespace winrt::midipatchbay::implementation
{
    struct App : AppT<App>
    {
        App();

        void OnLaunched(_In_ xaml::LaunchActivatedEventArgs const& args);

        static ::midipatchbay::CommandLineOptions const& StartupOptions() noexcept { return s_startupOptions; }

        // One editor per patch. Opening a patch that already has one brings that one forward.
        static void OpenEditorWindow(_In_ std::wstring const& patchKey);

        static void ActivateLibraryWindow();

        // The theme, the backdrop or always on top changed in the library.
        static void ApplyAppearanceToEditors();

        // The app is closing. Routing lives in the library, so an editor closing loses nothing.
        static void CloseAllEditors();

        // The Settings window: one for the app. Opening it again brings it forward. anchor is the
        // window it opens over, when there is one.
        static void OpenSettingsWindow(_In_opt_ HWND anchor) noexcept;
        static void CloseSettingsWindow() noexcept;

        // Lets go of the Settings window after it closed. Ignored unless host is the one open.
        static void ReleaseSettingsWindow(_In_opt_ ::midipatchbay::SettingsWindowHost const* host) noexcept;

        // A setting changed outside the Settings window (the library's pin button, say): Settings
        // shows the new value. Changes nothing else.
        static void SettingChangedElsewhere(_In_ std::wstring const& id) noexcept;

        // A setting changed in the Settings window: every window that shows it follows.
        static void ApplySettingChangeEverywhere(_In_ std::wstring const& id) noexcept;

        // A title bar's pin was clicked. It's the Always on top setting, so every window follows
        // and Settings shows the new value. Does nothing when the setting already matches.
        static void AlwaysOnTopFromPin(_In_ bool pinned) noexcept;

        // The keyboard shortcuts changed in Settings: every patch window takes them.
        static void ApplyShortcutOverrides(_In_ std::wstring const& json) noexcept;

        // The Settings window's MCP clients tab, or null for any other tab.
        static std::shared_ptr<settingskit::ui::CustomTab> MakeMcpSettingsTab(_Inout_ settingskit::ui::SettingsPage& page);

        // The app is closing: MCP clients are disconnected before any window goes.
        static void CloseMcp() noexcept;

    private:
        void OnUnhandledException(
            _In_ foundation::IInspectable const& sender,
            _In_ xaml::UnhandledExceptionEventArgs const& args);

        static ::midipatchbay::CommandLineOptions s_startupOptions;

        xaml::Window m_window{ nullptr };
    };
}
