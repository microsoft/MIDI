// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The piano roll's view: fitting, the zoom a long clip opens at, zooming about a point, turning
// the page after the playhead, and the note rows' height.
class RollViewTests : public WEX::TestClass<RollViewTests>
{
public:

    BEGIN_TEST_CLASS(RollViewTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(FittingShowsTheWholeClip);
    TEST_METHOD(ALongClipOpensReadableAtThePlayheadOrFirstNote);
    TEST_METHOD(TheViewStaysInsideItsLimits);
    TEST_METHOD(ZoomKeepsTheAnchorWhereItWas);
    TEST_METHOD(KeysZoomAboutThePlayheadOrTheMiddle);
    TEST_METHOD(FollowTurnsThePageOnlyWhenThePlayheadLeaves);
    TEST_METHOD(TheZoomSliderRoundTrips);
    TEST_METHOD(RowsZoomAboutTheAnchorAndStayInRange);
    TEST_METHOD(NoteEdgeZonesNeverMeet);
};
