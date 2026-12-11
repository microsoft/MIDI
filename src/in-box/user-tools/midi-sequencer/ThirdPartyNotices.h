// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Plain Win32 with no pch, so the unit tests can build it too.

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace midisequencer
{
    // The third-party notices are UTF-8 text built into midisequencer.exe as RCDATA
    // (Notices\ThirdPartyNotices.txt, made by Notices\New-ThirdPartyNotices.ps1). Help > About
    // shows them in full. Anything larger than this isn't the notices the build put there.
    inline constexpr size_t MaximumThirdPartyNoticesBytes{ 1024 * 1024 };

    struct ThirdPartyNotices
    {
        // With \n line breaks, whatever the file had.
        std::wstring Text{};

        // Why there's no text. S_OK when there is.
        HRESULT Error{ S_OK };
    };

    // The notices from their UTF-8 bytes, skipping a byte order mark. Empty, oversized or invalid
    // input, or a NUL, gives an error and no text, never part of the notices.
    ThirdPartyNotices DecodeThirdPartyNotices(_In_ std::string_view bytes) noexcept;

    // The notices built into a module as the RCDATA resource resourceId.
    ThirdPartyNotices LoadThirdPartyNotices(_In_opt_ HMODULE module, _In_ uint16_t resourceId) noexcept;
}
