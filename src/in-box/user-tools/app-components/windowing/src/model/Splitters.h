// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Splitters between docked groups: how wide they are to the pointer, and where there are none.
// Plain C++, so the rules are tested without WinUI.

#pragma once

#include <vector>

namespace docking
{
    // A finger or a pen needs at least this much to grab a splitter, whatever the density.
    constexpr double MinTouchSplitterHitWidth = 16;

    // How wide a splitter is to the pointer, in epx. A mouse gets the density's width (never less
    // than the gap it sits in); touch and pen get at least MinTouchSplitterHitWidth. The extra reaches
    // invisibly over the panes' edges, so the gap and the look don't change.
    double SplitterHitWidth(_In_ double gap, _In_ double densityHitWidth, _In_ bool touch);

    // Whether a split has a splitter before child `index` (between it and the one before). `fit`
    // marks the children sized by their content (bars, PaneSpec::bar): a splitter beside one would
    // change weights its Auto row or column doesn't use, so there's none; the gap stays.
    bool SplitterBetween(_In_ std::vector<bool> const& fit, _In_ size_t index);
}
