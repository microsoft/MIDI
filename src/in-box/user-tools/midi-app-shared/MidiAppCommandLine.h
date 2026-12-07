// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Command-line helpers every tool uses, so switches work the same way everywhere: -name, --name
// and /name, in any case. Each tool keeps only its own table of options. Plain C++ and header
// only, so unit tests can compile it as it ships.

#include <windows.h>
#include <shellapi.h>

#include <climits>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace midiapp::commandline
{
    // The process's arguments, without the program name. Empty if Windows can't split them.
    inline std::vector<std::wstring> ProcessArguments() noexcept
    {
        std::vector<std::wstring> result{};

        try
        {
            int count{ 0 };
            auto const arguments = ::CommandLineToArgvW(::GetCommandLineW(), &count);

            if (arguments == nullptr)
            {
                return result;
            }

            for (int i = 1; i < count; i++)
            {
                result.emplace_back(arguments[i]);
            }

            ::LocalFree(arguments);
        }
        catch (...)
        {
            // Out of memory: no arguments is the safe answer
            result.clear();
        }

        return result;
    }

    // Whether two words are the same, ignoring case, such as a value given after a switch
    inline bool EqualsIgnoreCase(_In_ std::wstring_view left, _In_ std::wstring_view right) noexcept
    {
        return left.size() == right.size() &&
            left.size() <= INT_MAX &&
            ::CompareStringOrdinal(
                left.data(), static_cast<int>(left.size()),
                right.data(), static_cast<int>(right.size()),
                TRUE) == CSTR_EQUAL;
    }

    // -name, --name or /name. A lone - or / isn't a switch.
    inline bool IsSwitch(_In_ std::wstring_view argument) noexcept
    {
        return argument.size() > 1 && (argument[0] == L'-' || argument[0] == L'/');
    }

    // The switch's name without its leading -, -- or /. Empty for an argument that isn't a switch.
    inline std::wstring_view SwitchName(_In_ std::wstring_view argument) noexcept
    {
        if (!IsSwitch(argument))
        {
            return {};
        }

        if (argument[0] == L'-' && argument.size() > 2 && argument[1] == L'-')
        {
            return argument.substr(2);
        }

        return argument.substr(1);
    }

    // Whether the argument is the switch called name, written any of the accepted ways
    inline bool IsSwitchNamed(_In_ std::wstring_view argument, _In_ std::wstring_view name) noexcept
    {
        auto const switchName = SwitchName(argument);

        return !switchName.empty() &&
            switchName.size() <= INT_MAX &&
            name.size() <= INT_MAX &&
            ::CompareStringOrdinal(
                switchName.data(), static_cast<int>(switchName.size()),
                name.data(), static_cast<int>(name.size()),
                TRUE) == CSTR_EQUAL;
    }

    // A whole decimal number from low to high, with nothing else in the text
    inline std::optional<uint32_t> ParseNumberInRange(
        _In_ std::wstring_view text,
        _In_ uint32_t low,
        _In_ uint32_t high) noexcept
    {
        if (text.empty() || text.size() > 10)
        {
            return std::nullopt;
        }

        uint64_t value{ 0 };

        for (auto const ch : text)
        {
            if (ch < L'0' || ch > L'9')
            {
                return std::nullopt;
            }

            value = (value * 10) + static_cast<uint64_t>(ch - L'0');
        }

        if (value < low || value > high)
        {
            return std::nullopt;
        }

        return static_cast<uint32_t>(value);
    }

    // A finite number from low to high, with nothing else in the text, such as a tempo
    inline std::optional<double> ParseDecimalInRange(
        _In_ std::wstring_view text,
        _In_ double low,
        _In_ double high) noexcept
    {
        try
        {
            std::wstring const owned{ text };
            size_t consumed{ 0 };

            auto const value = std::stod(owned, &consumed);

            if (consumed != owned.size() || !std::isfinite(value) || value < low || value > high)
            {
                return std::nullopt;
            }

            return value;
        }
        catch (...)
        {
            // Not a number, or out of double's range
            return std::nullopt;
        }
    }
}
