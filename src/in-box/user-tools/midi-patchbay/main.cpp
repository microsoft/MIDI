// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "CommandLineOptions.h"
#include "DocumentHandoff.h"
#include "OscHub.h"
#include "RouteEngine.h"
#include "MidiAppStartup.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // The elevated copy the OSC firewall bar starts. It changes one rule and exits without a
    // window, so it has to stop here, before the single instance check hands it to the open one.
    startup.BeforeSingleInstance = []() -> std::optional<int>
        {
            if (!::midiapp::firewall::IsAllowRequest(L"--allow-osc-through-firewall"))
            {
                return std::nullopt;
            }

            HRESULT result{ E_UNEXPECTED };
            long networks{ 0 };

            try
            {
                ::midiapp::firewall::TryRunAllowRequest(::midipatchbay::OscHub::FirewallTarget(), result, networks);
            }
            catch (...)
            {
                result = E_UNEXPECTED;
            }

            if (FAILED(result))
            {
                MIDIAPP_LOG_WARNING(L"Unable to allow Windows MIDI Patchbay through Windows Firewall.");
            }

            return static_cast<int>(result);
        };

    // One copy only. A second one would route the same saved patches a second time, and with
    // the window hidden in the notification area, launching again is the natural way to ask for
    // it back.
    startup.SingleInstanceKey = L"Patchbay";

    // A patch this launch was asked to open is handed to the running copy rather than lost.
    startup.HandOffToRunningCopy = []()
        {
            auto const files = ::midipatchbay::CommandLineOptions::ParseProcessCommandLine().FilesToImport;

            if (!files.empty())
            {
                ::midiapp::SendDocumentsToExistingInstance(L"Patchbay", files);
            }
        };

    // The window shut the routing engine down on a thread of its own. Waiting here, rather than
    // in the engine's static destructor, means that thread never runs while statics are torn down.
    startup.AfterExit = []()
        {
            ::midipatchbay::RouteEngine::Current().WaitForShutdown();
        };

    return ::midiapp::RunXamlApp<::winrt::midipatchbay::implementation::App>(startup);
}
