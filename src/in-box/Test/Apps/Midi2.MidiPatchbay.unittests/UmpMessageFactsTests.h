// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The table of message type facts every step reads, made from the Windows MIDI Services SDK.
class UmpMessageFactsTests : public WEX::TestClass<UmpMessageFactsTests>
{
public:

    BEGIN_TEST_CLASS(UmpMessageFactsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EveryTypeMatchesTheSdk);
    TEST_METHOD(GroupAndChannelChangeOnlyTheirOwnBits);
};
