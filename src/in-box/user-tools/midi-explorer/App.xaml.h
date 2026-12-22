// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "App.xaml.g.h"
#include "CommandLineOptions.h"

namespace winrt::midiexplorer::implementation
{
    struct MainWindow;

    struct App : AppT<App>
    {
        App();

        void OnLaunched(xaml::LaunchActivatedEventArgs const& args);

        static ::midiexplorer::CommandLineOptions const& StartupOptions() noexcept { return s_startupOptions; }
        static void ReleaseWindow() noexcept;

    private:
        void OnUnhandledException(
            foundation::IInspectable const& sender,
            xaml::UnhandledExceptionEventArgs const& args);

        static ::midiexplorer::CommandLineOptions s_startupOptions;

        static winrt::com_ptr<MainWindow> s_window;
    };
}
