// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Live transpose (design section 66): the arithmetic, the file, and what the engine sends.
class LiveTransposeTests : public WEX::TestClass<LiveTransposeTests>
{
public:

    BEGIN_TEST_CLASS(LiveTransposeTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(AKeySetsTheAmountFromTheNoTransposeKey);
    TEST_METHOD(NotesOutOfRangeFoldBackByOctaves);
    TEST_METHOD(OnlyMessagesThatNameANoteAreMoved);
    TEST_METHOD(AChangeTakesEffectNowAtTheNextBeatOrAtTheNextBar);
    TEST_METHOD(StaysAndWhileHeld);
    TEST_METHOD(TheSwitchesAreSavedInTheFile);
    TEST_METHOD(NoteOffsMatchTheirNoteOnsAcrossChanges);
    TEST_METHOD(NoteOffsMatchAcrossTheLoopAndStop);
    TEST_METHOD(PerNoteMessagesFollowTheirNote);
    TEST_METHOD(OnlyTracksWithTOnAreMoved);
    TEST_METHOD(StopGoesBackToNoTranspose);
    TEST_METHOD(ChordGeneratorsRevoiceInsteadOfShifting);
    TEST_METHOD(FollowKeyClipsAreMovedOnce);
};
