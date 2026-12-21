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
#include "StringResources.h"
#include "ToolTextDefaults.h"
#include <AppResources.h>

using namespace winrt::Microsoft::UI::Xaml;

namespace winrt::midiexplorer::implementation
{
    ::midiexplorer::CommandLineOptions App::s_startupOptions{};
    winrt::com_ptr<MainWindow> App::s_window{};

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

        ::midiapp::HandleUnhandledXamlException(args, ::midiapp::XamlErrorPolicy::CrashWhenUnrecoverable);
    }

    _Use_decl_annotations_
    void App::OnLaunched(xaml::LaunchActivatedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        try
        {
            s_startupOptions = ::midiexplorer::CommandLineOptions::ParseProcessCommandLine();

            ::midiexplorer::AppSettings::Current().Load();
            commandkit::strings::UseAppResources();
            ::midiapp::UseToolTextDefaults();

            s_window = winrt::make_self<MainWindow>();

            // sized and positioned before the first paint, so it does not visibly jump
            s_window->RestoreWindowPlacement();
            s_window.as<xaml::Window>().Activate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the main window.")
    }

    void App::ReleaseWindow() noexcept
    {
        // The manager holds the borrowed window. The dispatcher can stop before ReleaseWhenIdle runs.
        if (auto const window = std::move(s_window))
        {
            window->ReleaseDocking();
        }
    }
}
