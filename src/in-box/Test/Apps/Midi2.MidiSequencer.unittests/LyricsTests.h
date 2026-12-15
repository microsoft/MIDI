// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The lyrics track: typing it, placing it on notes, and carrying it in Standard MIDI Files, MIDI
// 2.0 Lyric Data and Ruby Data messages, MIDI 2.0 clip files, LRC files and the sequence file.
class LyricsTests : public WEX::TestClass<LyricsTests>
{
public:

    BEGIN_TEST_CLASS(LyricsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TypedWordsSplitIntoSyllables);
    TEST_METHOD(MelismasAndHyphensSurviveARoundTrip);
    TEST_METHOD(SyllablesGoOnTheSingersNotes);
    TEST_METHOD(WithNoSingerSyllablesGoABeatApart);
    TEST_METHOD(LyricEventsReadTheWayRp017Says);
    TEST_METHOD(KaraokeFilesRead);
    TEST_METHOD(OlderCharacterSetsRead);
    TEST_METHOD(LyricDataFollowsTheSpec);
    TEST_METHOD(TheSingingTrackSendsTheLyrics);
    TEST_METHOD(LrcHasALinePerLine);
    TEST_METHOD(TheSequenceFileKeepsLyrics);
    TEST_METHOD(StandardMidiFilesKeepLyrics);
    TEST_METHOD(LinesBreakWhereTheLyricsSay);
    TEST_METHOD(RubyIsTypedInBrackets);
    TEST_METHOD(RubyTravelsInFilesAndMessages);
    TEST_METHOD(ClipFilesBringTheirLyrics);
    TEST_METHOD(ClipFileLyricsFromAnotherAppComeInOnce);
    TEST_METHOD(EditingAndReopeningKeepsBothLanguages);
    TEST_METHOD(BothLanguagesFollowTheirOwnLines);
    TEST_METHOD(BilingualClipMessagesUseSeparateChannels);
    TEST_METHOD(SingleLanguageExportsDoNotMixTheWords);
    TEST_METHOD(ThreeStreamsRoundTrip);
    TEST_METHOD(StreamIdsSurviveEditsSwapAndUndo);
    TEST_METHOD(BadStreamsAreRejected);
    TEST_METHOD(StreamsSendOnTheirChannels);
    TEST_METHOD(StandardMidiFilesKeepASecondLanguage);
};
