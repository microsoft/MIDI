// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Pattern clips: what the steps play, lanes with their own length, swing, nudges, ratchets,
// conditions and chance, the file, the drawn notes, Make notes and undo.
class PatternTests : public WEX::TestClass<PatternTests>
{
public:

    BEGIN_TEST_CLASS(PatternTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(APatternPlaysItsSteps);
    TEST_METHOD(LanesKeepTheirOwnLength);
    TEST_METHOD(SwingAndNudgeMoveSteps);
    TEST_METHOD(RatchetsRepeatInsideTheStep);
    TEST_METHOD(ConditionsCountPassesThroughTheLane);
    TEST_METHOD(ChanceIsTheSameEveryTime);
    TEST_METHOD(MelodicStepsPlayTheirOwnNotes);
    TEST_METHOD(MutedAndSoloedLanes);
    TEST_METHOD(APieceAtATimeMatchesTheWhole);
    TEST_METHOD(PatternsRoundTripThroughTheFile);
    TEST_METHOD(DamagedPatternsAreClampedOrSkipped);
    TEST_METHOD(ThePreviewFollowsThePattern);
    TEST_METHOD(MakeNotesPlaysWhatThePatternPlays);
    TEST_METHOD(PatternEditsUndo);
    TEST_METHOD(DraggedLanesMoveInPlace);
    TEST_METHOD(WholeNoteAndTripletStepsLandOnTheirTicks);
    TEST_METHOD(EventStepsSendEachTargetOnce);
    TEST_METHOD(EventOnlyPatternsPlay);
    TEST_METHOD(EventStepsFollowSwingPushAndNudge);
    TEST_METHOD(EventsSortBetweenOtherMessagesAndNotes);
    TEST_METHOD(EventStepsPlayTheSameInPieces);
    TEST_METHOD(EventLanesLeaveNotesAlone);
    TEST_METHOD(EventLanesRoundTripThroughTheFile);
    TEST_METHOD(MakeNotesCarriesTheEventMessages);
    TEST_METHOD(OnlyEditsThatAddADuplicateTargetAreRefused);
    TEST_METHOD(EventLanesMatchingAutomationOnlyWarn);
    TEST_METHOD(MusicXmlReportsEventStepsAsLeftOut);
    TEST_METHOD(EventLaneEditsUndoAndFollowTheStepCount);
    TEST_METHOD(StepLocksSetBeforeTheNoteAndGoBackAfter);
    TEST_METHOD(LocksOnStepsInARowHoldTheController);
    TEST_METHOD(LocksGoBackToTheEventLaneValue);
    TEST_METHOD(StepsThatDontPlaySendNoLocks);
    TEST_METHOD(RatchetsSetALockOnceAndGoBackAfterTheLastHit);
    TEST_METHOD(PerNoteLocksChangeJustTheNoteOnMidi2);
    TEST_METHOD(PerNoteLocksOnMidi1FallBackOrAreCounted);
    TEST_METHOD(StepLocksPlayTheSameInPieces);
    TEST_METHOD(MakeNotesCarriesTheLocks);
};
