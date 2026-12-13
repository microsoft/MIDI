// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// en-us-spelling-check: ignore-file (MCP wire names must match the published protocol.)

#pragma once

#include <string_view>

namespace commandkit::mcp
{
    inline constexpr std::wstring_view ModernVersion = L"2026-07-28";
    inline constexpr std::wstring_view LegacyVersion = L"2025-11-25";
    inline constexpr std::wstring_view CancellationMethod = L"notifications/cancelled";
    inline constexpr std::wstring_view TargetMetadata = L"com.microsoft.commandkit/target";
}
