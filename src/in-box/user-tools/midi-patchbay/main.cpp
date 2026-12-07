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
#include "CrashHandlerRegistration.h"

// The XAML compiler emits its own wWinMain; we supply this one so startup stays under our
// control. The apartment must stay STA: an MTA UI thread makes UI Automation fail with
// E_UNEXPECTED and then faults, which would leave the app inaccessible to screen readers.
// The MIDI SDK's session and connection calls block on the service, so they are never made
// from this thread - see RouteEngine and BackgroundWork.
int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // First, so a crash anywhere after this opens MIDI Troubleshooting and Repair.
    ::midiapp::RegisterCrashHandler();

    winrt::init_apartment(winrt::apartment_type::single_threaded);

    // The elevated copy the OSC firewall bar starts. It changes one rule and exits without a
    // window, so it has to stop here, before the single instance check hands it to the open one.
    if (::midiapp::firewall::IsAllowRequest(L"--allow-osc-through-firewall"))
    {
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
            MIDI_PATCHBAY_LOG_WARNING(L"Unable to allow Windows MIDI Patchbay through Windows Firewall.");
        }

        return static_cast<int>(result);
    }

    // One copy only. A second one would route the same saved patches a second time, and with
    // the window hidden in the notification area, launching again is the natural way to ask for
    // it back.
    if (!::midiapp::SingleInstance::AcquireOrActivateExisting(L"Patchbay"))
    {
        // The running copy has been brought forward. A patch this launch was asked to open is
        // handed to it rather than lost.
        auto const files = ::midipatchbay::CommandLineOptions::ParseProcessCommandLine().FilesToImport;

        if (!files.empty())
        {
            ::midiapp::SendDocumentsToExistingInstance(L"Patchbay", files);
        }

        return 0;
    }

    ::winrt::Microsoft::UI::Xaml::Application::Start([](auto&&)
        {
            ::winrt::make<::winrt::midipatchbay::implementation::App>();
        });

    // The window shut the routing engine down on a thread of its own. Waiting here, rather than
    // in the engine's static destructor, means that thread never runs while statics are torn down.
    ::midipatchbay::RouteEngine::Current().WaitForShutdown();

    ::midiapp::SingleInstance::Release();

    return 0;
}
