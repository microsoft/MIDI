// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midiplayer
{
    using ::midiapp::commandline::IsSwitchNamed;

    _Use_decl_annotations_
    CommandLineOptions CommandLineOptions::Parse(std::vector<std::wstring> const& arguments) noexcept
    {
        CommandLineOptions options{};

        try
        {
            for (size_t index = 0; index < arguments.size(); ++index)
            {
                auto const& argument = arguments[index];

                if (argument.empty())
                {
                    continue;
                }

                if (IsSwitchNamed(argument, L"help") || IsSwitchNamed(argument, L"?"))
                {
                    options.ShowHelp = true;
                    continue;
                }

                if (IsSwitchNamed(argument, L"no-play"))
                {
                    options.AutoPlay = false;
                    continue;
                }

                if (IsSwitchNamed(argument, L"endpoint") && index + 1 < arguments.size())
                {
                    options.EndpointDeviceId = arguments[++index];
                    continue;
                }

                if (IsSwitchNamed(argument, L"group") && index + 1 < arguments.size())
                {
                    auto const& value = arguments[++index];

                    try
                    {
                        auto const number = std::stoi(value);

                        if (number >= 1 && number <= 16)
                        {
                            options.GroupNumber = static_cast<uint8_t>(number - 1);
                        }
                    }
                    catch (...)
                    {
                        // an unreadable group is ignored rather than refusing to open the file
                    }

                    continue;
                }

                if (argument.front() == L'-' || argument.front() == L'/')
                {
                    continue;
                }

                // Anything else is a file. Explorer hands over a full path already, but a path
                // typed at a prompt can be relative.
                std::wstring full{};

                try
                {
                    full = std::filesystem::absolute(std::filesystem::path{ argument }).wstring();
                }
                catch (...)
                {
                    full = argument;
                }

                options.Files.push_back(full);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the command line.")

        return options;
    }

    CommandLineOptions CommandLineOptions::ParseProcessCommandLine() noexcept
    {
        return Parse(::midiapp::commandline::ProcessArguments());
    }
}
