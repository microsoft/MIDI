// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Timing for drum patterns (design section 39): lane push and pull, swing for each lane and on a
// grid, flams and drags, ratchets that speed up or slow down, grooves (built in, or from another
// clip) and lanes with a step size of their own. Each plays the same way every time, small
// playback windows play exactly what one big window does, and the settings survive a save.
class PatternTimingTests : public WEX::TestClass<PatternTimingTests>
{
public:

    BEGIN_TEST_CLASS(PatternTimingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(LanePushMovesTheWholeLane);
    TEST_METHOD(RatchetsSpeedUpAndSlowDown);
    TEST_METHOD(FlamsAndDragsPlayBeforeTheStep);
    TEST_METHOD(SwingForEachLaneAndOnAGrid);
    TEST_METHOD(GroovesMoveTheHitsTheyMatch);
    TEST_METHOD(LanesWithTheirOwnStepSize);
    TEST_METHOD(SmallWindowsPlayWhatOneWindowPlays);
    TEST_METHOD(SettingsRoundTrip);
};
