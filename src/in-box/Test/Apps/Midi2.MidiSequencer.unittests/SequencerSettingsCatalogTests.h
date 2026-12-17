// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class SequencerSettingsCatalogTests : public WEX::TestClass<SequencerSettingsCatalogTests>
{
public:
    BEGIN_TEST_CLASS(SequencerSettingsCatalogTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(AddsEveryGearAndWindowRow);
    TEST_METHOD(MissingTextOrDuplicatesAddNothing);
    TEST_METHOD(StudioSetupAndClockOpenAsSettingsPages);
    TEST_METHOD(ModelValuesRoundTripAndRejectMisfits);
    TEST_METHOD(ApplyRunsTheAdapterChange);
    TEST_METHOD(StoreReadsAndWritesThroughTheAdapter);
    TEST_METHOD(WindowRowUsesSharedGateWithoutHistory);
    TEST_METHOD(SetKeepsTheAdapterThroughAReentrantClose);
    TEST_METHOD(SearchFindsBackgroundByItsKeywords);
};
