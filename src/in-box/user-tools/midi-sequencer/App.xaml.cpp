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
#include "ToolTextDefaults.h"
#include <AppResources.h>

namespace winrt::midisequencer::implementation
{
    ::midisequencer::CommandLineOptions App::s_startupOptions{};

    App::App()
    {
        // XAML objects must not call InitializeComponent during construction; winrt::make does it
        UnhandledException({ this, &App::OnUnhandledException });
    }

    App::~App() noexcept
    {
        try
        {
            if (m_window)
            {
                // Break the borrowed-window ownership cycle after dispatch ends.
                // The provider's guarded, logged XAML cleanup after shutdown is accepted here.
                // Shutdown already retired Chrome; manager release may still be pending.
                winrt::get_self<MainWindow>(m_window.as<winrt::midisequencer::MainWindow>())->ReleaseShellAtTeardown();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release the shell during application teardown.")
        m_window = nullptr;
    }

    _Use_decl_annotations_
    void App::OnUnhandledException(
        foundation::IInspectable const& sender,
        xaml::UnhandledExceptionEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);

        ::midiapp::HandleUnhandledXamlException(args, ::midiapp::XamlErrorPolicy::CrashWhenUnrecoverable);
    }

    _Use_decl_annotations_
    void App::OnLaunched(xaml::LaunchActivatedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        try
        {
            commandkit::strings::UseAppResources();

            // The same text sizes as MIDI Glass and MIDI Patchbay.
            ::midiapp::UseToolTextDefaults();

            s_startupOptions = ::midisequencer::CommandLineOptions::ParseProcessCommandLine();

            ::midisequencer::AppSettings::Current().Load();

            auto window = winrt::make_self<MainWindow>();

            // sized and positioned before the first paint, so it does not visibly jump
            window->RestoreWindowPlacement();

            m_window = window.as<xaml::Window>();
            m_window.Activate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the main window.")
    }
}
