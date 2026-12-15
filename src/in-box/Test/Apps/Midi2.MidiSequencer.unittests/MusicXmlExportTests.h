// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// MusicXML export: the header and parts, exact timing with ties, voices for overlapping notes,
// meter, tempo ramps, keys and spelling, low parts written an octave up, drums on every note
// number, the notation override, lyrics, chord symbols and their kinds, what's counted as left
// out, and that the sequence is never changed. Each score is read back with the app's own import,
// and with MIDI_SEQUENCER_MUSICXML_FIXTURES set to a folder, saved there with what it should hold,
// so a separate MusicXML reader can check the same files.
class MusicXmlExportTests : public WEX::TestClass<MusicXmlExportTests>
{
public:

    BEGIN_TEST_CLASS(MusicXmlExportTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(HeaderAndPartsAreTheSameEveryTime);
    TEST_METHOD(TimingIsExactWithTiesAndDurations);
    TEST_METHOD(OverlappingNotesGoInVoices);
    TEST_METHOD(MeterChangesStartMeasures);
    TEST_METHOD(TempoRampsBecomeHiddenSteps);
    TEST_METHOD(TempoRampsPastTheBudgetJump);
    TEST_METHOD(KeysAndModes);
    TEST_METHOD(PitchesAreSpelledInTheKey);
    TEST_METHOD(LowPartsAreWrittenAnOctaveUp);
    TEST_METHOD(DrumsKeepEveryNoteNumber);
    TEST_METHOD(NotationOverrideChoosesTheStaff);
    TEST_METHOD(ExportedTagsMergeIntoTheSongAndUndo);
    TEST_METHOD(LyricsGoOnTheSingingPart);
    TEST_METHOD(EveryLyricStreamCanBeWritten);
    TEST_METHOD(ChordSymbolsGoOnTheLyricsOrFirstPart);
    TEST_METHOD(ChordKindsMatchTheSpecification);
    TEST_METHOD(LeftOutMaterialIsCounted);
    TEST_METHOD(UnwritableCharactersAreCounted);
    TEST_METHOD(EmptySequenceHasOnePart);
};
