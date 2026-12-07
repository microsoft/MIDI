// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"
#include "PatchStore.h"

#include <filesystem>

namespace midipatchbay
{
    CommandLineOptions CommandLineOptions::ParseProcessCommandLine() noexcept
    {
        CommandLineOptions options{};

        try
        {
            auto const arguments = ::midiapp::commandline::ProcessArguments();

            for (size_t i = 0; i < arguments.size(); i++)
            {
                std::wstring_view const argument{ arguments[i] };

                if (argument.empty())
                {
                    continue;
                }

                if (::midiapp::commandline::IsSwitchNamed(argument, L"minimized"))
                {
                    options.StartMinimized = true;
                }
                else if (::midiapp::commandline::IsSwitchNamed(argument, L"patch"))
                {
                    if (i + 1 < arguments.size())
                    {
                        options.PatchName = arguments[++i];
                    }
                }
                else if (PatchStore::IsPatchFileName(argument))
                {
                    // The running copy may have been started from a different folder, so a
                    // relative path is made whole here, while it still means this one.
                    std::error_code ignored{};
                    auto const absolute = std::filesystem::absolute(std::filesystem::path{ argument }, ignored);

                    options.FilesToImport.push_back(ignored ? std::wstring{ argument } : absolute.wstring());
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to parse the command line.")

        return options;
    }
}
