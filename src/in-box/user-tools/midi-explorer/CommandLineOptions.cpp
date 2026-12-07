// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midiexplorer
{
    using ::midiapp::commandline::EqualsIgnoreCase;
    using ::midiapp::commandline::IsSwitch;
    using ::midiapp::commandline::IsSwitchNamed;
    using ::midiapp::commandline::ParseNumberInRange;
    using ::midiapp::commandline::SwitchName;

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
            std::optional<ScratchPadMode> mode{};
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

                if (IsSwitchNamed(argument, L"mode") || IsSwitchNamed(argument, L"m"))
                {
                    if (i + 1 >= arguments.size())
                    {
                        return MakeError(L"CommandLineErrorMissingValue", argument);
                    }

                    // a leading -, -- or / on the value is ignored, as it always has been
                    std::wstring_view value{ arguments[++i] };

                    if (IsSwitch(value))
                    {
                        value = SwitchName(value);
                    }

                    if (EqualsIgnoreCase(value, L"bytes") || EqualsIgnoreCase(value, L"midi1"))
                    {
                        mode = ScratchPadMode::Midi1Bytes;
                    }
                    else if (EqualsIgnoreCase(value, L"ump") || EqualsIgnoreCase(value, L"words"))
                    {
                        mode = ScratchPadMode::UmpWords;
                    }
                    else
                    {
                        return MakeError(L"CommandLineErrorInvalidMode", arguments[i]);
                    }

                    continue;
                }

                if (IsSwitchNamed(argument, L"messages") || IsSwitchNamed(argument, L"t"))
                {
                    if (i + 1 >= arguments.size())
                    {
                        return MakeError(L"CommandLineErrorMissingValue", argument);
                    }

                    auto const& value = arguments[++i];

                    if (value.size() > MaximumMessagesLength)
                    {
                        return MakeError(L"CommandLineErrorMessagesTooLong", L"");
                    }

                    // another app wrote this, so keep only text: "\n" becomes a line break, and
                    // any other control character is dropped
                    std::wstring text{};
                    text.reserve(value.size());

                    for (size_t c = 0; c < value.size(); c++)
                    {
                        if (value[c] == L'\\' && c + 1 < value.size() && value[c + 1] == L'n')
                        {
                            text += L"\r\n";
                            c++;
                        }
                        else if (value[c] >= L' ' || value[c] == L'\t')
                        {
                            text.push_back(value[c]);
                        }
                    }

                    options.Messages = std::move(text);
                    continue;
                }

                return MakeError(L"CommandLineErrorUnknownOption", argument);
            }

            if (group.has_value() && options.EndpointDeviceId.empty())
            {
                return MakeError(L"CommandLineErrorGroupWithoutEndpoint", L"");
            }

            // the group only means something when MIDI 1.0 bytes are being sent
            if (group.has_value() && mode.value_or(ScratchPadMode::Midi1Bytes) != ScratchPadMode::Midi1Bytes)
            {
                return MakeError(L"CommandLineErrorGroupWithUmpMode", L"");
            }

            options.GroupNumber = group;
            options.Mode = mode;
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
