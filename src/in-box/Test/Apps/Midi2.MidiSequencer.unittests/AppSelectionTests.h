// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// What's selected and which clip the editor shows (AppSelection.h): finding the selection again by
// placement id after undo and redo move it, a song switch, and the editor following its clip to
// another track.
class AppSelectionTests : public WEX::TestClass<AppSelectionTests>
{
public:

    BEGIN_TEST_CLASS(AppSelectionTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheOthersCountOnlyWithTheClipTheyWerePickedWith);
    TEST_METHOD(ClearForgetsTheCtrlSelectionAndTheSlot);
    TEST_METHOD(SnapshotNamesPlacementsByIdMainFirst);
    TEST_METHOD(ResolveFindsPlacementsThatMovedInTheirTrack);
    TEST_METHOD(ResolveFollowsAPlacementToAnotherTrack);
    TEST_METHOD(ResolveDropsWhatsGoneAndPicksTheNextMain);
    TEST_METHOD(ResolveInAnotherSongKeepsNothing);
    TEST_METHOD(TheEditorFollowsItsClipToAnotherTrack);
    TEST_METHOD(TheEditorStaysWhileItsClipIsStillOnItsTrack);
    TEST_METHOD(TheEditorStaysWhenItsPlacementsAreGone);
    TEST_METHOD(ARejectedEditRestoresThePrimaryMultipleAndEditorContext);
    TEST_METHOD(RestoringAnEditUsesIdsWithoutChoosingALinkedReplacement);
};
