// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The Chords window's model: what it shows for the row's selection, where things are, Builder's
// types and bass notes, reading a typed chord, nearby keys, and the notes Find key listens to.
class ChordsWindowTests : public WEX::TestClass<ChordsWindowTests>
{
public:

    BEGIN_TEST_CLASS(ChordsWindowTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TargetFollowsTheSelectionWithoutChangingIt);
    TEST_METHOD(SmoothPreviewKeepsTheBassAndRepeatsTheVoicing);
    TEST_METHOD(KeyTargetIsTheKeyAtTheChord);
    TEST_METHOD(SpanCountsBarsAndBeatsInTheMeterWhereItStarts);
    TEST_METHOD(KeySpanCountsTheChordsUntilTheNextKey);
    TEST_METHOD(FamilyTypesPutTheKeysOwnFirst);
    TEST_METHOD(ToneBassesNameEachNoteOfTheChord);
    TEST_METHOD(TypedChordsReadLowerCaseAndFindTheNearestName);
    TEST_METHOD(NearbyKeysOfMajorAndMinor);
    TEST_METHOD(FindKeyLeavesOutDrumsAndRepeatedClips);
};
