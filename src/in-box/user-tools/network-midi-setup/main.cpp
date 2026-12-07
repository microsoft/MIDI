// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "ServiceFirewall.h"
#include "MidiAppStartup.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // The elevated copy the Firewall page starts. It changes one rule and exits without a window,
    // so it has to stop here, before the single instance check hands it to the open window.
    startup.BeforeSingleInstance = []() -> std::optional<int>
        {
            if (int exitCode{ 0 }; ::midinetworksetup::firewall::TryRunAllowRequest(exitCode))
            {
                return exitCode;
            }

            return std::nullopt;
        };

    // A second copy of a setup tool would show the customer two views of one machine-wide
    // configuration, which can disagree. This is also what makes a notification's Review button
    // raise the window they already have open instead of opening another.
    startup.SingleInstanceKey = L"NetworkSetup";

    return ::midiapp::RunXamlApp<::winrt::midinetworksetup::implementation::App>(startup);
}
