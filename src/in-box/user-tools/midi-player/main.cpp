// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "InstanceHandoff.h"
#include "MidiAppStartup.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // One player per customer. A queue only means anything if there is one of them, and two
    // copies would both be sending to the same output.
    startup.SingleInstanceKey = ::midiplayer::InstanceKey;

    // Whatever this launch was asked to open is handed to the running copy rather than lost.
    startup.HandOffToRunningCopy = []()
        {
            ::midiplayer::SendFilesToExistingInstance(
                ::midiplayer::CommandLineOptions::ParseProcessCommandLine().Files);
        };

    return ::midiapp::RunXamlApp<::winrt::midiplayer::implementation::App>(startup);
}
