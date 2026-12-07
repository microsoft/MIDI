// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The command-line helpers every tool shares, in midi-app-shared
class CommandLineTests : public WEX::TestClass<CommandLineTests>
{
public:

    BEGIN_TEST_CLASS(CommandLineTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ASwitchMatchesWithAnyPrefixInAnyCase);
    TEST_METHOD(ALoneDashOrSlashIsNotASwitch);
    TEST_METHOD(WholeNumbersOutsideTheRangeOrWithJunkAreRefused);
    TEST_METHOD(DecimalsOutsideTheRangeOrWithJunkAreRefused);
};
