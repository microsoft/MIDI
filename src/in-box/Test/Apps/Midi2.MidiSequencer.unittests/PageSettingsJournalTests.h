// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Studio setup and Clock and sync's choices as Edit > Undo steps (PageSettingsJournal.h), and the
// text each choice is kept as in the journal.
class PageSettingsJournalTests : public WEX::TestClass<PageSettingsJournalTests>
{
public:

    BEGIN_TEST_CLASS(PageSettingsJournalTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EachChangeIsOneStepUndoAndRedoKeepItAgain);
    TEST_METHOD(WhatsRecordedIsWhatsKept);
    TEST_METHOD(AChoiceChangedSinceIsStale);
    TEST_METHOD(OtherSettingsGoToTheNextTarget);
    TEST_METHOD(AFailedChangePutsTheChoiceBack);
    TEST_METHOD(TextItCantReadChangesNothing);
    TEST_METHOD(AChangeDuringAChangeIsRefused);
    TEST_METHOD(FieldsKeepAnyText);
    TEST_METHOD(ClockChoicesReadBackAsWritten);
    TEST_METHOD(StudioChoicesReadBackAsWritten);
};
