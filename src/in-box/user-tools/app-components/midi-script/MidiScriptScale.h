// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI 2.0 bit-scaling rules (M2-115) the engine and midi.scaleUp and friends use. Pure.
// Every function takes bits from 1 to 32. The caller checks them; out-of-range bits return the
// value cut to toBits.

#include <sal.h>

#include <cstdint>

namespace midiscript
{
    // The largest number that fits in bits: 2 to the bits, minus 1.
    constexpr uint32_t MaxForBits(_In_ uint8_t bits) noexcept
    {
        return bits >= 32 ? 0xFFFFFFFFu : (bits == 0 ? 0u : ((1u << bits) - 1u));
    }

    constexpr bool BitsInRange(_In_ uint8_t bits) noexcept
    {
        return bits >= 1 && bits <= 32;
    }

    // Upscale with the min-center-max rule (M2-115, section 3.3): 0 stays 0, the center stays
    // the center, and the top stays the top.
    uint32_t ScaleUp(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;

    // Downscale by dropping the low bits (M2-115, section 3.4).
    uint32_t ScaleDown(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;

    // Upscale by zero extension (M2-115, section 4).
    uint32_t ScaleUpZero(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;

    // Downscale by rounding to the nearest value, then stopping at the top (M2-115, section 4.4).
    uint32_t ScaleDownZero(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;

    // Up or down, whichever the bits call for: min-center-max up, dropping low bits down. This
    // is how a stored value is converted for a message (contract section 7).
    uint32_t ScaleTo(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;
}
