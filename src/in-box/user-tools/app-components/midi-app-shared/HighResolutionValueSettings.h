// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <windows.h>
#include <optional>
#include <string_view>

#include "HighResolutionValue.h"

namespace midiapp::valuedisplay
{
    inline constexpr wchar_t ToolsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools)";

    // The range: 0 is 0-127, 1 is 0-100 and 2 is raw values. A missing default means 0-100.
    inline constexpr wchar_t DefaultValueName[] = L"DefaultHighResolutionValueScale";
    inline constexpr wchar_t OverrideValueName[] = L"OverrideHighResolutionValueScale";

    // Decimal places for 0-127 and 0-100, from 0 to MaximumDecimalPlaces. A missing default means 2.
    inline constexpr wchar_t DefaultDecimalsValueName[] = L"DefaultHighResolutionValueDecimalPlaces";
    inline constexpr wchar_t OverrideDecimalsValueName[] = L"OverrideHighResolutionValueDecimalPlaces";

    enum class ValueState
    {
        Missing,
        Valid,
        Invalid,
    };

    struct StoredValue
    {
        ValueState State{ ValueState::Missing };
        ValueDisplayScale Scale{ DefaultValueDisplayScale };
    };

    struct StoredDecimals
    {
        ValueState State{ ValueState::Missing };
        int32_t Places{ DefaultDecimalPlaces };
    };

    // What the readouts are using right now, read together so a scale and its decimal places
    // always belong to each other.
    struct DisplayFormat
    {
        ValueDisplayScale Scale{ DefaultValueDisplayScale };
        int32_t Decimals{ DefaultDecimalPlaces };

        bool operator==(DisplayFormat const&) const noexcept = default;
    };

    struct Settings
    {
        StoredValue Default{};
        StoredValue Override{};
        StoredDecimals DefaultDecimals{};
        StoredDecimals OverrideDecimals{};

        ValueDisplayScale DefaultScale() const noexcept
        {
            return Default.State == ValueState::Valid ? Default.Scale : DefaultValueDisplayScale;
        }

        ValueDisplayScale EffectiveScale() const noexcept
        {
            return Override.State == ValueState::Valid ? Override.Scale : DefaultScale();
        }

        int32_t DefaultPlaces() const noexcept
        {
            return DefaultDecimals.State == ValueState::Valid ? DefaultDecimals.Places : DefaultDecimalPlaces;
        }

        int32_t EffectivePlaces() const noexcept
        {
            return OverrideDecimals.State == ValueState::Valid ? OverrideDecimals.Places : DefaultPlaces();
        }

        DisplayFormat EffectiveFormat() const noexcept
        {
            return { EffectiveScale(), EffectivePlaces() };
        }
    };

    // Load once at startup. Other apps pick up a changed default when they next start.
    HRESULT Initialize(_In_ std::wstring_view toolKeyPath) noexcept;
    Settings Current();

    // Cached for message formatting; never reads the registry.
    DisplayFormat Format() noexcept;
    ValueDisplayScale Scale() noexcept;
    int32_t DecimalPlaces() noexcept;

    HRESULT SetDefault(_In_ std::optional<ValueDisplayScale> scale) noexcept;
    HRESULT SetOverride(_In_ std::optional<ValueDisplayScale> scale) noexcept;
    HRESULT SetDefaultDecimalPlaces(_In_ std::optional<int32_t> places) noexcept;
    HRESULT SetOverrideDecimalPlaces(_In_ std::optional<int32_t> places) noexcept;
}
