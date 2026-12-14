// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "VelocityValues.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace midisequencer
{
    namespace
    {
        using midiapp::ValueDisplayScale;

        // The top of the range a velocity is shown in. Raw values have no range: they're the count.
        double Top(_In_ ValueDisplayScale scale) noexcept
        {
            return scale == ValueDisplayScale::SevenBit ? 127.0 : 100.0;
        }

        int32_t Places(_In_ midiapp::valuedisplay::DisplayFormat const& format) noexcept
        {
            return std::clamp(format.Decimals, 0, midiapp::MaximumDecimalPlaces);
        }
    }

    _Use_decl_annotations_
    ShownValue ShowHighResolutionValue(
        uint32_t raw,
        uint32_t maximum,
        midiapp::valuedisplay::DisplayFormat const& format,
        wchar_t const* localeName)
    {
        // The shared formatter throws on a value above its range.
        auto const value = raw > maximum ? maximum : raw;

        return ShownValue{
            midiapp::FormatHighResolutionValue(value, maximum, format.Scale, format.Decimals, localeName),
            midiapp::ShowsPercentSign(format.Scale, maximum) };
    }

    _Use_decl_annotations_
    VelocityBoxUnit VelocityBoxFor(midiapp::valuedisplay::DisplayFormat const& format) noexcept
    {
        if (format.Scale == ValueDisplayScale::Raw)
        {
            return VelocityBoxUnit{ static_cast<double>(LowestBoxVelocity), static_cast<double>(VelocityMaximum), 256.0, 0 };
        }

        // The box goes down to 0, and anything below the quietest velocity sets the quietest.
        return VelocityBoxUnit{ 0.0, Top(format.Scale), 1.0, Places(format) };
    }

    _Use_decl_annotations_
    double ShownVelocity(uint16_t velocity, midiapp::valuedisplay::DisplayFormat const& format) noexcept
    {
        if (format.Scale == ValueDisplayScale::Raw)
        {
            return static_cast<double>(velocity);
        }

        // Worked out the way the shared formatter does it, so the box and the text agree.
        auto const shown = static_cast<double>(velocity) / VelocityMaximum * Top(format.Scale);
        auto const steps = std::pow(10.0, Places(format));
        return std::round(shown * steps) / steps;
    }

    _Use_decl_annotations_
    uint16_t VelocityFromShown(double shown, midiapp::valuedisplay::DisplayFormat const& format) noexcept
    {
        if (!std::isfinite(shown))
        {
            return LowestBoxVelocity;
        }

        auto const count = format.Scale == ValueDisplayScale::Raw ? shown : shown / Top(format.Scale) * VelocityMaximum;
        return static_cast<uint16_t>(std::clamp(std::round(count),
            static_cast<double>(LowestBoxVelocity), static_cast<double>(VelocityMaximum)));
    }

    _Use_decl_annotations_
    HRESULT MoveOldValueFormat(std::optional<uint32_t> saved, bool hasOverride, OldValueFormatMove const& move) noexcept
    {
        try
        {
            if (!saved)
            {
                return S_OK;
            }

            if (!move.SetOverride || !move.SetOverrideDecimalPlaces || !move.DeleteOld)
            {
                return E_INVALIDARG;
            }

            if (!hasOverride)
            {
                HRESULT result{ S_OK };

                switch (*saved)
                {
                case 0:
                    // MIDI 2.0 showed the count itself.
                    result = move.SetOverride(ValueDisplayScale::Raw);
                    break;

                case 1:
                    // MIDI 1.0 showed whole steps from 0 to 127, so it keeps looking the same. The
                    // places go first, so if the range isn't saved, the next start moves both.
                    result = move.SetOverrideDecimalPlaces(0);
                    if (SUCCEEDED(result))
                    {
                        result = move.SetOverride(ValueDisplayScale::SevenBit);
                    }
                    break;

                case 2:
                    // Percent. The decimal places follow the default.
                    result = move.SetOverride(ValueDisplayScale::Percent);
                    break;

                default:
                    // Never a choice, so there's nothing to keep.
                    break;
                }

                if (FAILED(result))
                {
                    return result;
                }
            }

            return move.DeleteOld();
        }
        catch (std::bad_alloc const&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_UNEXPECTED;
        }
    }
}
