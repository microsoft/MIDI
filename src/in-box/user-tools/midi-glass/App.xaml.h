// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "App.xaml.g.h"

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

        // A layout file was replaced by one from another PC. A window running it offers to load
        // the new copy rather than swapping the surface in the middle of a performance.
        static void NotifyLayoutUpdated(_In_ std::wstring const& filePath);

        // Closes the window running this layout and opens it again from the file.
        static void ReloadRuntimeWindow(_In_ std::wstring const& filePath);

    private:
        void OnUnhandledException(
            foundation::IInspectable const& sender,
            xaml::UnhandledExceptionEventArgs const& args);

        xaml::Window m_window{ nullptr };
    };
}
