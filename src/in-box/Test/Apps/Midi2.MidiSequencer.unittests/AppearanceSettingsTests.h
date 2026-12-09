// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class AppearanceSettingsTests : public WEX::TestClass<AppearanceSettingsTests>
{
public:
    BEGIN_TEST_CLASS(AppearanceSettingsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ChangeUndoAndRedoUseOneApplyPath);
    TEST_METHOD(StaleUndoDoesNotOverwriteAnotherChange);
    TEST_METHOD(InvalidValuesAndNoOpsLeaveRedoAlone);
    TEST_METHOD(FailedRefreshRestoresOnlyItsSetting);
    TEST_METHOD(StoredStyleIdsAndAllColorBitsRoundTrip);
    TEST_METHOD(ColorPreviewsCommitOneOriginalToFinalEntry);
    TEST_METHOD(ReturningToOriginalAndCancelPreserveRedo);
    TEST_METHOD(StaleColorValuesAndTokensDoNotOverwrite);
    TEST_METHOD(SharedGateRejectsOverlappingEditsAndReplay);
    TEST_METHOD(ReentrantAccessCannotMutateThroughAnotherAdapter);
    TEST_METHOD(FailedPreviewRestoresOnlyOwnedValues);
    TEST_METHOD(FailedReadDoesNotClaimUnwrittenPreview);
    TEST_METHOD(FailedJournalCommitRestoresOriginal);
    TEST_METHOD(RestorationFailuresReleaseOwnership);
    TEST_METHOD(BeginFailuresLeaveOwnershipAvailable);
    TEST_METHOD(TokensDoNotSurviveAdapterRecreation);
    TEST_METHOD(CatalogCoversEveryGearSettingOnce);
    TEST_METHOD(GearSettingsValidateTheirStoredForms);
    TEST_METHOD(DefaultOutputCodecRoundTripsAnyIdAndName);
    TEST_METHOD(GearSettingsReplayThroughOneApplyPath);
    TEST_METHOD(NonJournaledSettingsApplyWithoutUndoEntries);
    TEST_METHOD(ColorGestureBlocksEveryGearSetting);
    TEST_METHOD(WindowingAppearanceRoundTripsWithoutSongEdits);
    TEST_METHOD(WindowingAppearanceRejectsStaleAndMissingHosts);
    TEST_METHOD(WindowingAppearanceRejectsBadHistoryAndDelegatesOtherKeys);
    TEST_METHOD(WindowingAppearanceApplierDoesNotRecord);
};
