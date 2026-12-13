// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The load check that runs after a script compiles (MIDI Script contract, section 15.8, step 3).
// QuickJS-ng still reads 10n, async, await, yield, import and function* with the objects behind
// them gone, so this refuses them. It also lists the top-level function declarations, so the
// host can tell "function onMessage(m) {}" from "var onMessage = ..." (section 15.1, step 3).
//
// It runs only on a script that has already compiled in a context with no RegExp compiler, so
// every / it meets is division or the start of a comment. It lexes the way QuickJS-ng does:
// lines end at \n, and <!-- and a --> that starts a line begin a comment (Annex B).

#include <sal.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace midiscript
{
    struct TokenScanResult
    {
        // What was refused, as the script spells it. Empty when nothing was.
        std::string Refused{};
        uint32_t Line{ 0 };

        // Names declared with "function NAME" outside any block, in order.
        std::vector<std::string> TopLevelFunctions{};
    };

    // Can throw std::bad_alloc.
    TokenScanResult ScanTokens(_In_ std::string_view text);
}
