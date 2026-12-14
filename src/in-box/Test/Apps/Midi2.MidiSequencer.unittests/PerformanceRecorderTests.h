// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Record performance (design section 68): what the engine puts in, the time in the file, and the
// files written.
class PerformanceRecorderTests : public WEX::TestClass<PerformanceRecorderTests>
{
public:

    BEGIN_TEST_CLASS(PerformanceRecorderTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheLoopIsUnrolledAtTheBeat);
    TEST_METHOD(AJumpEndsWhatWasHeldAndCarriesOn);
    TEST_METHOD(NotesHeldAtStopEndAtStop);
    TEST_METHOD(TempoChangesKeepTheTimes);
    TEST_METHOD(MarkersForTagsScenesAndTranspose);
    TEST_METHOD(EachTrackGetsAFileTrackInMidi1);
    TEST_METHOD(TheClipFileKeepsMidi2);
    TEST_METHOD(TheWorkingFileComesBack);
    TEST_METHOD(ATruncatedWorkingFileKeepsWhatWasRead);
    TEST_METHOD(TheFileNameIsSafe);
};
