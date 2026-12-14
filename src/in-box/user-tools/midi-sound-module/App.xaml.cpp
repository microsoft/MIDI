// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "XamlErrors.h"
#include "MainWindow.xaml.h"

#include "AppSettings.h"

namespace winrt::midisoundmodule::implementation
{
    ::midisoundmodule::CommandLineOptions App::s_startupOptions{};
    std::vector<::midisoundmodule::SynthDefinition> App::s_startupSynths{};

    App::App()
    {
        // XAML objects must not call InitializeComponent during construction; winrt::make does it
        UnhandledException({ this, &App::OnUnhandledException });
    }

    _Use_decl_annotations_
    void App::OnUnhandledException(
        foundation::IInspectable const& sender,
        xaml::UnhandledExceptionEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);

        // Every synth other apps are playing through stays up whatever happens in a window.
        ::midiapp::HandleUnhandledXamlException(args, ::midiapp::XamlErrorPolicy::KeepRunning);
    }

    _Use_decl_annotations_
    void App::OnLaunched(xaml::LaunchActivatedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        try
        {
            s_startupOptions = ::midisoundmodule::CommandLineOptions::ParseProcessCommandLine();

            ::midisoundmodule::AppSettings::Current().Load();

            auto window = winrt::make_self<MainWindow>();

            // sized and positioned before the first paint, so it does not visibly jump
            window->RestoreWindowPlacement();

            m_window = window.as<xaml::Window>();
            m_window.Activate();

            if (s_startupOptions.StartMinimized || ::midisoundmodule::AppSettings::Current().StartMinimized())
            {
                window->MinimizeAtStartup();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the main window.")
    }
}
