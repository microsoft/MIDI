// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midisoundmodule
{
    namespace
    {
        // A packaged app started by its startup task gets no arguments, so the activation kind
        // is the only way it can tell.
        bool WasStartedByStartupTask() noexcept
        {
            try
            {
                UINT32 length{ 0 };

                if (::GetCurrentPackageFullName(&length, nullptr) == APPMODEL_ERROR_NO_PACKAGE)
                {
                    return false;
                }

                auto const args = winrt::Microsoft::Windows::AppLifecycle::AppInstance::GetCurrent().GetActivatedEventArgs();

                return args != nullptr &&
                    args.Kind() == winrt::Microsoft::Windows::AppLifecycle::ExtendedActivationKind::StartupTask;
            }
            catch (...)
            {
                return false;
            }
        }
    }

    CommandLineOptions CommandLineOptions::ParseProcessCommandLine() noexcept
    {
        CommandLineOptions options{};

        try
        {
            for (auto const& argument : ::midiapp::commandline::ProcessArguments())
            {
                if (::midiapp::commandline::IsSwitchNamed(argument, L"minimized"))
                {
                    options.StartMinimized = true;
                }
            }

            options.StartMinimized = options.StartMinimized || WasStartedByStartupTask();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the command line.")

        return options;
    }
}
