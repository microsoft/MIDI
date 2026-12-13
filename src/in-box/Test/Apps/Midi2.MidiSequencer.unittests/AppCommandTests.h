// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// What every command has in common: results, contexts, placement references and the checks made
// before an edit (AppCommand.h).
class AppCommandTests : public WEX::TestClass<AppCommandTests>
{
public:

    BEGIN_TEST_CLASS(AppCommandTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EachResultSaysWhatHappened);
    TEST_METHOD(MappedIdsAreUniqueAndFound);
    TEST_METHOD(ScriptCommandsFollowTheFeatureSwitch);
    TEST_METHOD(UndoAndRedoWaitForAGesture);
    TEST_METHOD(OpeningASongDoesntWaitForAGesture);
    TEST_METHOD(SongCommandsNeedASong);
    TEST_METHOD(PaneAndEditorCommandsNeedTheirPlace);
    TEST_METHOD(ASongFromANewerVersionTurnsNothingOff);
    TEST_METHOD(AReferenceFromAnotherSongIsStale);
    TEST_METHOD(AReferenceToADeletedPlacementIsGone);
    TEST_METHOD(AReferenceFollowsAMoveToAnotherTrack);
    TEST_METHOD(AnExpectedTrackIsCheckedAfterResolving);
    TEST_METHOD(PreconditionsCheckTheSongThenTheVersionThenThePlacements);
    TEST_METHOD(IndependentAppendChecksOnlyTheSong);
    TEST_METHOD(CapturedTimingAllowsUnrelatedEditsButNotDifferentMaps);
    TEST_METHOD(ACapturedTrackIsNotRedirectedAfterOtherTracksChange);
    TEST_METHOD(ResizePreviewIsWithdrawnBeforeWaiting);
    TEST_METHOD(ResizePreviewNeverOverwritesAnotherLengthOrSong);
    TEST_METHOD(RegisteredCommandsUseTheCanonicalHandler);
    TEST_METHOD(RegistryEnablementRefusesWithoutInvoking);
    TEST_METHOD(RegistryArgumentsAreStrictlyTyped);
    TEST_METHOD(LayoutCommandsUseTypedNamesAndKeepFailures);
    TEST_METHOD(DeferredCommandsKeepTheirContextAndResult);
    TEST_METHOD(ClosingAndDroppingCompletePendingRuns);
    TEST_METHOD(CommandBindingDoesNotDuplicateSongHistory);
    TEST_METHOD(RegistrationCollisionKeepsExistingCommands);
    TEST_METHOD(RegisteredKeysUseEnablementAndOverrides);
    TEST_METHOD(DocumentedKeysUseOnlyEffectiveBindings);
    TEST_METHOD(TransportKeysAddCtrlHomeAndEndAndSpeedStartsUnbound);
    TEST_METHOD(ArrangementDeleteKeepsItsCapturedPriority);
    TEST_METHOD(HostFailuresBecomeFailedResults);
    TEST_METHOD(CreatedResultsExcludeExistingAndMovedObjects);
    TEST_METHOD(MenuKeepsItsExplicitContext);
    TEST_METHOD(InvocationCapturesOnceButEnablementDoesNot);
    TEST_METHOD(NativeTextTargetsNeverFallBackToTheSong);
    TEST_METHOD(ShellCommandsWaitForTheirRealCompletion);
    TEST_METHOD(SettingsReachesTheShellFromMenuAndKey);
    TEST_METHOD(MenuDialogsKeepTheirScopeAndShellRoute);
    TEST_METHOD(AskAnAiAssistantIsRefusedWhileItsSettingIsOff);
    TEST_METHOD(FullNamesStandOnTheirOwnAndCaptionsStayShort);
    TEST_METHOD(KeyAndChordsShowsAndHidesTheRow);
    TEST_METHOD(LauncherIsOneStateForMenuButtonAndKey);
    TEST_METHOD(CommandPaletteRunsWhereItWasOpened);
    TEST_METHOD(RequestsStayInsideTheWindow);
    TEST_METHOD(McpRequiresVerifiedUndoAndLeavesTypingAlone);
    TEST_METHOD(SequenceInspectionUsesSharedRequestResults);
    TEST_METHOD(AboutKeepsItsCapturedHost);
    TEST_METHOD(RemoteDialogAllowsSongChangesAfterOpening);
    TEST_METHOD(SequenceInfoKeepsTypedEditsAcrossVersionChanges);
    TEST_METHOD(ClipboardFailureKeepsTheSongAndHistory);
    TEST_METHOD(ClipboardFailureAfterPublicationDoesNotClaimNothingWasCut);
    TEST_METHOD(PublishedCutRejectsAChangedTarget);
    TEST_METHOD(HistoryNamesFollowTheCapturedTarget);
    TEST_METHOD(PasteChoicesKeepTheirReadersAndTargets);
    TEST_METHOD(PatternPasteKeepsItsExistingFallback);
    TEST_METHOD(EventLaneCopyAndPasteUseTheirOwnCopy);
    TEST_METHOD(CapturedEditsRejectChangedTargets);
    TEST_METHOD(CapturedSelectionDoesNotDropMissingPlacements);
};
