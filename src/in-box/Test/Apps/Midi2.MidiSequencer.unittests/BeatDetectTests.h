// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Detect beat and insert tempo (BeatDetect.h, #1379), and the shared beat finder (BeatFinder.h).
class BeatDetectTests : public WEX::TestClass<BeatDetectTests>
{
public:

    BEGIN_TEST_CLASS(BeatDetectTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(NotesPlayedTogetherAreOneOnset);
    TEST_METHOD(ASteadyPartIsFoundNearTheGuess);
    TEST_METHOD(MissingBeatsAndOffBeatNotesDontLoseTheBeat);
    TEST_METHOD(BeatsGiveTempoChangesThatMergeAndStayUnderTheCap);
    TEST_METHOD(ASteadyPartLandsOnTheBeatsAndKeepsItsTime);
    TEST_METHOD(AnAcceleratingPartLandsOnTheBeats);
    TEST_METHOD(OtherTracksKeepTheirBeatsOrTheirTime);
    TEST_METHOD(SharedAndLoopingClipsAreRefused);
};
