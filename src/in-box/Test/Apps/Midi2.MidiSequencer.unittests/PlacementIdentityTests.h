// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Which placement is which while a sequence is open (PlacementIdentity.h).
class PlacementIdentityTests : public WEX::TestClass<PlacementIdentityTests>
{
public:

    BEGIN_TEST_CLASS(PlacementIdentityTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(IdsAreNotPartOfAPlacementsValue);
    TEST_METHOD(IdsAreNeverSaved);
    TEST_METHOD(EveryPlacementGetsAnIdIncludingInFolders);
    TEST_METHOD(OnlyNewPlacementsGetAnId);
    TEST_METHOD(TheCheckFindsMissingAndDuplicateIds);
    TEST_METHOD(AMovedPlacementKeepsItsIdOnAnotherTrack);
    TEST_METHOD(CopiesPastesAndDuplicatesAreNew);
    TEST_METHOD(ASplitKeepsTheIdOnTheLeft);
    TEST_METHOD(ADuplicatedTrackHasNewPlacements);
    TEST_METHOD(FindingByIdFollowsTheMove);
};
