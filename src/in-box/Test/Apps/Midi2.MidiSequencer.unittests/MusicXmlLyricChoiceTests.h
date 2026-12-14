// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Which MusicXML lyric is sung each time through a repeat, and the language of each part of its
// text: time-only, numbered lines, <lyric-language> defaults and their conflicts, and the import's
// choice before any of this, which files with no repeat or language information still get. Plain
// data only: no XML, no window, no MIDI.
class MusicXmlLyricChoiceTests : public WEX::TestClass<MusicXmlLyricChoiceTests>
{
public:

    BEGIN_TEST_CLASS(MusicXmlLyricChoiceTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(LegacyUnknownLanguageRepeats);
    TEST_METHOD(ExplicitRepeatDifferentLanguageWins);
    TEST_METHOD(NonmatchingTimeOnlyNeverFallsBack);
    TEST_METHOD(MalformedTimeOnlyRetainedNotSelected);
    TEST_METHOD(TimeOnlyListsFollowTheSchema);
    TEST_METHOD(ImplicitTranslationDoesNotBecomeVerse);
    TEST_METHOD(ExplicitRepeatConflictSourceOrder);
    TEST_METHOD(ScopedDefaultsConflictAndMixedTextRuns);
    TEST_METHOD(NameDoesNotInventChorus);
};
