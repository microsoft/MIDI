// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "CrashHandlerRegistration.h"
#include "SingleInstance.h"

// How every WinUI tool starts. A tool's wWinMain is one call:
//
//   return ::midiapp::RunXamlApp<::winrt::midiclock::implementation::App>({});
//
// with whatever the tool needs filled in. The XAML compiler emits its own wWinMain; tools supply
// this one so startup stays under their control. The apartment is always STA: an MTA UI thread
// makes UI Automation fail with E_UNEXPECTED and then faults, which would leave the tool
// inaccessible to screen readers. The MIDI SDK's session and connection calls block on the
// service, so they are never made from this thread.

namespace midiapp
{
    struct XamlAppStartup
    {
        // Whether a crash opens MIDI Troubleshooting and Repair. Off only in that tool, which
        // would only be opening itself again.
        bool RegisterCrashHandler{ true };

        // Allows one copy per signed-in session when set. A second launch brings the first copy's
        // window forward and ends.
        std::wstring SingleInstanceKey{};

        // Runs before the single instance check, for a launch that does one job and ends without
        // a window, such as an elevated firewall helper. Return an exit code to end there.
        std::function<std::optional<int>()> BeforeSingleInstance{};

        // Runs when another copy is already running, after it has been brought forward. Hand it
        // whatever this launch was asked to open, so the request isn't lost.
        std::function<void()> HandOffToRunningCopy{};

        // Runs once this copy may start, before XAML does. Return an exit code to end there.
        std::function<std::optional<int>()> BeforeStart{};

        // Runs after the last window has closed, while this copy still owns its single instance
        // lock. Finish anything a window left running on another thread here, not in a static
        // destructor, which can run while that thread still uses it.
        std::function<void()> AfterExit{};
    };

    namespace startupdetails
    {
        inline std::optional<int> RunStep(_In_ std::function<std::optional<int>()> const& step) noexcept
        {
            if (!step)
            {
                return std::nullopt;
            }

            try
            {
                return step();
            }
            MIDIAPP_CATCH_AND_LOG(L"A startup step failed.")

            return static_cast<int>(E_UNEXPECTED);
        }

        inline void RunStep(_In_ std::function<void()> const& step) noexcept
        {
            if (!step)
            {
                return;
            }

            try
            {
                step();
            }
            MIDIAPP_CATCH_AND_LOG(L"A startup or shutdown step failed.")
        }
    }

    template <typename TApp>
    int RunXamlApp(_In_ XamlAppStartup const& startup) noexcept
    {
        // First, so a crash anywhere after this opens MIDI Troubleshooting and Repair
        if (startup.RegisterCrashHandler)
        {
            RegisterCrashHandler();
        }

        try
        {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to start the UI thread's apartment.");
            return static_cast<int>(E_UNEXPECTED);
        }

        if (auto const exitCode = startupdetails::RunStep(startup.BeforeSingleInstance))
        {
            return *exitCode;
        }

        auto const singleInstance = !startup.SingleInstanceKey.empty();

        if (singleInstance && !SingleInstance::AcquireOrActivateExisting(startup.SingleInstanceKey))
        {
            startupdetails::RunStep(startup.HandOffToRunningCopy);
            return 0;
        }

        int exitCode{ 0 };

        if (auto const stopped = startupdetails::RunStep(startup.BeforeStart))
        {
            exitCode = *stopped;
        }
        else
        {
            try
            {
                winrt::Microsoft::UI::Xaml::Application::Start([](auto&&)
                    {
                        winrt::make<TApp>();
                    });
            }
            catch (...)
            {
                MIDIAPP_LOG_GENERAL_EXCEPTION(L"XAML failed to start or stopped with an error.");
                exitCode = static_cast<int>(E_UNEXPECTED);
            }

            startupdetails::RunStep(startup.AfterExit);
        }

        if (singleInstance)
        {
            SingleInstance::Release();
        }

        return exitCode;
    }
}
