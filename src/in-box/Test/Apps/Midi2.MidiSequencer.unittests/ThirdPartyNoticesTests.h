// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Reading the third-party notices Help > About shows (ThirdPartyNotices.h): all of the text or a
// clear error, never part of it.
class ThirdPartyNoticesTests : public WEX::TestClass<ThirdPartyNoticesTests>
{
public:

    BEGIN_TEST_CLASS(ThirdPartyNoticesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(Utf8TextIsKeptWhole);
    TEST_METHOD(AByteOrderMarkIsSkipped);
    TEST_METHOD(EveryLineBreakBecomesANewline);
    TEST_METHOD(BadInputIsAnErrorWithNoText);
    TEST_METHOD(AMissingResourceIsAnError);
};
