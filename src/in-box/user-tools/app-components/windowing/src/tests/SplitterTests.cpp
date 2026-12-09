// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for splitters between docked groups (Splitters.h).

#include "pch.h"

#include "Appearance.h"
#include "Splitters.h"

using namespace docking;

class SplitterTests : public WEX::TestClass<SplitterTests>
{
public:
    TEST_CLASS(SplitterTests);

    TEST_METHOD(MouseKeepsTheDensitysHitWidth)
    {
        for (auto d : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            auto sizes = SizesFor(d);

            for (double gap : { 0.0, 4.0, 12.0 })
            {
                VERIFY_ARE_EQUAL(std::max(gap, sizes.splitterHitWidth), SplitterHitWidth(gap, sizes.splitterHitWidth, false));
            }
        }
    }

    TEST_METHOD(TouchAndPenGetAtLeast16)
    {
        for (auto d : { Density::Max, Density::Compact, Density::Standard, Density::Touch })
        {
            auto sizes = SizesFor(d);

            for (double gap : { 0.0, 2.0, 4.0, 16.0 })
            {
                double hit = SplitterHitWidth(gap, sizes.splitterHitWidth, true);
                VERIFY_IS_TRUE(hit >= MinTouchSplitterHitWidth);
                VERIFY_IS_TRUE(hit >= SplitterHitWidth(gap, sizes.splitterHitWidth, false));
            }
        }

        // Compact's 8 epx grows to 16 for a finger; a 1 epx divider (no gap) does too.
        VERIFY_ARE_EQUAL(8.0, SplitterHitWidth(4, 8, false));
        VERIFY_ARE_EQUAL(16.0, SplitterHitWidth(4, 8, true));
        VERIFY_ARE_EQUAL(16.0, SplitterHitWidth(0, 8, true));
        VERIFY_ARE_EQUAL(20.0, SplitterHitWidth(4, 20, true));
    }

    TEST_METHOD(NoSplitterBesideABar)
    {
        // Transport bar, Tracks, Explorer: no splitter between the bar and Tracks, one between Tracks and Explorer.
        std::vector<bool> fit{ true, false, false };
        VERIFY_IS_FALSE(SplitterBetween(fit, 0));
        VERIFY_IS_FALSE(SplitterBetween(fit, 1));
        VERIFY_IS_TRUE(SplitterBetween(fit, 2));

        // Tracks, then a bar at the bottom.
        VERIFY_IS_FALSE(SplitterBetween({ false, true }, 1));

        // Bars sharing a row by weight aren't marked, so they keep their splitter; none is marked
        // when the split has no bars (an empty vector too).
        VERIFY_IS_TRUE(SplitterBetween({ false, false }, 1));
        VERIFY_IS_TRUE(SplitterBetween({}, 1));
    }
};
