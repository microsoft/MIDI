// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// How a script reads and writes run and shared values (MIDI Script contract, sections 7 and
// 15.4). Pure.

#include <sal.h>

#include <cstdint>
#include <optional>

#include "MidiScriptTypes.h"

namespace midiscript::variables
{
    // What reading the variable gives the script. Nothing means undefined.
    std::optional<double> Read(_In_ VariableValue const& value, _In_ bool fullScale) noexcept;

    // midi.readAt: the value converted to bits, which the caller has checked are 1 to 32.
    std::optional<double> ReadAt(_In_ VariableValue const& value, _In_ uint8_t bits) noexcept;

    // A script's write of a number. The caller has refused NaN and anything that isn't a
    // number, and turned undefined into Cleared().
    VariableValue FromNumber(_In_ double value) noexcept;

    constexpr VariableValue Cleared() noexcept
    {
        return VariableValue{};
    }

    // n when range is 2 to the n, minus 1. 0 for any other range.
    uint8_t BitsOfRange(_In_ uint32_t range) noexcept;
}
