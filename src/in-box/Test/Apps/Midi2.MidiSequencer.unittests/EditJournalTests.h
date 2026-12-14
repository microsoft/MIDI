// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// One list of song steps and Settings changes for Edit > Undo and Redo (EditJournal.h), and the
// UndoStack handles it points at.
class EditJournalTests : public WEX::TestClass<EditJournalTests>
{
public:

    BEGIN_TEST_CLASS(EditJournalTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(StepHandlesGoUpAndAreNeverUsedAgain);
    TEST_METHOD(ARefusedCommitRecordsNothing);
    TEST_METHOD(SongStepsAreUndoneThroughTheStack);
    TEST_METHOD(SongAndSettingsEntriesShareOneOrder);
    TEST_METHOD(ANewSettingClearsSongRedo);
    TEST_METHOD(ANewSongStepClearsSettingsRedo);
    TEST_METHOD(ASettingChangedElsewhereIsStaleAndRemoved);
    TEST_METHOD(AFailedSettingKeepsItsEntry);
    TEST_METHOD(UndoingASettingThatCommitsASongStepKeepsTheirOrder);
    TEST_METHOD(RedoingASettingThatCommitsASongStepKeepsTheirOrder);
    TEST_METHOD(StepsTheStackForgetsLeaveTheJournal);
    TEST_METHOD(WaitingEditsAreUndoneFirst);
    TEST_METHOD(ASongSwitchKeepsSettingsEntries);
    TEST_METHOD(NothingToUndoIsNotAvailable);
    TEST_METHOD(PendingEditsEnableUndoAndDisableRedo);
};
