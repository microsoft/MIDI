// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Chords on the clipboard: Set Chord Name messages in a MIDI 2.0 Clip File and chord names as
// text, each written and read back, data that isn't what it claims to be, and the edits several
// selected chords need (delete, move, and paste over what's there).
class ChordClipboardTests : public WEX::TestClass<ChordClipboardTests>
{
public:

    BEGIN_TEST_CLASS(ChordClipboardTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EveryChordTypeSurvivesTheClipFile);
    TEST_METHOD(TheClipFileHasSetChordNameAndClearChord);
    TEST_METHOD(AClipFileFromAnotherAppIsScaledAndApproximated);
    TEST_METHOD(TheTextIsChordNamesABarEach);
    TEST_METHOD(BadDataIsRejectedOrCutShort);
    TEST_METHOD(APasteReplacesTheTimeItCovers);
    TEST_METHOD(SeveralChordsAreDeletedAndMovedTogether);
};
