// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The Strum panel's drawings (comp 10): the lane of strokes, what clicks, paint and typing do to
// the pattern, the loudness levels, the Sounds row, the neck's capo and shaded frets, and the
// strum curve's dots.
class StrumLaneTests : public WEX::TestClass<StrumLaneTests>
{
public:

    BEGIN_TEST_CLASS(StrumLaneTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ClicksCycleDownUpAndRing);
    TEST_METHOD(PaintAndTypingSetOneStepAndKeepTheLength);
    TEST_METHOD(StepsAreFoundWhereTheyAreDrawn);
    TEST_METHOD(LevelHandlesMapToPercentAndVelocity);
    TEST_METHOD(SoundsRingToTheNextStrokeOrTheNoteLength);
    TEST_METHOD(BeatNumbersAndHalfBeatsAreLabeled);
    TEST_METHOD(TheCapoAndShadedFretsFollowThePointer);
    TEST_METHOD(TheNeckShowsTheVoicedShape);
    TEST_METHOD(TheTimeDotSetsTheStrumTimeForEachBeatChoice);
    TEST_METHOD(TheLaneShowsBlockChordsHits);
};
