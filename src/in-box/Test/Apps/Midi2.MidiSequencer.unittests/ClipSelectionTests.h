// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Several clips selected on the timeline (ClipSelection.h, #1375).
class ClipSelectionTests : public WEX::TestClass<ClipSelectionTests>
{
public:

    BEGIN_TEST_CLASS(ClipSelectionTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ShiftClickOnOneTrackPicksTheClipsBetween);
    TEST_METHOD(ModifiersOnlyKeepAnExistingClipSelection);
    TEST_METHOD(ShiftClickAcrossTracksPicksTheRectangle);
    TEST_METHOD(ABoxPicksTheClipsItTouches);
    TEST_METHOD(MovingSeveralClipsKeepsTheirSpacingAndRows);
    TEST_METHOD(AMoveStopsAtTheStartAndTheLastRow);
    TEST_METHOD(AMoveOntoAFolderIsRefused);
    TEST_METHOD(CopyingSeveralClipsLeavesTheOriginals);
    TEST_METHOD(DuplicatingSeveralClipsPlacesThemAfterTheLast);
    TEST_METHOD(PastedClipsKeepTheirTimeAndRowOffsets);
    TEST_METHOD(TheNearestClipIsTheOnePlayingThenTheClosest);
};
