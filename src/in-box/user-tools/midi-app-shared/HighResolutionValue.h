// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>
#include <cmath>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>

namespace midiapp
{
    enum class ValueDisplayScale : int32_t
    {
        SevenBit = 0,
        Percent = 1,
    };

    using HighResolutionValueFormatter = std::wstring (*)(_In_ uint32_t raw, _In_ uint32_t maximum);

    // The app supplies any localized unit suffix after formatting the number.
    inline std::wstring FormatValueFraction(_In_ double fraction, _In_ ValueDisplayScale scale)
    {
        if (!std::isfinite(fraction) || fraction < 0.0 || fraction > 1.0)
        {
            throw std::invalid_argument("Invalid MIDI value fraction.");
        }

        return std::format(L"{:.2f}", fraction * (scale == ValueDisplayScale::Percent ? 100.0 : 127.0));
    }

    inline std::wstring FormatHighResolutionValue(
        _In_ uint32_t raw,
        _In_ uint32_t maximum,
        _In_ ValueDisplayScale scale)
    {
        if (maximum == 0 || raw > maximum)
        {
            throw std::invalid_argument("Invalid MIDI value range.");
        }

        return FormatValueFraction(static_cast<double>(raw) / maximum, scale);
    }
}
