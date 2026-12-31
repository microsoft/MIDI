// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class SysExFileFactsTests : public WEX::TestClass<SysExFileFactsTests>
{
public:

    BEGIN_TEST_CLASS(SysExFileFactsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    // ---- what the file holds ----
    TEST_METHOD(CountsMessagesAndBytesInAManufacturerDump);
    TEST_METHOD(ReadsAThreeByteIdAndKeepsOnlyTheHeaderBytesEveryMessageShares);
    TEST_METHOD(ReadsTheDeviceIdAndSubIdsOfAUniversalMessage);
    TEST_METHOD(NoticesWhenUniversalMessagesDisagree);
    TEST_METHOD(CountsEachDifferentIdInAMixedFile);
    TEST_METHOD(GivesTheSameAnswerWhenAMessageIsSplitAcrossReads);

    // ---- what's wrong with it ----
    TEST_METHOD(RealTimeBytesAreAllowedAnywhere);
    TEST_METHOD(ReportsAnEmptyFileAndAFileWithNoMessages);
    TEST_METHOD(ReportsAByteOutsideAnyMessage);
    TEST_METHOD(ReportsAStatusByteInsideAMessage);
    TEST_METHOD(ReportsAStartBeforeTheOpenMessageEnded);
    TEST_METHOD(ReportsAnEndWithNoStart);
    TEST_METHOD(ReportsAFileThatStopsPartWayThroughAMessage);
};
