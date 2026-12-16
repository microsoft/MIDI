// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The clip editor's previews while playing (BL05 and BL06): the As played row, the notes clip's
// outlines and a generator's drawing, with what the pass being heard was rendered with. Each is
// checked against playback where playback can say.
class LivePreviewTests : public WEX::TestClass<LivePreviewTests>
{
public:

    BEGIN_TEST_CLASS(LivePreviewTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheAsPlayedRowMovesWithLiveTranspose);
    TEST_METHOD(AGeneratorThatReadsTheMovedKeyIsntMovedAgain);
    TEST_METHOD(AKeyboardChordReplacesTheRowsChordInTheDrawing);
    TEST_METHOD(FillShowsTheFillSteps);
    TEST_METHOD(ALaunchedClipShowsThePassItsGotTo);
};
