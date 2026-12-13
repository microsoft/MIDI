// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// How the sequencer shows a velocity, through the High-resolution values setting it shares with
// Glass, Patchbay and Monitor, and how its old Value format moves into that setting. Only what's
// shown changes: a sequence file keeps the 16-bit velocity. No XAML or registry here, so the
// tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

// The shared header undefines GetObject. A file whose precompiled header declared the Json types
// while windows.h had it defined still needs it, so it's put back as it was.
#pragma push_macro("GetObject")
#include "HighResolutionValueSettings.h"
#pragma pop_macro("GetObject")

namespace midisequencer
{
    // A note's velocity is a 16-bit count.
    constexpr uint32_t VelocityMaximum = 65535;

    // The quietest velocity a box sets.
    constexpr uint16_t LowestBoxVelocity = 1;

    // A value as the setting shows it: the number, and whether the app puts its percent sign
    // (the HighResolutionPercentFormat resource) after it. A value only 7 bits wide is always a
    // whole number from 0 to 127, with no percent sign, whatever is chosen.
    struct ShownValue
    {
        std::wstring Number{};
        bool PercentSign{ false };
    };

    // maximum is the top of the value's range, such as VelocityMaximum, and can't be 0. A raw
    // value above it is shown as the top.
    ShownValue ShowHighResolutionValue(
        _In_ uint32_t raw,
        _In_ uint32_t maximum,
        _In_ midiapp::valuedisplay::DisplayFormat const& format,
        _In_opt_z_ wchar_t const* localeName = LOCALE_NAME_USER_DEFAULT);

    // A velocity box works in the unit the person sees: 1 to 65,535 for Raw values, or 0 to 127
    // or 0 to 100 with the chosen decimal places.
    struct VelocityBoxUnit
    {
        double Minimum{ 0.0 };
        double Maximum{ 0.0 };
        double SmallChange{ 1.0 };
        int32_t Decimals{ 0 };
    };

    VelocityBoxUnit VelocityBoxFor(_In_ midiapp::valuedisplay::DisplayFormat const& format) noexcept;

    // The number a box shows for a velocity, rounded to the decimal places it shows.
    double ShownVelocity(_In_ uint16_t velocity, _In_ midiapp::valuedisplay::DisplayFormat const& format) noexcept;

    // The velocity nearest a number typed in a box, never below LowestBoxVelocity. Only an edit
    // calls this. A velocity that is only shown keeps its count: 40,000 shows as 61.04 in 0-100,
    // and 61.04 typed back would be 40,003.
    uint16_t VelocityFromShown(_In_ double shown, _In_ midiapp::valuedisplay::DisplayFormat const& format) noexcept;

    // The Value format this app saved in its own registry key before it used the shared setting:
    // 0 was MIDI 2.0 (the count), 1 was MIDI 1.0 (whole steps from 0 to 127) and 2 was Percent.
    constexpr wchar_t OldValueFormatName[] = L"ValuesAs";

    // How the move saves. The app passes the shared setting's own functions and the old value's
    // deletion. Tests pass their own, so no real setting is read or changed.
    struct OldValueFormatMove
    {
        std::function<HRESULT(midiapp::ValueDisplayScale)> SetOverride{};
        std::function<HRESULT(int32_t)> SetOverrideDecimalPlaces{};
        std::function<HRESULT()> DeleteOld{};
    };

    // Moves a saved Value format into this app's choice in the shared setting, once. saved is
    // nullopt when there's none. A choice this app already has wins, and a number that was never
    // a choice moves nothing. Either way the old value is deleted, but only after everything it
    // moved is saved, so a failure leaves it to try again at the next start.
    HRESULT MoveOldValueFormat(
        _In_ std::optional<uint32_t> saved,
        _In_ bool hasOverride,
        _In_ OldValueFormatMove const& move) noexcept;
}
