// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The Preview tool (#1377): which notes sound at a tick in a clip and across the song, and the
// list of notes a preview started, so each one is stopped.
class PreviewVoicesTests : public WEX::TestClass<PreviewVoicesTests>
{
public:

    BEGIN_TEST_CLASS(PreviewVoicesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ClipNotesSoundFromTheirStartUntilTheirEnd);
    TEST_METHOD(LoopingClipsGoRoundAndCutNotesAtTheirEnd);
    TEST_METHOD(PlacementsPlayTheirClipAtTheirPlace);
    TEST_METHOD(TheSongLeavesOutWhatPlaybackLeavesOut);
    TEST_METHOD(VoicesTakeTheDestinationChannelAndAreCapped);
    TEST_METHOD(MovingStopsOnlyTheNotesThatAreGone);
    TEST_METHOD(StopAllEndsEveryNoteEvenWhenSendingFails);
};
