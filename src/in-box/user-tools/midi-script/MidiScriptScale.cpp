// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptScale.h"

#include <algorithm>

namespace midiscript
{
    _Use_decl_annotations_
    uint32_t ScaleUp(uint32_t value, uint8_t fromBits, uint8_t toBits) noexcept
    {
        if (!BitsInRange(fromBits) || !BitsInRange(toBits) || fromBits >= toBits)
        {
            return value & MaxForBits(toBits);
        }

        value &= MaxForBits(fromBits);

        // M2-115 3.3: a one-bit value goes to the ends.
        if (fromBits == 1)
        {
            return value == 0 ? 0 : MaxForBits(toBits);
        }

        // M2-115 3.3.1, in 64 bits so a shift of 31 can't overflow.
        uint8_t const scaleBits = static_cast<uint8_t>(toBits - fromBits);
        uint64_t const center = 1ull << (fromBits - 1);
        uint64_t result = static_cast<uint64_t>(value) << scaleBits;

        if (value <= center)
        {
            return static_cast<uint32_t>(result);
        }

        uint8_t const repeatBits = static_cast<uint8_t>(fromBits - 1);
        uint64_t const repeatMask = (1ull << repeatBits) - 1;
        uint64_t repeat = value & repeatMask;

        if (scaleBits > repeatBits)
        {
            repeat <<= (scaleBits - repeatBits);
        }
        else
        {
            repeat >>= (repeatBits - scaleBits);
        }

        while (repeat != 0)
        {
            result |= repeat;
            repeat >>= repeatBits;
        }

        return static_cast<uint32_t>(result);
    }

    _Use_decl_annotations_
    uint32_t ScaleDown(uint32_t value, uint8_t fromBits, uint8_t toBits) noexcept
    {
        if (!BitsInRange(fromBits) || !BitsInRange(toBits) || fromBits <= toBits)
        {
            return value & MaxForBits(toBits);
        }

        return static_cast<uint32_t>((static_cast<uint64_t>(value) & MaxForBits(fromBits)) >> (fromBits - toBits));
    }

    _Use_decl_annotations_
    uint32_t ScaleUpZero(uint32_t value, uint8_t fromBits, uint8_t toBits) noexcept
    {
        if (!BitsInRange(fromBits) || !BitsInRange(toBits) || fromBits >= toBits)
        {
            return value & MaxForBits(toBits);
        }

        return static_cast<uint32_t>((static_cast<uint64_t>(value) & MaxForBits(fromBits)) << (toBits - fromBits));
    }

    _Use_decl_annotations_
    uint32_t ScaleDownZero(uint32_t value, uint8_t fromBits, uint8_t toBits) noexcept
    {
        if (!BitsInRange(fromBits) || !BitsInRange(toBits) || fromBits <= toBits)
        {
            return value & MaxForBits(toBits);
        }

        // M2-115 4.4.1, in 64 bits so adding half a step to a 32-bit value can't wrap.
        uint8_t const scaleBits = static_cast<uint8_t>(fromBits - toBits);
        uint64_t const half = 1ull << (scaleBits - 1);
        uint64_t const shifted = ((static_cast<uint64_t>(value) & MaxForBits(fromBits)) + half) >> scaleBits;

        return static_cast<uint32_t>((std::min)(shifted, static_cast<uint64_t>(MaxForBits(toBits))));
    }

    _Use_decl_annotations_
    uint32_t ScaleTo(uint32_t value, uint8_t fromBits, uint8_t toBits) noexcept
    {
        if (fromBits < toBits)
        {
            return ScaleUp(value, fromBits, toBits);
        }

        if (fromBits > toBits)
        {
            return ScaleDown(value, fromBits, toBits);
        }

        return value & MaxForBits(toBits);
    }
}
