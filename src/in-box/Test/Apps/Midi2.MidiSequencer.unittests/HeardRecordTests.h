// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The heard record (BL05 and BL06): what each track's listener hears now, which can be behind
// what playback is rendering. A launch handed over early, the loop going round, live transpose,
// Fill, Freeze, a jump, Stop and a song handed over while playing, a ring too small, a reader
// racing the writer, and the writer never allocating. The launcher shows a launch once it's
// heard, too.
class HeardRecordTests : public WEX::TestClass<HeardRecordTests>
{
public:

    BEGIN_TEST_CLASS(HeardRecordTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ALaunchIsHeardWhenItPlaysNotWhenItsRendered);
    TEST_METHOD(TheLauncherShowsALaunchOnceItsHeard);
    TEST_METHOD(ALaunchedClipsProgressAndPassFollowWhatsHeard);
    TEST_METHOD(GoingRoundTheLoopKeepsCountingALaunchedClipsPasses);
    TEST_METHOD(ATransposeStartsANewStretchWhereItsFirstHeard);
    TEST_METHOD(FillStartsOnItsGrid);
    TEST_METHOD(AFrozenPassIsRecordedUntilItsThawed);
    TEST_METHOD(ARingTooSmallSaysUnavailableNeverAWrongStretch);
    TEST_METHOD(AJumpNeverUsesAnOlderRun);
    TEST_METHOD(StopForgetsWhatWasHeard);
    TEST_METHOD(ASongHandedOverWhilePlayingKeepsTheRecord);
    TEST_METHOD(AReaderRacingTheWriterNeverGetsATornCopy);
    TEST_METHOD(WritingNeverAllocates);
};
