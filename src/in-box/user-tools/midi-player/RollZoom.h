// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <array>
#include <cstdint>

namespace midiplayer
{
    // How much of the song the note views show, as a multiple of their normal span. Page Down
    // moves right along this list, to see more of the song; Page Up moves left, for bigger notes
    // that move faster. Each step is about 1.4 times the last, so two steps double it.
    inline constexpr std::array<double, 13> RollZoomScales{
        0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6, 8.0, 11.0, 16.0 };

    inline constexpr uint32_t DefaultRollZoomStep = 4;     // 1.0, the span the views have always had

    static_assert(RollZoomScales[DefaultRollZoomStep] == 1.0);
}
