// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midinetworksetup
{
    using ::midiapp::commandline::IsSwitchNamed;

    namespace
    {
        // Recognizes "ms-midi-network-setup:<path>" and hands back the path. Anything which is
        // not this app's scheme is left for the ordinary switch parsing to reject.
        bool TryGetProtocolPath(std::wstring const& argument, std::wstring& path) noexcept
        {
            constexpr std::wstring_view scheme{ MIDI_NETWORK_SETUP_PROTOCOL_SCHEME L":" };

            if (argument.size() <= scheme.size())
            {
                return false;
            }

            if (::CompareStringOrdinal(
                    argument.data(), static_cast<int>(scheme.size()),
                    scheme.data(), static_cast<int>(scheme.size()),
                    TRUE) != CSTR_EQUAL)
            {
                return false;
            }

            path = argument.substr(scheme.size());

            // Shells commonly append a trailing slash to a bare scheme.
            while (!path.empty() && (path.back() == L'/' || path.back() == L'\\'))
            {
                path.pop_back();
            }

            return true;
        }
    }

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

                std::wstring protocolPath{};

                if (TryGetProtocolPath(argument, protocolPath))
                {
                    // An unrecognized path is not an error. It only means a newer notification
                    // asked for a page this build does not have, and opening the app is still
                    // the useful thing to do.
                    auto const isPath = [&protocolPath](_In_z_ wchar_t const* const name)
                        {
                            return ::CompareStringOrdinal(
                                protocolPath.data(), static_cast<int>(protocolPath.size()),
                                name, static_cast<int>(wcslen(name)),
                                TRUE) == CSTR_EQUAL;
                        };

                    if (isPath(MIDI_NETWORK_SETUP_PROTOCOL_PATH_PENDING))
                    {
                        options.ShowPendingApprovals = true;
                    }
                    else if (isPath(MIDI_NETWORK_SETUP_PROTOCOL_PATH_HOSTS))
                    {
                        options.ShowLocalHosts = true;
                    }
                    else if (isPath(MIDI_NETWORK_SETUP_PROTOCOL_PATH_RTP_HOSTS))
                    {
                        options.ShowRtpLocalHosts = true;
                    }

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
