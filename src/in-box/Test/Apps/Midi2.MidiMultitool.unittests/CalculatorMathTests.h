// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class CalculatorMathTests : public WEX::TestClass<CalculatorMathTests>
{
public:

    BEGIN_TEST_CLASS(CalculatorMathTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    // ---- tap tempo (shared with the MIDI Clock app) ----
    TEST_METHOD(TapTempoNeedsTwoTaps);
    TEST_METHOD(TapTempoAveragesEvenTaps);
    TEST_METHOD(TapTempoStartsOverAfterAPause);
    TEST_METHOD(TapTempoRoundsAndClamps);
    TEST_METHOD(TapTempoReportsHowEvenTheTapsWere);

    // ---- tempo and beats ----
    TEST_METHOD(BeatCalculatorFindsTheTempo);
    TEST_METHOD(BeatCalculatorFindsTheLengthAndTheBars);
    TEST_METHOD(BeatsFollowTheMetersBottomNumber);
    TEST_METHOD(RejectsMetersAndTemposOutOfRange);
    TEST_METHOD(NoteLengthsAt120);
    TEST_METHOD(NoteLengthsAsHertzAndSamples);
    TEST_METHOD(TempoChangeGivesSpeedLengthAndPitch);

    // ---- notes and pitch ----
    TEST_METHOD(MiddleCIsC3LikeTheApi);
    TEST_METHOD(MiddleCCanBeAnotherOctave);
    TEST_METHOD(ParsesNotesWithTheChosenMiddleC);
    TEST_METHOD(EqualTemperamentFrequencies);
    TEST_METHOD(FrequencyToNearestNote);
    TEST_METHOD(EveryTemperamentKeepsTheReferenceNote);
    TEST_METHOD(JustIntonationHasPureThirdsAndFifths);
    TEST_METHOD(MeantoneHasPureMajorThirds);
    TEST_METHOD(PythagoreanAndWerckmeisterTables);
    TEST_METHOD(IntervalsBetweenNotes);

    // ---- MIDI 2.0 values ----
    TEST_METHOD(MinCenterMaxMatchesTheSpecTables);
    TEST_METHOD(MinCenterMaxDownscaleCutsBits);
    TEST_METHOD(ZeroExtensionMatchesTheSpecTables);
    TEST_METHOD(Pitch79AndPitch725);
    TEST_METHOD(Pitch79WidensTo725WithZeros);
    TEST_METHOD(PitchBendInBothProtocols);
    TEST_METHOD(BendRangeAsRpnData);
    TEST_METHOD(UmpTiming);
    TEST_METHOD(ManufacturerIds);
    TEST_METHOD(EveryUmpLayoutFillsItsWordsExactly);

    // ---- Windows time values ----
    TEST_METHOD(FileTimeToOtherFormats);
    TEST_METHOD(TimestampsToSecondsKeepTheirDigits);
    TEST_METHOD(TimestampsAndClockTime);
    TEST_METHOD(SplitsSecondsIntoHoursAndMinutes);

    // ---- timecode and samples ----
    TEST_METHOD(DropFrameSkipsTwoNumbersAMinute);
    TEST_METHOD(DropFrameAt5994SkipsFour);
    TEST_METHOD(TimecodeTypingFillsFromTheRight);
    TEST_METHOD(TimecodeAgreesWithMidiTimeCode);
    TEST_METHOD(TimecodeToRealTimeSamplesAndBars);
    TEST_METHOD(SameMomentAtAnotherFrameRate);
    TEST_METHOD(BufferLengths);

    // ---- chords and scales (shared with the Sequencer) ----
    TEST_METHOD(ChordToNotesVoicesLikeTheSequencer);
    TEST_METHOD(NamesChordsFromNotes);
    TEST_METHOD(ChordsInAKey);
    TEST_METHOD(ChordsFromIssue1353);
    TEST_METHOD(ChordsAsSetChordName);
    TEST_METHOD(NoteMessagesInEachFormat);
    TEST_METHOD(ReadsHexTheWayTheScratchPadDoes);
    TEST_METHOD(TranslatesBetweenProtocols);
    TEST_METHOD(KeySignatures);
    TEST_METHOD(FretsAndTunings);
    TEST_METHOD(ChordShapesOnTheNeck);
    TEST_METHOD(TabWrittenAndRead);
    TEST_METHOD(MeasuresMidiClock);
    TEST_METHOD(ReadsIncomingNotesAndClock);
};
