// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptVariables.h"

#include "MidiScriptScale.h"

#include <algorithm>
#include <cmath>

namespace midiscript::variables
{
    namespace
    {
        constexpr uint8_t VelocityFullScaleBits{ 16 };
        constexpr uint8_t ValueFullScaleBits{ 32 };

        // raw out of range, in proportion, on the scale for bits, rounded to the nearest.
        double Proportional(_In_ uint32_t raw, _In_ uint32_t range, _In_ uint8_t bits) noexcept
        {
            uint64_t const top = MaxForBits(bits);
            uint64_t const clamped = (std::min)(raw, range);

            return static_cast<double>((clamped * top + range / 2) / range);
        }

        double Converted(_In_ VariableValue const& value, _In_ uint8_t bits) noexcept
        {
            uint8_t const storedBits = BitsOfRange(value.Range);

            if (value.Kind == ValueKind::Percent || storedBits == 0)
            {
                return Proportional(value.Raw, value.Range, bits);
            }

            return static_cast<double>(ScaleTo((std::min)(value.Raw, value.Range), storedBits, bits));
        }

        bool IsScaled(_In_ VariableValue const& value) noexcept
        {
            return value.Kind != ValueKind::Plain && value.Range != 0;
        }
    }

    _Use_decl_annotations_
    uint8_t BitsOfRange(uint32_t range) noexcept
    {
        for (uint8_t bits = 1; bits <= 32; bits++)
        {
            if (MaxForBits(bits) == range)
            {
                return bits;
            }
        }

        return 0;
    }

    _Use_decl_annotations_
    std::optional<double> Read(VariableValue const& value, bool fullScale) noexcept
    {
        if (!value.IsSet)
        {
            return std::nullopt;
        }

        if (!IsScaled(value))
        {
            return static_cast<double>(value.Raw);
        }

        // A percent has no message behind it, so it always reads on the 32-bit scale.
        if (value.Kind == ValueKind::Percent)
        {
            return Proportional(value.Raw, value.Range, ValueFullScaleBits);
        }

        if (!fullScale)
        {
            return static_cast<double>(value.Raw);
        }

        return Converted(value, value.Kind == ValueKind::Velocity ? VelocityFullScaleBits : ValueFullScaleBits);
    }

    _Use_decl_annotations_
    std::optional<double> ReadAt(VariableValue const& value, uint8_t bits) noexcept
    {
        if (!value.IsSet)
        {
            return std::nullopt;
        }

        if (!IsScaled(value))
        {
            return static_cast<double>(value.Raw);
        }

        return Converted(value, bits);
    }

    _Use_decl_annotations_
    VariableValue FromNumber(double value) noexcept
    {
        VariableValue result{};
        result.IsSet = true;

        if (value <= 0.0)
        {
            result.Raw = 0;
        }
        else if (value >= 4294967295.0)
        {
            result.Raw = 0xFFFFFFFFu;
        }
        else
        {
            result.Raw = static_cast<uint32_t>(std::trunc(value));
        }

        return result;
    }
}
