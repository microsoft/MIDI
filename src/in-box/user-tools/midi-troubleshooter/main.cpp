// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "MidiAppStartup.h"
#include "CommandLineOptions.h"
#include "DocumentHandoff.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // This is the tool a crash opens, so it doesn't register itself.
    startup.RegisterCrashHandler = false;

    // One copy only. Two would run the same checks against the same machine at the same time.
    startup.SingleInstanceKey = L"Troubleshooter";

    // Another MIDI tool crashed while this one was already open. The open copy is told, so it can
    // show the crash rather than the customer seeing nothing happen.
    startup.HandOffToRunningCopy = []()
        {
            auto const options = ::miditroubleshooter::CommandLineOptions::ParseProcessCommandLine();

            if (options.HasCrashReport())
            {
                auto arguments = options.CrashArguments();
                arguments.insert(arguments.begin(), std::wstring{ ::miditroubleshooter::CrashReportHandoffMarker });

                ::midiapp::SendDocumentsToExistingInstance(L"Troubleshooter", arguments);
            }
        };

    return ::midiapp::RunXamlApp<::winrt::miditroubleshooter::implementation::App>(startup);
}
