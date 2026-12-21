// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class SequencerLayoutTests : public WEX::TestClass<SequencerLayoutTests>
{
public:
    BEGIN_TEST_CLASS(SequencerLayoutTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(DefaultLayoutKeepsToolbarArrangementAndBottomEditors);
    TEST_METHOD(FixedPanesUseTheirDefaultHosts);
    TEST_METHOD(ToolsFloatFirstAndRetainTheirDockedPlacement);
    TEST_METHOD(ChordsAndKeyOpenAsTabsTogether);
    TEST_METHOD(FirstChordsWindowStaysBesideTheRow);
    TEST_METHOD(EditorTabsBecomeOneSlotWithoutChangingTheLiveLayout);
    TEST_METHOD(FloatingAndCollapsedGroupsKeepTheirPlacement);
    TEST_METHOD(ReferencesDoNotRetainDocumentIds);
    TEST_METHOD(EditorsDoNotKeepWhereTheyLastFloated);
    TEST_METHOD(SlotsSurviveSavingAgain);
    TEST_METHOD(InvalidLayoutIsRejected);
    TEST_METHOD(NewEditorsUseTheBottomGroup);
    TEST_METHOD(EmptyEditorSlotsCanBeReopened);
    TEST_METHOD(OpeningAnEditorConsumesAStoredSlotAndItsReferences);
    TEST_METHOD(SavedSlotsAreUsedBeforeExistingEditorGroups);
    TEST_METHOD(ReopeningAConsumedSlotLeavesOtherSlotsIntact);
    TEST_METHOD(OpeningACollapsedSlotKeepsItsPlacement);
    TEST_METHOD(FullScreenStageGetsAHostWithoutCollapsedPeers);
    TEST_METHOD(AnAlreadySeparateStageKeepsItsHost);
    TEST_METHOD(FloatingFromMainKeepsOtherPanesAndRejectsMissingOnes);
    TEST_METHOD(AClosedFloatingArrangementComesBackInTheMainWindow);
    TEST_METHOD(AMissingToolbarAndArrangementComeBackInOrder);
};
