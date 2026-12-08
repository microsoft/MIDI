// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Splitters between docked groups. See Splitters.h.

#include "pch.h"
#include "Splitters.h"

namespace docking
{
    _Use_decl_annotations_
    double SplitterHitWidth(double gap, double densityHitWidth, bool touch)
    {
        double hit = std::max(std::max(gap, 1.0), densityHitWidth);
        return touch ? std::max(hit, MinTouchSplitterHitWidth) : hit;
    }

    _Use_decl_annotations_
    bool SplitterBetween(std::vector<bool> const& fit, size_t index)
    {
        auto fits = [&](size_t i) { return i < fit.size() && fit[i]; };
        return index > 0 && !fits(index - 1) && !fits(index);
    }
}
