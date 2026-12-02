// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Slide styles for melodic patterns and New acid line (design section 52): overlapping notes,
// portamento controllers before each note on, MIDI 2.0 per-note pitch bend from the note before,
// the settings in the file, and a random acid line that's the same for the same seed.
class PatternSlideTests : public WEX::TestClass<PatternSlideTests>
{
public:

    BEGIN_TEST_CLASS(PatternSlideTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OverlapPlaysAsBefore);
    TEST_METHOD(PortamentoSendsControllersBeforeEachNoteOn);
    TEST_METHOD(PortamentoMovesWithHumanize);
    TEST_METHOD(PerNoteBendSlidesFromTheNoteBefore);
    TEST_METHOD(PerNoteBendFollowsTheTempo);
    TEST_METHOD(PerNoteBendInsideAWindow);
    TEST_METHOD(IntervalsPastTheRangeAreNotBent);
    TEST_METHOD(DrumPatternsIgnoreSlides);
    TEST_METHOD(MakeNotesKeepsTheSlides);
    TEST_METHOD(SettingsRoundTrip);
    TEST_METHOD(AcidLineIsInKeyAndRepeatable);
};
