// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Setlists (design section 79).
class SetlistTests : public WEX::TestClass<SetlistTests>
{
public:

    BEGIN_TEST_CLASS(SetlistTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ASetlistFileKeepsItsSongsAndMovesWithThem);
    TEST_METHOD(ASetlistFileIsCheckedAndCapped);
    TEST_METHOD(NextAndPreviousStopAtTheEnds);
    TEST_METHOD(ASetlistTempoScalesTheSongsTempo);
    TEST_METHOD(RemoteNotesStepThroughTheSetlist);
};
