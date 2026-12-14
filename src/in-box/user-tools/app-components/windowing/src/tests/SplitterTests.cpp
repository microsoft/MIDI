// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for splitters between docked groups, and the room groups and splits need (Splitters.h).

#include "pch.h"

#include "Appearance.h"
#include "Splitters.h"

#include <cmath>
#include <limits>
#include <map>

using namespace docking;

namespace
{
    std::unique_ptr<Node> Group(_In_ NodeId id)
    {
        auto node = std::make_unique<Node>();
        node->id = id;
        node->isGroup = true;
        return node;
    }

    std::unique_ptr<Node> Split(_In_ NodeId id, _In_ Orientation orientation, _In_ std::vector<std::unique_ptr<Node>> children)
    {
        auto node = std::make_unique<Node>();
        node->id = id;
        node->isGroup = false;
        node->orientation = orientation;
        node->weights.assign(children.size(), 1.0);
        node->children = std::move(children);
        return node;
    }

    std::vector<std::unique_ptr<Node>> Children(_In_ std::unique_ptr<Node> first, _In_ std::unique_ptr<Node> second)
    {
        std::vector<std::unique_ptr<Node>> children;
        children.push_back(std::move(first));
        children.push_back(std::move(second));
        return children;
    }
}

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

    TEST_METHOD(NoContentMinimumKeepsTheGenericMinimum)
    {
        // A pane without contentMinHeight: the group needs what it did before.
        VERIFY_ARE_EQUAL(60.0, GroupMinimumHeight(60, 22, {}));
        VERIFY_ARE_EQUAL(88.0, GroupMinimumHeight(88, 40, {}));

        // Unusable values count as none.
        double const nan = std::numeric_limits<double>::quiet_NaN();
        double const infinity = std::numeric_limits<double>::infinity();
        VERIFY_IS_FALSE(UsableContentMinimum(nan));
        VERIFY_IS_FALSE(UsableContentMinimum(infinity));
        VERIFY_IS_FALSE(UsableContentMinimum(-1));
        VERIFY_IS_TRUE(UsableContentMinimum(0));
        VERIFY_ARE_EQUAL(60.0, GroupMinimumHeight(60, 22, { nan, infinity, -infinity, -1 }));

        // Content that needs less than the generic minimum doesn't lower it.
        VERIFY_ARE_EQUAL(88.0, GroupMinimumHeight(88, 40, { 10 }));
        VERIFY_ARE_EQUAL(60.0, GroupMinimumHeight(60, 22, { 0 }));
    }

    TEST_METHOD(TabRowCountsOnceAndTheLargestTabWins)
    {
        // Three tabs under a 22 epx tab row: the row once, plus the tallest content.
        VERIFY_ARE_EQUAL(168.0, GroupMinimumHeight(60, 22, { 100, 146, 40 }));

        // A headerless pane alone shows no tab row.
        VERIFY_ARE_EQUAL(146.0, GroupMinimumHeight(60, 0, { 146 }));

        // An unusable tab doesn't hide a usable one.
        VERIFY_ARE_EQUAL(122.0, GroupMinimumHeight(60, 22, { std::numeric_limits<double>::quiet_NaN(), 100 }));
    }

    TEST_METHOD(NestedHeightsAddAlongAndTakeTheLargestAcross)
    {
        // Top: a group (1). Below it, side by side: an editor group (3) and another group (4).
        auto root = Split(10, Orientation::Vertical, Children(Group(1), Split(11, Orientation::Horizontal, Children(Group(3), Group(4)))));
        std::map<NodeId, double> heights{ { 1, 100 }, { 3, 168 }, { 4, 60 } };
        auto groupMinimum = [&](Node const& group, bool vertical) { return vertical ? heights.at(group.id) : 60.0; };

        // Down the column: 100, the gap, and the taller of the two side by side.
        VERIFY_ARE_EQUAL(272.0, NodeMinimum(*root, true, 4, groupMinimum));
        VERIFY_ARE_EQUAL(168.0, NodeMinimum(*root->children[1], true, 4, groupMinimum));

        // Across: the side-by-side pair and its gap; no gap at all still counts 1.
        VERIFY_ARE_EQUAL(124.0, NodeMinimum(*root, false, 4, groupMinimum));
        VERIFY_ARE_EQUAL(121.0, NodeMinimum(*root, false, 0, groupMinimum));
    }

    TEST_METHOD(ANewMeasurementChangesItsSplits)
    {
        auto root = Split(10, Orientation::Vertical, Children(Group(1), Group(2)));
        double editor = 146;
        auto groupMinimum = [&](Node const& group, bool vertical)
        {
            return vertical ? (group.id == 2 ? GroupMinimumHeight(60, 22, { editor }) : 60.0) : 60.0;
        };

        VERIFY_ARE_EQUAL(232.0, NodeMinimum(*root, true, 4, groupMinimum)); // 60 + 4 + 22 + 146

        // The editor's rows wrapped: 30 epx taller.
        editor = 176;
        VERIFY_ARE_EQUAL(262.0, NodeMinimum(*root, true, 4, groupMinimum));

        // And back: its own minimum again, never under the generic one.
        editor = 0;
        VERIFY_ARE_EQUAL(124.0, NodeMinimum(*root, true, 4, groupMinimum));
    }

    TEST_METHOD(AnUndersizedHostShrinksTheMinimumsTogether)
    {
        // Room for both minimums: the editor keeps its 168 and the other takes the rest.
        auto rows = ResolveSplit({ 1, 1 }, { 60, 168 }, 400);
        VERIFY_ARE_EQUAL(200.0, rows[0]);
        VERIFY_ARE_EQUAL(200.0, rows[1]);
        rows = ResolveSplit({ 3, 1 }, { 60, 168 }, 400);
        VERIFY_ARE_EQUAL(232.0, rows[0]);
        VERIFY_ARE_EQUAL(168.0, rows[1]);

        // Not enough room: each gets its share of its minimum, and nothing grows past the room.
        rows = ResolveSplit({ 1, 1 }, { 60, 180 }, 120);
        VERIFY_ARE_EQUAL(30.0, rows[0]);
        VERIFY_ARE_EQUAL(90.0, rows[1]);
        VERIFY_IS_TRUE(std::abs(rows[0] + rows[1] - 120.0) < 1e-9);
    }

    TEST_METHOD(HugeMinimumsStayFiniteNumbers)
    {
        // The accepted range ends at MaxContentMinimumHeight; past it is unusable, like infinity.
        VERIFY_IS_TRUE(UsableContentMinimum(MaxContentMinimumHeight));
        VERIFY_IS_FALSE(UsableContentMinimum(MaxContentMinimumHeight + 1));
        VERIFY_IS_FALSE(UsableContentMinimum(std::numeric_limits<double>::max()));
        VERIFY_ARE_EQUAL(60.0, GroupMinimumHeight(60, 22, { std::numeric_limits<double>::max() }));
        VERIFY_ARE_EQUAL(22.0 + MaxContentMinimumHeight, GroupMinimumHeight(60, 22, { MaxContentMinimumHeight }));

        // Whatever a group gives, a split's minimum is a number no more than MaxNodeMinimum, even
        // when its children's add up past what a double holds.
        auto root = Split(10, Orientation::Vertical, Children(Group(1), Group(2)));
        double const huge = std::numeric_limits<double>::max();
        auto groupMinimum = [&](Node const&, bool) { return huge; };
        VERIFY_ARE_EQUAL(MaxNodeMinimum, NodeMinimum(*root, true, 4, groupMinimum));
        VERIFY_ARE_EQUAL(MaxNodeMinimum, NodeMinimum(*root, false, 4, groupMinimum));

        auto notANumber = [](Node const&, bool) { return std::numeric_limits<double>::quiet_NaN(); };
        VERIFY_ARE_EQUAL(MaxNodeMinimum, NodeMinimum(*root, true, 4, notANumber));
        VERIFY_ARE_EQUAL(MaxNodeMinimum, NodeMinimum(*root, true, std::numeric_limits<double>::infinity(), [](Node const&, bool) { return 60.0; }));

        // Then the split's rows are finite numbers that fill the room.
        auto rows = ResolveSplit({ 1, 1 }, { MaxNodeMinimum, MaxNodeMinimum }, 500);
        VERIFY_IS_TRUE(std::isfinite(rows[0]) && std::isfinite(rows[1]));
        VERIFY_IS_TRUE(std::abs(rows[0] + rows[1] - 500.0) < 1e-6);
    }

    TEST_METHOD(ManyAsksComeToOneReading)
    {
        ContentRefitRequest request;
        VERIFY_IS_FALSE(request.Waiting());
        VERIFY_IS_FALSE(request.Take(false));

        VERIFY_IS_TRUE(request.Ask() == ContentRefitRequest::Asked::Waiting);
        VERIFY_IS_TRUE(request.Ask() == ContentRefitRequest::Asked::Waiting);
        VERIFY_IS_TRUE(request.Take(false));
        VERIFY_IS_FALSE(request.Waiting());
        VERIFY_IS_FALSE(request.Take(false));
    }

    TEST_METHOD(AReadingWaitsForTheRebuild)
    {
        ContentRefitRequest request;
        request.Ask();

        // While a rebuild runs it isn't taken, and it's still waiting for the check at its end.
        VERIFY_IS_FALSE(request.Take(true));
        VERIFY_IS_FALSE(request.Take(true));
        VERIFY_IS_TRUE(request.Waiting());
        VERIFY_IS_TRUE(request.Take(false));
    }

    TEST_METHOD(AskingWhileReadingAsksForNothing)
    {
        ContentRefitRequest request;
        request.Ask();
        VERIFY_IS_TRUE(request.Take(false));

        {
            // contentMinHeight notifying while it's read: no second reading, so no loop.
            auto reading = request.Read();
            auto nested = request.Read();
            VERIFY_IS_TRUE(request.InReading());
            VERIFY_IS_TRUE(request.Ask() == ContentRefitRequest::Asked::WhileReading);
        }

        VERIFY_IS_FALSE(request.InReading());
        VERIFY_IS_FALSE(request.Waiting());
        VERIFY_IS_FALSE(request.Take(false));

        // After the reading, a real change asks again.
        VERIFY_IS_TRUE(request.Ask() == ContentRefitRequest::Asked::Waiting);
        VERIFY_IS_TRUE(request.Take(false));
    }
};
