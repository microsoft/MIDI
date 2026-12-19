// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The chord suggestion rules shared by Windows MIDI Sequencer's Chords window and the Windows
// MIDI Multitool (midi-app-shared\ChordSuggest.h). The Sequencer's HarmonySuggestTests check the
// next-chord rules they had before moving here.
class ChordSuggestTests : public WEX::TestClass<ChordSuggestTests>
{
public:

    BEGIN_TEST_CLASS(ChordSuggestTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(FunctionsFollowScaleDegrees);
    TEST_METHOD(ChordsFromOutsideTheKeyDoTheirJob);
    TEST_METHOD(CommonTonesCountTheBass);
    TEST_METHOD(EachRowMatchesTheDesign);
    TEST_METHOD(ReasonsAfterTheTwoChord);
    TEST_METHOD(DominantsResolveAndPhrasesEndWithACadence);
    TEST_METHOD(SeventhsNeverRepeatTheChordBefore);
    TEST_METHOD(BoldWithNoChordAfterLeadsHome);
    TEST_METHOD(VariationsOfATriadAndASlashChord);
    TEST_METHOD(ProgressionsThatFitTheChordsSoFar);
    TEST_METHOD(CirclePlacesGoByFifths);
};
