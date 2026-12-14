// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The song switch (SongSwitch.h): whether an open that has finished reading its file may still
// replace the song, and the notice sent once it has.
class SongSwitchTests : public WEX::TestClass<SongSwitchTests>
{
public:

    BEGIN_TEST_CLASS(SongSwitchTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheLatestOpenGoesAhead);
    TEST_METHOD(AnEarlierOpenIsSupersededByALaterOne);
    TEST_METHOD(AnotherSongOpenedMeanwhileMakesItStale);
    TEST_METHOD(EditsMadeWhileTheFileWasReadAreKept);
    TEST_METHOD(UnfinishedEventListEditVetoesTransition);
    TEST_METHOD(UnfinishedMixerEditVetoesTransition);
    TEST_METHOD(PendingEditsFinishBeforeTheReplacementDecision);
    TEST_METHOD(CleanSongAndApprovedCloseStillRefuseUnresolvedDrafts);
    TEST_METHOD(CloseReadsDirtyAfterFinishingDrafts);
    TEST_METHOD(PostedDiscardApprovalDoesNotCoverANewerEditOrSong);
    TEST_METHOD(EveryHandlerIsToldInOrder);
    TEST_METHOD(AHandlerThatThrowsDoesNotStopTheOthers);
    TEST_METHOD(AHandlerRemovedMeanwhileIsNotCalled);
    TEST_METHOD(AHandlerCanRemoveItself);
    TEST_METHOD(AHandlerAddedMeanwhileWaitsForTheNextSwitch);
};
