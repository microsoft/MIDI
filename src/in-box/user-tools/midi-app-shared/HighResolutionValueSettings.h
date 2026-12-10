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
    inline constexpr wchar_t DefaultValueName[] = L"DefaultHighResolutionValueScale";
    inline constexpr wchar_t OverrideValueName[] = L"OverrideHighResolutionValueScale";

    enum class ValueState
    {
        Missing,
        Valid,
        Invalid,
    };

    struct StoredValue
    {
        ValueState State{ ValueState::Missing };
        ValueDisplayScale Scale{ ValueDisplayScale::SevenBit };
    };

    struct Settings
    {
        StoredValue Default{};
        StoredValue Override{};

        ValueDisplayScale DefaultScale() const noexcept
        {
            return Default.State == ValueState::Valid ? Default.Scale : ValueDisplayScale::SevenBit;
        }

        ValueDisplayScale EffectiveScale() const noexcept
        {
            return Override.State == ValueState::Valid ? Override.Scale : DefaultScale();
        }
    };

    // Load once at startup. Other apps pick up a changed default when they next start.
    HRESULT Initialize(_In_ std::wstring_view toolKeyPath) noexcept;
    Settings Current();

    // Cached for message formatting; never reads the registry.
    ValueDisplayScale Scale() noexcept;

    HRESULT SetDefault(_In_ std::optional<ValueDisplayScale> scale) noexcept;
    HRESULT SetOverride(_In_ std::optional<ValueDisplayScale> scale) noexcept;
}
