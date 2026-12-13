// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The whole-file and UTF-8 helpers every tool shares, in midi-app-shared
class FileIoTests : public WEX::TestClass<FileIoTests>
{
public:

    BEGIN_TEST_CLASS(FileIoTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(AFileOverTheLimitIsRefused);
    TEST_METHOD(AMissingFileReportsItsError);
    TEST_METHOD(WrittenBytesReadBackTheSame);
    TEST_METHOD(ReplacingAFileLeavesNoTemporaryFile);
    TEST_METHOD(Utf8RoundTripsNonAsciiText);
    TEST_METHOD(EmptyTextConvertsToEmptyText);
    TEST_METHOD(InvalidUtf8IsReplacedOrRefused);
    TEST_METHOD(BytesAreAZipOnlyWhenTheyStartWithTheSignature);
    TEST_METHOD(AFileIsAZipByItsFirstBytesWhateverItsSize);
};
