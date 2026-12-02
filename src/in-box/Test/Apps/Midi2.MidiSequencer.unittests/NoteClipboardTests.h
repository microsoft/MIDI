// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Notes on the clipboard: the MIDI 2.0 Clip File, Standard MIDI File and UMP word text forms, each
// written and read back, and what happens to data that isn't what it claims to be.
class NoteClipboardTests : public WEX::TestClass<NoteClipboardTests>
{
public:

    BEGIN_TEST_CLASS(NoteClipboardTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheClipFileKeepsEveryMidi2NoteField);
    TEST_METHOD(TheClipFileStartsAtTheFirstNoteWithItsTempoAndMeter);
    TEST_METHOD(AClipFileFromAnotherAppIsScaledAndUpgraded);
    TEST_METHOD(TheStandardMidiFileIsFormatZeroWithScaledVelocity);
    TEST_METHOD(TheTextIsUmpWordsOneAStep);
    TEST_METHOD(BadDataIsRejectedOrCutShort);
    TEST_METHOD(PastedNotesLandAtThePastePoint);
};
