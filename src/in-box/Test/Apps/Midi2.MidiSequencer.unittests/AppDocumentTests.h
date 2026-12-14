// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The open song and what goes with it (AppDocument.h): the check every recorded edit goes
// through, song switches, and when a save asks for a name or happens by itself.
class AppDocumentTests : public WEX::TestClass<AppDocumentTests>
{
public:

    BEGIN_TEST_CLASS(AppDocumentTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(AnEditThatLeavesAPlacementWithoutAnIdIsRefused);
    TEST_METHOD(AnEditThatRepeatsAnIdIsRefused);
    TEST_METHOD(ARefusedEditKeepsTheHistoryItHad);
    TEST_METHOD(ARefusedEditLeavesBothPendingHooksAndRedoUntouched);
    TEST_METHOD(NewPlacementsKeepTheirIdsThroughUndoAndRedo);
    TEST_METHOD(AnEditThatAddsNoPlacementsChangesNoIds);
    TEST_METHOD(ARefusalReportsFailedWithItsReason);
    TEST_METHOD(ReplaceGivesANewDocumentWithIds);
    TEST_METHOD(ReplaceKeepsSettingsEntriesOnly);
    TEST_METHOD(SaveAsksForANameWhenItHasTo);
    TEST_METHOD(ASongFromANewerVersionNeverSavesByItself);
    TEST_METHOD(PendingSaveCompletesOnlyForTheWrittenCleanSong);
    TEST_METHOD(PendingSaveAsWaitsForItsOwnWrite);
    TEST_METHOD(ClosingResolvesEveryPendingSave);
};
