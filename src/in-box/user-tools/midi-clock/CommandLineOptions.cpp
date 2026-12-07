// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midiclock
{
    using ::midiapp::commandline::IsSwitch;
    using ::midiapp::commandline::IsSwitchNamed;
    using ::midiapp::commandline::ParseDecimalInRange;
    using ::midiapp::commandline::ParseNumberInRange;

    namespace
    {
        CommandLineOptions MakeError(std::wstring_view resourceKey, std::wstring_view argument) noexcept
        {
            CommandLineOptions options{};
            options.HasError = true;
            options.ErrorResourceKey = resourceKey;
            options.ErrorArgument = argument;
            return options;
        }
    }

    _Use_decl_annotations_
    CommandLineOptions CommandLineOptions::Parse(std::vector<std::wstring> const& arguments) noexcept
    {
        CommandLineOptions options{};

        try
        {
            std::optional<uint8_t> group{};
            std::optional<double> tempo{};
            bool sawPositional{ false };

            for (size_t i = 0; i < arguments.size(); i++)
            {
                auto const& argument = arguments[i];

                if (argument.empty())
                {
                    continue;
                }

                if (!IsSwitch(argument))
                {
                    if (sawPositional)
                    {
                        return MakeError(L"CommandLineErrorTooManyEndpoints", argument);
                    }

                    options.EndpointDeviceId = argument;
                    sawPositional = true;
                    continue;
                }

                if (IsSwitchNamed(argument, L"help") || IsSwitchNamed(argument, L"h") || IsSwitchNamed(argument, L"?"))
                {
                    options.ShowHelp = true;
                    return options;
                }

                if (IsSwitchNamed(argument, L"start"))
                {
                    options.Start = true;
                    continue;
                }

                if (IsSwitchNamed(argument, L"group") || IsSwitchNamed(argument, L"g"))
                {
                    if (i + 1 >= arguments.size())
                    {
                        return MakeError(L"CommandLineErrorMissingValue", argument);
                    }

                    auto const value = ParseNumberInRange(arguments[++i], 1, 16);

                    if (!value.has_value())
                    {
                        return MakeError(L"CommandLineErrorInvalidGroup", arguments[i]);
                    }

                    group = static_cast<uint8_t>(*value);
                    continue;
                }

                if (IsSwitchNamed(argument, L"bpm") || IsSwitchNamed(argument, L"tempo"))
                {
                    if (i + 1 >= arguments.size())
                    {
                        return MakeError(L"CommandLineErrorMissingValue", argument);
                    }

                    auto const value = ParseDecimalInRange(arguments[++i], 1.0, 1000.0);

                    if (!value.has_value())
                    {
                        return MakeError(L"CommandLineErrorInvalidTempo", arguments[i]);
                    }

                    tempo = *value;
                    continue;
                }

                return MakeError(L"CommandLineErrorUnknownOption", argument);
            }

            if ((group.has_value() || tempo.has_value()) && options.EndpointDeviceId.empty())
            {
                return MakeError(L"CommandLineErrorOptionWithoutEndpoint", L"");
            }

            options.GroupNumber = group;
            options.BeatsPerMinute = tempo;
        }
        catch (...)
        {
            return MakeError(L"CommandLineErrorGeneral", L"");
        }

        return options;
    }

    CommandLineOptions CommandLineOptions::ParseProcessCommandLine() noexcept
    {
        return Parse(::midiapp::commandline::ProcessArguments());
    }
}
