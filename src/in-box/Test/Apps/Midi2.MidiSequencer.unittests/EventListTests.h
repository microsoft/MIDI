// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The event list (design section 45): rows for notes, loops, messages, tempo, meter, chords and
// generated clips, the filters the window uses, and edits and deletes made from the list.
class EventListTests : public WEX::TestClass<EventListTests>
{
public:

    BEGIN_TEST_CLASS(EventListTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(NotesAreListedForEachPassOfALoop);
    TEST_METHOD(SharedClipLaneNamesFollowEachPlayingTrack);
    TEST_METHOD(SongRowsOnlyForTheWholeSong);
    TEST_METHOD(GeneratedClipsPlayAsRenderedAndAreReadOnly);
    TEST_METHOD(FiltersAndFollowFindTheRightRows);
    TEST_METHOD(EditingANoteIsOneUndoStep);
    TEST_METHOD(EditsAreCheckedBeforeAnythingChanges);
    TEST_METHOD(MessagesAndTempoEditAndDelete);
    TEST_METHOD(BarsBeatsAndTicksReadBack);
    TEST_METHOD(EditedEventIsFoundAgain);
    TEST_METHOD(TypingInRowsPicksTheRightCell);
};
