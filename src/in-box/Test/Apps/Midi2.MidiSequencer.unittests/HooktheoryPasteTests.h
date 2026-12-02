// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Pasting the JSON text Hooktheory puts on the clipboard: both of its layouts, melody notes from
// scale degrees, every chord feature it can send, borrowed scales and secondary chords, keys and
// modes, text that isn't what it claims to be, and placing pasted keys on the row. The samples
// are small made-up songs.
class HooktheoryPasteTests : public WEX::TestClass<HooktheoryPasteTests>
{
public:

    BEGIN_TEST_CLASS(HooktheoryPasteTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheMelodyBecomesNotesInTheKey);
    TEST_METHOD(BothLayoutsReadTheSameSecondaryChord);
    TEST_METHOD(EveryChordFeatureMapsToAChordType);
    TEST_METHOD(BorrowedScalesChangeTheChords);
    TEST_METHOD(KeysAndModesBecomeKeyChanges);
    TEST_METHOD(BadTextIsRejectedOrSkipped);
    TEST_METHOD(PastedKeysReplaceTheTimeTheyCover);
};
