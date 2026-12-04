// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The Block chords generator and the transpose it shares with the Strum (Pete, November 27 2026):
// each choice of what to play on a plain chord and a slash chord, voicings, transposing by octaves
// with notes kept in range, the same notes in any windows, hits where the rhythm says, following
// the Key and chords row and another track, Make notes, and the file.
class BlockChordsTests : public WEX::TestClass<BlockChordsTests>
{
public:

    BEGIN_TEST_CLASS(BlockChordsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(WhatToPlayOnAChordAndASlashChord);
    TEST_METHOD(VoicingsStackTheChord);
    TEST_METHOD(TransposeKeepsNotesInRange);
    TEST_METHOD(RandomAndEachInTurnRepeat);
    TEST_METHOD(RhythmHitsWhereItShould);
    TEST_METHOD(NoteLengthAndHold);
    TEST_METHOD(FollowsEditsToTheChordRow);
    TEST_METHOD(FollowsAnotherTrack);
    TEST_METHOD(MakeNotesBakesTheChords);
    TEST_METHOD(SettingsRoundTrip);
    TEST_METHOD(StrumTransposes);
    TEST_METHOD(KnowsWhenThereAreNoChords);
    TEST_METHOD(OctaveBounceStartsEachChordLow);
};
