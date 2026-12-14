// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The response curve: the shared curve engine (points, bends, handles, the starting shapes and the
// editing rules) and the Patchbay step that runs a curve on velocity, controllers and pressure.
class ResponseCurveTests : public WEX::TestClass<ResponseCurveTests>
{
public:

    BEGIN_TEST_CLASS(ResponseCurveTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    // ---- the curve ----
    TEST_METHOD(AStraightCurveGivesBackItsInput);
    TEST_METHOD(HeavierAndLighterTouchAreExact);
    TEST_METHOD(SmoothPointsNeverGoPastTheirNeighbors);
    TEST_METHOD(AnyListOfPointsIsRepaired);
    TEST_METHOD(EditingKeepsACurveValid);
    TEST_METHOD(SwitchingToHandlesKeepsTheShape);
    TEST_METHOD(HandlesStayBetweenTheirNeighbors);
    TEST_METHOD(TheSevenBitTableMatchesTheCurve);
    TEST_METHOD(EveryStartingShapeIsAnOrdinaryCurve);

    // ---- the step ----
    TEST_METHOD(VelocityFollowsTheMidi1Rules);
    TEST_METHOD(AMidi2VelocityCanReachZero);
    TEST_METHOD(ControllersAreShapedAtTheirOwnSize);
    TEST_METHOD(PressureZeroStaysZero);
    TEST_METHOD(OnlyTheChosenKindOfMessageIsTouched);
    TEST_METHOD(TheFirstCurveThatCoversAMessageIsUsed);
    TEST_METHOD(ACompiledStepGivesTheSameAnswers);
    TEST_METHOD(AResponseCurveRunsInARoutedPatch);

    // ---- the file ----
    TEST_METHOD(CurveSettingsSurviveTheFile);
    TEST_METHOD(BadValuesInTheFileFallBack);
    TEST_METHOD(AFileWrittenTheWayTheGuideSaysReads);
};
