// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Lines, curves and LFO shapes drawn into automation lanes.
class LaneShapesTests : public WEX::TestClass<LaneShapesTests>
{
public:

    BEGIN_TEST_CLASS(LaneShapesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ALineReplacesOnlyItsSpan);
    TEST_METHOD(ACurveIsBoundedAndEndsExactly);
    TEST_METHOD(TheSpacingFollowsTheGridAndTheDestination);
    TEST_METHOD(EachWaveHasItsValuesAtKnownPhases);
    TEST_METHOD(SquareAndRandomStepsHold);
    TEST_METHOD(RandomStepsRepeatForASeed);
    TEST_METHOD(AFillAcrossATempoChangeFollowsTheBeats);
    TEST_METHOD(AFillKeepsTheLaneAroundIt);
    TEST_METHOD(ProgramLanesStep);
    TEST_METHOD(ShapesUndoInOneStep);
};
