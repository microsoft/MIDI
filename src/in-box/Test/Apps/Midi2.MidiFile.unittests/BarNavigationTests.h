// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Where the player's back a bar and forward a bar buttons go.
class BarNavigationTests : public WEX::TestClass<BarNavigationTests>
{
public:

    BEGIN_TEST_CLASS(BarNavigationTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(StepsForwardOneBarAtATime);
    TEST_METHOD(StepsBackToTheBarStartThenTheBarBefore);
    TEST_METHOD(NewTimeSignatureStartsABar);
    TEST_METHOD(ForwardFromTheLastBarGoesToTheEnd);
    TEST_METHOD(DoesNotStickOnAnUnevenTempo);
    TEST_METHOD(SmpteFilesHaveNoBars);
};
