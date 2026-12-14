// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class VelocityValuesTests : public WEX::TestClass<VelocityValuesTests>
{
public:
    BEGIN_TEST_CLASS(VelocityValuesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OldValueFormatMovesToTheSharedSetting);
    TEST_METHOD(ChoiceAlreadyMadeWinsOverOldValueFormat);
    TEST_METHOD(MissingOrUnknownOldValueFormatMovesNothing);
    TEST_METHOD(FailedMoveKeepsOldValueFormat);
    TEST_METHOD(VelocityShowsInEachRange);
    TEST_METHOD(SevenBitValueIsAlwaysWhole);
    TEST_METHOD(VelocityBoxWorksInTheShownUnit);
};
