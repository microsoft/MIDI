// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// A scene's Then (design section 71): which scene is next, counting bars, and the engine
// launching the next scene by itself.
class SceneThenTests : public WEX::TestClass<SceneThenTests>
{
public:

    BEGIN_TEST_CLASS(SceneThenTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EachActionPicksTheRightScene);
    TEST_METHOD(BarsAreCountedAcrossMeterChanges);
    TEST_METHOD(BarsAreCountedAroundTheLoop);
    TEST_METHOD(TheLongestClipCanEndTheScene);
    TEST_METHOD(TheNextSceneStartsExactlyOnTheBar);
    TEST_METHOD(ALaunchByHandReplacesTheWaitingThen);
    TEST_METHOD(StopEndsEveryTrackAndTheCount);
    TEST_METHOD(TheScreenShowsAThenOnceItsHeard);
    TEST_METHOD(AThenThatStopsShowsOnceItsHeard);
    TEST_METHOD(ThenIsSavedAndReadBack);
};
