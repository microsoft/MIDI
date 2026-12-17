// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The layout editor window's command table, in editor\GlassCommands.cpp
class GlassCommandTests : public WEX::TestClass<GlassCommandTests>
{
public:

    BEGIN_TEST_CLASS(GlassCommandTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EveryCommandRegistersWithItsOwnIdAndLineName);
    TEST_METHOD(DefaultKeysDontConflict);
    TEST_METHOD(TheEditorsKeysRunTheSameJobsAsBefore);
    TEST_METHOD(TheSelectionKeysAreLeftForATextBox);
    TEST_METHOD(AKeyThatCantRunNowIsLeftForTheFocusedControl);
};
