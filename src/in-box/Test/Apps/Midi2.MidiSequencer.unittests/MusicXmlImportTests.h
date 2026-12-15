// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// MusicXML import: pitches, divisions, chords and voices, ties and grace notes, tempo, meter and
// keys, chord symbols, lyrics, repeats and jumps, transposing instruments, MIDI instruments, the
// file forms (DOCTYPE, UTF-16, score-timewise, compressed .mxl) and files that are damaged or too
// big. The scores are small ones written for these tests.
class MusicXmlImportTests : public WEX::TestClass<MusicXmlImportTests>
{
public:

    BEGIN_TEST_CLASS(MusicXmlImportTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(PitchesAndDivisionsBecomeNotes);
    TEST_METHOD(ChordsBackupAndForwardPlaceVoices);
    TEST_METHOD(TiesJoinAcrossBarLinesAndGraceNotesComeFirst);
    TEST_METHOD(TempoMeterAndKeyChanges);
    TEST_METHOD(ChordSymbolsMapToChordTypes);
    TEST_METHOD(TagDirectionsFollowThePlayedScore);
    TEST_METHOD(RehearsalOnlyScoreUsesRemainingTagRoom);
    TEST_METHOD(LyricsBecomeSyllables);
    TEST_METHOD(OtherLanguagesBecomeLyricStreams);
    TEST_METHOD(RepeatsEndingsAndJumpsAreWrittenOut);
    TEST_METHOD(TransposingPartsSoundAsWritten);
    TEST_METHOD(MidiInstrumentsSetChannelAndSound);
    TEST_METHOD(DoctypeTimewiseUtf16AndCompressedFilesAreRead);
    TEST_METHOD(BadAndHugeFilesAreRejectedOrCapped);
};
