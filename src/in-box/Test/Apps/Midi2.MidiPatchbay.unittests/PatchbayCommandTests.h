// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The editor window's command table, in PatchbayCommands.cpp
class PatchbayCommandTests : public WEX::TestClass<PatchbayCommandTests>
{
public:

    BEGIN_TEST_CLASS(PatchbayCommandTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EveryCommandRegistersWithItsOwnIdAndLineName);
    TEST_METHOD(DefaultKeysDontConflict);
    TEST_METHOD(TheEditorsKeysRunTheSameJobsAsBefore);
    TEST_METHOD(TheSelectionKeysWorkOnlyInThePatchPane);
    TEST_METHOD(AKeyThatCantRunNowIsLeftForTheFocusedControl);
    TEST_METHOD(ACustomerKeyReplacesTheDefault);
};
