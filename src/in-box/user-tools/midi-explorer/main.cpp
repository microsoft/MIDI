// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "MidiAppStartup.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    using App = ::winrt::midiexplorer::implementation::App;
    ::midiapp::XamlAppStartup startup{};
    startup.AfterExit = App::ReleaseWindow;
    return ::midiapp::RunXamlApp<App>(startup);
}
