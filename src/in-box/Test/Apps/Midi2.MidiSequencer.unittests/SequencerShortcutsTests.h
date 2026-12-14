// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class SequencerShortcutsTests : public WEX::TestClass<SequencerShortcutsTests>
{
public:
    BEGIN_TEST_CLASS(SequencerShortcutsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(DocumentedKeysParseAndAreUnique);
    TEST_METHOD(ParityMatchesTheMappedDefaults);
    TEST_METHOD(WindowKeysMatchTheDockingDefaults);
    TEST_METHOD(ParityFindsEveryKindOfMismatch);
    TEST_METHOD(NotesFollowTheKeyRouting);
    TEST_METHOD(ConflictsKeepOnlyTheConflictNotes);
    TEST_METHOD(ViewKeepsTheSetlistKeysAndRefusesConflicts);
    TEST_METHOD(AssignmentTakesExactKeysFromOverlappingCommands);
    TEST_METHOD(LoadedOverridesTakeExactDefaults);
    TEST_METHOD(LoadedOverridesKeepUserAndPrefixConflicts);
    TEST_METHOD(StockSequencerAndDockingDefaultsDoNotConflict);
    TEST_METHOD(StatusBarKeysMatchTheWholePendingShortcut);
    TEST_METHOD(StatusBarFocusKeysFollowTheirCommands);
    TEST_METHOD(PaneMenuKeysOpenTheirMenusFromABox);
    TEST_METHOD(BoxesAndPartsKeepEveryOtherKey);
    TEST_METHOD(PaneMenuKeysFollowSavedChangesAndOtherCommands);
    TEST_METHOD(NativeBoxAltKeysStayWithTheBoxEvenWhenSaved);
    TEST_METHOD(StoreRoundTripsAndResets);
    TEST_METHOD(StoreKeepsAnUnreadableFile);
    TEST_METHOD(StoreKeepsAFileItCantCheck);
    TEST_METHOD(ShortcutsTabIsAllOrNothing);
};
