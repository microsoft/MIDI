// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Humanize on patterns and generators (design section 38): off changes nothing, on moves notes no
// further than it says and never out of the pass, the same way every time, less on the beat, and
// playback in small windows plays exactly what one big window does.
class HumanizeTests : public WEX::TestClass<HumanizeTests>
{
public:

    BEGIN_TEST_CLASS(HumanizeTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OffLeavesNotesOnTheGrid);
    TEST_METHOD(MovesWithinTheAmount);
    TEST_METHOD(SameEveryTimeAndEachPassWhenAsked);
    TEST_METHOD(TighterOnTheBeat);
    TEST_METHOD(SmallWindowsPlayWhatOneWindowPlays);
    TEST_METHOD(SettingsRoundTrip);
};
