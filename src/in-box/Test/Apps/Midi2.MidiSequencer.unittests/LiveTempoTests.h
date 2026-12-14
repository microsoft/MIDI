// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Tempo to…, Back to song tempo, Half tempo and Double tempo (design section 77), and the playback
// speed, which is the same scale at any percent.
class LiveTempoTests : public WEX::TestClass<LiveTempoTests>
{
public:

    BEGIN_TEST_CLASS(LiveTempoTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ARampReplacesTheSongsTempoAndHolds);
    TEST_METHOD(AChangeOfScaleInsideASongRampLeavesWhatCameBefore);
    TEST_METHOD(ARampCarriesOnAfterTheLoopGoesRound);
    TEST_METHOD(AJumpAndBackToSongTempoKeepWhereTheRampGot);
    TEST_METHOD(WritingARampReplacesThePointsInsideIt);
    TEST_METHOD(RampLengthCountsBarsInTheMeter);
    TEST_METHOD(DoubleTempoStartsAtTheNextBeatAndTheClockFollows);
    TEST_METHOD(TempoToRampsFromTheNextBarAndHolds);
    TEST_METHOD(ARecordedPerformanceKeepsTheTempoAsPlayed);
    TEST_METHOD(ARampGoesRoundTheLoopAndNoNoteIsLeftOn);
    TEST_METHOD(ASceneThenCountsBarsAtDoubleTempo);
    TEST_METHOD(SpeedStepsSnapAndStayInRange);
    TEST_METHOD(AnySpeedStartsAtTheNextBeatAndWhatWasSentStays);
    TEST_METHOD(SpeedKeepsTheClockAndThePositionInStepWithTheSong);
    TEST_METHOD(SpeedStaysThroughStopAndFollowingSwitchesItOff);
    TEST_METHOD(SpeedGoesRoundALoopAndAPerformanceRecordsIt);
    TEST_METHOD(TimeCodeKeepsCountingWallTimeAtAnySpeed);
};
