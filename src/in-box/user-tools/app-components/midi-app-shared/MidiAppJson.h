// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Header only and free of pch.h, so the pure document layers and the unit tests can use it
// exactly as it ships.

#include <sal.h>

#include <cstdint>
#include <string_view>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Json.h>

namespace midiapp
{
    // Windows.Data.Json parses arrays and objects nested up to this deep. One level more and
    // TryParse doesn't return false: it throws (ERROR_IMPLEMENTATION_LIMIT, 0x8007050C). So
    // untrusted text goes through the TryParse functions below, which never throw.
    constexpr int32_t PlatformJsonNestingLimit{ 512 };

    // How deep our own code walks into a JSON value. Nothing the tools write nests anywhere near
    // this, so a value deeper than it is treated as broken rather than walked.
    constexpr int32_t MaximumJsonNestingDepth{ 64 };

    inline bool TryParseJsonObject(
        _In_ std::wstring_view text,
        _Out_ winrt::Windows::Data::Json::JsonObject& value) noexcept
    {
        value = nullptr;

        try
        {
            return winrt::Windows::Data::Json::JsonObject::TryParse(winrt::hstring{ text }, value) && value != nullptr;
        }
        catch (...)
        {
            // too deeply nested, or out of memory
            value = nullptr;
            return false;
        }
    }

    inline bool TryParseJsonValue(
        _In_ std::wstring_view text,
        _Out_ winrt::Windows::Data::Json::JsonValue& value) noexcept
    {
        value = nullptr;

        try
        {
            return winrt::Windows::Data::Json::JsonValue::TryParse(winrt::hstring{ text }, value) && value != nullptr;
        }
        catch (...)
        {
            value = nullptr;
            return false;
        }
    }
}
