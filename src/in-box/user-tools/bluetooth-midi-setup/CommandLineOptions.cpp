// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midibluetoothsetup
{
    using ::midiapp::commandline::IsSwitchNamed;

    CommandLineOptions CommandLineOptions::Parse(std::vector<std::wstring> const& arguments) noexcept
    {
        CommandLineOptions options{};

        try
        {
            for (size_t i = 0; i < arguments.size(); i++)
            {
                auto const& argument = arguments[i];

                if (argument.empty())
                {
                    continue;
                }

                if (IsSwitchNamed(argument, L"?") || IsSwitchNamed(argument, L"h") || IsSwitchNamed(argument, L"help"))
                {
                    options.ShowHelp = true;
                    continue;
                }

                if (IsSwitchNamed(argument, L"configfile"))
                {
                    if (i + 1 >= arguments.size() || arguments[i + 1].empty())
                    {
                        options.HasError = true;
                        options.ErrorResourceKey = L"CommandLineMissingConfigFilePath";
                        options.ErrorArgument = argument;

                        return options;
                    }

                    options.ConfigFilePath = arguments[++i];
                    continue;
                }

                options.HasError = true;
                options.ErrorResourceKey = L"CommandLineUnrecognizedArgument";
                options.ErrorArgument = argument;

                return options;
            }
        }
        catch (...)
        {
            options.HasError = true;
            options.ErrorResourceKey = L"CommandLineUnrecognizedArgument";
        }

        return options;
    }

    CommandLineOptions CommandLineOptions::ParseProcessCommandLine() noexcept
    {
        return Parse(::midiapp::commandline::ProcessArguments());
    }
}
