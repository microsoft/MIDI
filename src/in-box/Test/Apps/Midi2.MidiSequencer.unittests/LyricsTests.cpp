// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LyricsTests.h"

#include "Lyrics.h"
#include "LyricStreams.h"
#include "MidiClipFile.h"
#include "PerformanceRecorder.h"
#include "SequenceRender.h"
#include "SequenceSerializer.h"
#include "StandardMidiFileBridge.h"

#include "midi_file_smf_reader.h"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;

    void VerifySyllable(Lyric const& syllable, int64_t tick, std::wstring_view text, LyricEnd end)
    {
        VERIFY_ARE_EQUAL(tick, syllable.Tick);
        VERIFY_ARE_EQUAL(std::wstring{ text }, syllable.Text);
        VERIFY_ARE_EQUAL(static_cast<int>(end), static_cast<int>(syllable.End));
    }

    Clip NotesClip(std::wstring id, std::initializer_list<int64_t> ticks, int64_t length, bool loop)
    {
        Clip clip{};
        clip.Id = std::move(id);
        clip.Name = clip.Id;
        clip.Length = length;
        clip.Loop = loop;

        for (auto const tick : ticks)
        {
            Note note{};
            note.Tick = tick;
            note.Length = Beat / 4;
            note.Number = 60;
            note.Velocity = 0xC000;
            clip.Notes.push_back(note);
        }

        return clip;
    }

    Track PlacedTrack(std::wstring id, std::wstring const& clipId, int64_t tick, int64_t length = 0)
    {
        Track track{};
        track.Id = std::move(id);
        track.Name = track.Id;
        track.Timeline.push_back(Placement{ clipId, tick, length });
        return track;
    }

    // A voice whose notes start at 0, half a beat, a beat (twice, a chord), a beat and a half and
    // two beats, placed a bar in, and a drum track that plays on the off beats.
    Sequence SungSequence()
    {
        Sequence sequence{};
        sequence.Name = L"Song";
        sequence.Clips.push_back(NotesClip(L"c-voice", { 0, Beat / 2, Beat, Beat, Beat * 3 / 2, Beat * 2 }, Beat * 4, false));
        sequence.Clips.push_back(NotesClip(L"c-drums", { Beat / 4, Beat * 3 / 4 }, Beat * 4, false));
        sequence.Tracks.push_back(PlacedTrack(L"t-voice", L"c-voice", Beat * 4));
        sequence.Tracks.push_back(PlacedTrack(L"t-drums", L"c-drums", 0));
        return sequence;
    }

    std::vector<Lyric> HappyBirthday()
    {
        return {
            Lyric{ 0, L"Hap", LyricEnd::None },
            Lyric{ Beat / 2, L"py", LyricEnd::Word },
            Lyric{ Beat, L"birth", LyricEnd::None },
            Lyric{ Beat * 3 / 2, L"day", LyricEnd::Line },
            Lyric{ Beat * 2, L"to", LyricEnd::Word },
            Lyric{ Beat * 5 / 2, L"you", LyricEnd::Paragraph },
        };
    }

    size_t CountLyricMessages(std::vector<RenderedMessage> const& messages, uint32_t status)
    {
        size_t count{ 0 };

        for (auto const& message : messages)
        {
            if ((message.Words[0] >> 28) == 0xD && (message.Words[0] & 0xFFFF) == (0x0200 | status))
            {
                ++count;
            }
        }

        return count;
    }
}

void LyricsTests::TypedWordsSplitIntoSyllables()
{
    std::wstring_view const typed{ L"Hap-py birth-day to you\nHap-py\n\nNext" };
    auto const syllables = ParseLyricsText(typed, 1000);

    VERIFY_ARE_EQUAL(size_t{ 9 }, syllables.size());
    VerifySyllable(syllables[0], 0, L"Hap", LyricEnd::None);
    VerifySyllable(syllables[1], 0, L"py", LyricEnd::Word);
    VerifySyllable(syllables[3], 0, L"day", LyricEnd::Word);
    VerifySyllable(syllables[5], 0, L"you", LyricEnd::Line);
    VerifySyllable(syllables[7], 0, L"py", LyricEnd::Paragraph);
    VerifySyllable(syllables[8], 0, L"Next", LyricEnd::None);

    VERIFY_ARE_EQUAL(std::wstring{ typed }, LyricsToText(syllables));

    // Windows line ends and extra spaces change nothing, and neither do a TextBox's, which are a
    // carriage return alone.
    VERIFY_IS_TRUE(syllables == ParseLyricsText(L"Hap-py  birth-day to you \r\nHap-py\r\n \r\nNext", 1000));
    VERIFY_IS_TRUE(syllables == ParseLyricsText(L"Hap-py birth-day to you\rHap-py\r\rNext", 1000));

    // No more than asked for.
    VERIFY_ARE_EQUAL(size_t{ 2 }, ParseLyricsText(L"a b c d", 2).size());
}

void LyricsTests::MelismasAndHyphensSurviveARoundTrip()
{
    std::wstring_view const typed{ L"A-_-men six-ty---four Ah _" };
    auto const syllables = ParseLyricsText(typed, 1000);

    VERIFY_ARE_EQUAL(size_t{ 8 }, syllables.size());
    VerifySyllable(syllables[0], 0, L"A", LyricEnd::None);
    VerifySyllable(syllables[1], 0, L"", LyricEnd::None);
    VerifySyllable(syllables[2], 0, L"men", LyricEnd::Word);
    VerifySyllable(syllables[3], 0, L"six", LyricEnd::None);
    VerifySyllable(syllables[4], 0, L"ty-", LyricEnd::None);
    VerifySyllable(syllables[5], 0, L"four", LyricEnd::Word);
    VerifySyllable(syllables[7], 0, L"", LyricEnd::None);

    VERIFY_ARE_EQUAL(std::wstring{ typed }, LyricsToText(syllables));
    VERIFY_IS_TRUE(syllables == ParseLyricsText(LyricsToText(syllables), 1000));
}

void LyricsTests::SyllablesGoOnTheSingersNotes()
{
    auto const sequence = SungSequence();

    // Notes that start together take one syllable, and once the notes run out the rest go a
    // beat apart.
    auto syllables = ParseLyricsText(L"one two three four five six", 100);
    PlaceLyrics(syllables, sequence, L"t-voice", 0);

    VERIFY_ARE_EQUAL(Beat * 4, syllables[0].Tick);
    VERIFY_ARE_EQUAL(Beat * 4 + Beat / 2, syllables[1].Tick);
    VERIFY_ARE_EQUAL(Beat * 5, syllables[2].Tick);
    VERIFY_ARE_EQUAL(Beat * 5 + Beat / 2, syllables[3].Tick);
    VERIFY_ARE_EQUAL(Beat * 6, syllables[4].Tick);
    VERIFY_ARE_EQUAL(Beat * 7, syllables[5].Tick);

    // From the playhead.
    auto later = ParseLyricsText(L"la la", 100);
    PlaceLyrics(later, sequence, L"t-voice", Beat * 4 + Beat * 3 / 4);
    VERIFY_ARE_EQUAL(Beat * 5, later[0].Tick);
    VERIFY_ARE_EQUAL(Beat * 5 + Beat / 2, later[1].Tick);

    // A looping clip gives a note every time round, and a one-tick loop a billion ticks long
    // doesn't walk every pass to get to the playhead.
    Sequence looped{};
    looped.Clips.push_back(NotesClip(L"c-loop", { 0 }, Beat, true));
    looped.Clips.push_back(NotesClip(L"c-tiny", { 0 }, 1, true));
    looped.Tracks.push_back(PlacedTrack(L"t-loop", L"c-loop", 0, Beat * 4));
    looped.Tracks.push_back(PlacedTrack(L"t-tiny", L"c-tiny", 0, 2000000000));

    auto round = ParseLyricsText(L"a b c d", 100);
    PlaceLyrics(round, looped, L"t-loop", 0);
    VERIFY_ARE_EQUAL(Beat * 3, round[3].Tick);

    auto far = ParseLyricsText(L"a b c", 100);
    PlaceLyrics(far, looped, L"t-tiny", 1000000000);
    VERIFY_ARE_EQUAL(int64_t{ 1000000002 }, far[2].Tick);
}

void LyricsTests::WithNoSingerSyllablesGoABeatApart()
{
    auto const sequence = SungSequence();
    auto syllables = ParseLyricsText(L"a b c", 100);

    PlaceLyrics(syllables, sequence, L"", 100);
    VERIFY_ARE_EQUAL(int64_t{ 100 }, syllables[0].Tick);
    VERIFY_ARE_EQUAL(100 + Beat, syllables[1].Tick);
    VERIFY_ARE_EQUAL(100 + Beat * 2, syllables[2].Tick);

    // A folder sings nothing, and neither does a track that isn't there.
    PlaceLyrics(syllables, sequence, L"t-gone", 0);
    VERIFY_ARE_EQUAL(Beat * 2, syllables[2].Tick);
}

void LyricsTests::LyricEventsReadTheWayRp017Says()
{
    std::vector<LyricFileText> const events{
        { 0, "{@LATIN}{#Title=Song}" },     // RP-026 tags only: not a syllable
        { 0, "Hap" },
        { Beat / 2, "py " },
        { Beat, "birth" },
        { Beat * 3 / 2, "day\r" },
        { Beat * 2, "to " },
        { Beat * 5 / 2, "you" },
        { Beat * 3, "" },                   // a melisma
        { Beat * 3 + 10, "\n" },            // a verse ends, on its own
        { Beat * 7 / 2, "Ne[ne]xt" },       // ruby, kept apart from the words
        { Beat * 4, "a\\[b\\] " },          // escapes
    };

    auto const syllables = LyricsFromFileText(events, false, SequenceLimits{});

    VERIFY_ARE_EQUAL(size_t{ 9 }, syllables.size());
    VerifySyllable(syllables[0], 0, L"Hap", LyricEnd::None);
    VerifySyllable(syllables[1], Beat / 2, L"py", LyricEnd::Word);
    VerifySyllable(syllables[3], Beat * 3 / 2, L"day", LyricEnd::Line);
    VerifySyllable(syllables[5], Beat * 5 / 2, L"you", LyricEnd::None);
    VerifySyllable(syllables[6], Beat * 3, L"", LyricEnd::Paragraph);
    VerifySyllable(syllables[7], Beat * 7 / 2, L"Next", LyricEnd::None);
    VERIFY_ARE_EQUAL(std::wstring{ L"ne" }, syllables[7].Ruby);
    VerifySyllable(syllables[8], Beat * 4, L"a[b]", LyricEnd::Word);

    // Written out and read back, nothing changes.
    auto const written = LyricsToFileText(syllables);
    VERIFY_ARE_EQUAL(std::string{ "day\r" }, written[3].Text);
    VERIFY_ARE_EQUAL(std::string{ "a\\[b\\] " }, written.back().Text);
    VERIFY_IS_TRUE(syllables == LyricsFromFileText(written, false, SequenceLimits{}));
}

void LyricsTests::KaraokeFilesRead()
{
    std::vector<LyricFileText> const events{
        { 0, "@KMIDI KARAOKE FILE" },
        { 0, "@TTitle" },
        { 0, "\\Hap" },
        { Beat / 2, "py" },
        { Beat, " birth" },
        { Beat * 3 / 2, "day" },
        { Beat * 2, "/to" },
        { Beat * 5 / 2, " you" },
    };

    auto const syllables = LyricsFromFileText(events, true, SequenceLimits{});

    VERIFY_ARE_EQUAL(size_t{ 6 }, syllables.size());
    VerifySyllable(syllables[0], 0, L"Hap", LyricEnd::None);
    VerifySyllable(syllables[1], Beat / 2, L"py", LyricEnd::Word);
    VerifySyllable(syllables[3], Beat * 3 / 2, L"day", LyricEnd::Line);
    VerifySyllable(syllables[4], Beat * 2, L"to", LyricEnd::Word);
    VerifySyllable(syllables[5], Beat * 5 / 2, L"you", LyricEnd::None);
}

void LyricsTests::OlderCharacterSetsRead()
{
    // ANSI, which RP-026 assumes when nothing says otherwise.
    auto const ansi = LyricsFromFileText({ { 0, "Caf\xE9 " }, { Beat, "\x93Hi\x94" } }, false, SequenceLimits{});
    VERIFY_ARE_EQUAL(size_t{ 2 }, ansi.size());
    VerifySyllable(ansi[0], 0, L"Caf\u00E9", LyricEnd::Word);
    VerifySyllable(ansi[1], Beat, L"\u201CHi\u201D", LyricEnd::None);

    // Shift-JIS once {@JP} says so.
    auto const japanese = LyricsFromFileText({ { 0, "{@JP}" }, { Beat, "\x82\xA0" } }, false, SequenceLimits{});
    VERIFY_ARE_EQUAL(size_t{ 1 }, japanese.size());
    VerifySyllable(japanese[0], Beat, L"\u3042", LyricEnd::None);

    // Byte order marks: UTF-16 as RP-026 describes, and UTF-8.
    auto const marked = LyricsFromFileText({ { 0, std::string{ "\xFF\xFE" "A\0B\0", 6 } }, { Beat, "\xEF\xBB\xBF" "\xC3\xA9t\xC3\xA9" } }, false, SequenceLimits{});
    VERIFY_ARE_EQUAL(size_t{ 2 }, marked.size());
    VerifySyllable(marked[0], 0, L"AB", LyricEnd::None);
    VerifySyllable(marked[1], Beat, L"\u00E9t\u00E9", LyricEnd::None);
}

void LyricsTests::LyricDataFollowsTheSpec()
{
    // Flex Data, the whole group, status bank 2, status 1, the text padded with 0.
    auto const one = LyricDataPackets(Lyric{ 0, L"Hap", LyricEnd::None }, 0);
    VERIFY_ARE_EQUAL(size_t{ 1 }, one.size());
    VERIFY_ARE_EQUAL(0xD0100201u, one[0][0]);
    VERIFY_ARE_EQUAL(0x48617000u, one[0][1]);
    VERIFY_ARE_EQUAL(0u, one[0][2]);
    VERIFY_ARE_EQUAL(0u, one[0][3]);

    auto const grouped = LyricDataPackets(Lyric{ 0, L"a", LyricEnd::Word }, 5);
    VERIFY_ARE_EQUAL(0xD5100201u, grouped[0][0]);
    VERIFY_ARE_EQUAL(0x61200000u, grouped[0][1]);

    // Longer text: a full Start message, then an End.
    auto const longer = LyricDataPackets(Lyric{ 0, L"supercalifragilistic", LyricEnd::Word }, 0);
    VERIFY_ARE_EQUAL(size_t{ 2 }, longer.size());
    VERIFY_ARE_EQUAL(0xD0500201u, longer[0][0]);
    VERIFY_ARE_EQUAL(0x73757065u, longer[0][1]);
    VERIFY_ARE_EQUAL(0xD0D00201u, longer[1][0]);
    VERIFY_ARE_EQUAL(0x20000000u, longer[1][3]);

    // A Start message is never short, even when that splits a character.
    auto const split = LyricDataPackets(Lyric{ 0, L"abcdefghijk\u00E9", LyricEnd::None }, 0);
    VERIFY_ARE_EQUAL(size_t{ 2 }, split.size());
    VERIFY_ARE_EQUAL(0x696A6BC3u, split[0][3]);
    VERIFY_ARE_EQUAL(0xA9000000u, split[1][1]);

    // A melisma that ends a word: a Complete message of nothing, then a space.
    auto const melisma = LyricDataPackets(Lyric{ 0, L"", LyricEnd::Word }, 0);
    VERIFY_ARE_EQUAL(size_t{ 2 }, melisma.size());
    VERIFY_ARE_EQUAL(0xD0100201u, melisma[0][0]);
    VERIFY_ARE_EQUAL(0u, melisma[0][1]);
    VERIFY_ARE_EQUAL(0x20000000u, melisma[1][1]);

    // The end of a verse is a carriage return and a line feed.
    auto const verse = LyricDataPackets(Lyric{ 0, L"end", LyricEnd::Paragraph }, 0);
    VERIFY_ARE_EQUAL(0x656E640Du, verse[0][1]);
    VERIFY_ARE_EQUAL(0x0A000000u, verse[0][2]);

    auto const language = LyricsLanguagePackets(L"en", 0);
    VERIFY_ARE_EQUAL(size_t{ 1 }, language.size());
    VERIFY_ARE_EQUAL(0xD0100202u, language[0][0]);
    VERIFY_ARE_EQUAL(0x656E0000u, language[0][1]);
    VERIFY_IS_TRUE(LyricsLanguagePackets(L"", 0).empty());
}

void LyricsTests::TheSingingTrackSendsTheLyrics()
{
    auto sequence = SungSequence();
    sequence.Lyrics = LyricsTrack{ L"en", L"t-voice", HappyBirthday(), nullptr };

    auto const& voice = sequence.Tracks[0];
    auto const& drums = sequence.Tracks[1];

    RenderOptions options{};
    options.Lyrics = true;

    std::vector<RenderedMessage> messages{};
    RenderTrack(sequence, voice, 0, Beat * 8, messages, options);

    VERIFY_ARE_EQUAL(size_t{ 1 }, CountLyricMessages(messages, 0x02));
    VERIFY_ARE_EQUAL(size_t{ 6 }, CountLyricMessages(messages, 0x01));

    // The language goes first, before the first syllable.
    VERIFY_ARE_EQUAL(0xD0100202u, messages.front().Words[0]);
    VERIFY_ARE_EQUAL(0xD0100201u, messages[1].Words[0]);

    // A window that starts later sends what's in it, and the language only for a start or a jump.
    messages.clear();
    RenderTrack(sequence, voice, Beat, Beat * 8, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 0 }, CountLyricMessages(messages, 0x02));
    VERIFY_ARE_EQUAL(size_t{ 4 }, CountLyricMessages(messages, 0x01));

    options.LaneStartValues = true;
    messages.clear();
    RenderTrack(sequence, voice, Beat, Beat * 8, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 1 }, CountLyricMessages(messages, 0x02));
    options.LaneStartValues = false;

    // Not from another track, not when not asked, and not to MIDI 1.0.
    messages.clear();
    RenderTrack(sequence, drums, 0, Beat * 8, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 0 }, CountLyricMessages(messages, 0x01));

    options.Lyrics = false;
    messages.clear();
    RenderTrack(sequence, voice, 0, Beat * 8, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 0 }, CountLyricMessages(messages, 0x01));

    options.Lyrics = true;
    options.Midi2 = false;
    messages.clear();
    RenderTrack(sequence, voice, 0, Beat * 8, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 0 }, CountLyricMessages(messages, 0x01));
}

void LyricsTests::LrcHasALinePerLine()
{
    LyricsTrack const lyrics{ L"en", L"t-voice", HappyBirthday(), nullptr };

    auto const lrc = LyricsToLrc(lyrics, { TempoPoint{ 0, 120.0, false } }, L"Song");

    VERIFY_ARE_EQUAL(
        std::string{ "\xEF\xBB\xBF[ti:Song]\n[la:en]\n[00:00.00]Happy birthday\n[00:01.00]to you\n[00:02.25]\n" },
        lrc);
}

void LyricsTests::TheSequenceFileKeepsLyrics()
{
    auto original = SungSequence();
    original.Lyrics = LyricsTrack{ L"en", L"t-voice", HappyBirthday(), nullptr };
    original.Lyrics->Syllables[4].Text = L"\"to\"";
    original.Lyrics->Syllables.push_back(Lyric{ Beat * 3, L"", LyricEnd::None });

    winrt::Windows::Data::Json::JsonObject unknown{};
    unknown.SetNamedValue(L"future", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"kept"));
    original.Lyrics->Unknown = unknown;
    NormalizeSequence(original);

    auto const text = WriteSequenceJson(original);

    Sequence read{};
    auto const result = ReadSequenceJson(text, read);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 0 }, result.SkippedItems);
    VERIFY_IS_TRUE(read.Lyrics.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, read.Lyrics->Language);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, read.Lyrics->TrackId);
    VERIFY_IS_TRUE(original.Lyrics->Syllables == read.Lyrics->Syllables);
    VERIFY_IS_TRUE(read.Lyrics->Unknown != nullptr && read.Lyrics->Unknown.HasKey(L"future"));
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));

    // Anything malformed is left out and counted.
    auto const root = winrt::Windows::Data::Json::JsonObject::Parse(
        LR"({"lyrics":{"language":"en<script>","syllables":[[0,"ok"],["bad"],[1e300,"far","line"],[10,5],"no",[-4,"before\u0007"]]}})");

    size_t skipped{ 0 };
    auto const lyrics = ReadLyricsJson(root, SequenceLimits{}, skipped);
    VERIFY_IS_TRUE(lyrics.has_value());
    VERIFY_ARE_EQUAL(size_t{ 3 }, skipped);
    VERIFY_ARE_EQUAL(std::wstring{ L"enscript" }, lyrics->Language);
    VERIFY_ARE_EQUAL(size_t{ 3 }, lyrics->Syllables.size());
    VerifySyllable(lyrics->Syllables[0], 0, L"ok", LyricEnd::None);
    VerifySyllable(lyrics->Syllables[1], 0, L"before", LyricEnd::None);
    VerifySyllable(lyrics->Syllables[2], SequenceLimits{}.MaximumTick, L"far", LyricEnd::Line);

    skipped = 0;
    VERIFY_IS_FALSE(ReadLyricsJson(winrt::Windows::Data::Json::JsonObject::Parse(LR"({"lyrics":"words"})"), SequenceLimits{}, skipped).has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, skipped);
}

void LyricsTests::StandardMidiFilesKeepLyrics()
{
    auto sequence = SungSequence();

    // On the voice's notes, which start a bar in.
    auto syllables = HappyBirthday();

    for (auto& syllable : syllables)
    {
        syllable.Tick += Beat * 4;
    }

    sequence.Lyrics = LyricsTrack{ L"", L"t-voice", syllables, nullptr };

    auto const exported = ExportStandardMidiFile(sequence, {}, ClipFileText{});
    VERIFY_IS_TRUE(exported.Succeeded);

    midifile::MidiSequence file{};
    VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(std::span<uint8_t const>{ exported.Bytes }, file).Succeeded());

    size_t lyricEvents{ 0 };

    for (auto const& text : file.TextEvents)
    {
        if (text.Kind == midifile::TextKind::Lyric)
        {
            ++lyricEvents;

            // On the voice's track, the first after the tempo track.
            VERIFY_ARE_EQUAL(uint16_t{ 1 }, text.TrackIndex);
        }
    }

    VERIFY_ARE_EQUAL(syllables.size(), lyricEvents);

    auto const imported = ImportStandardMidiFile(file, L"Song.mid");
    VERIFY_IS_TRUE(imported.Lyrics.has_value());
    VERIFY_IS_TRUE(syllables == imported.Lyrics->Syllables);
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Tracks.size());
    VERIFY_ARE_EQUAL(imported.Tracks[0].Id, imported.Lyrics->TrackId);

    // The words stay with the track that sings them when it's left out.
    auto const drumsOnly = ExportStandardMidiFile(sequence, { L"t-drums" }, ClipFileText{});
    midifile::MidiSequence drumsFile{};
    VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(std::span<uint8_t const>{ drumsOnly.Bytes }, drumsFile).Succeeded());

    for (auto const& text : drumsFile.TextEvents)
    {
        VERIFY_IS_TRUE(text.Kind != midifile::TextKind::Lyric);
    }
}

void LyricsTests::LinesBreakWhereTheLyricsSay()
{
    auto syllables = HappyBirthday();
    syllables.push_back(Lyric{ Beat * 3, L"next", LyricEnd::None });

    auto const lines = LyricLines(syllables);
    VERIFY_ARE_EQUAL(size_t{ 3 }, lines.size());
    VERIFY_ARE_EQUAL(size_t{ 4 }, lines[0].Count);
    VERIFY_ARE_EQUAL(Beat * 2, lines[0].EndTick);
    VERIFY_IS_TRUE(lines[1].EndsVerse);
    VERIFY_ARE_EQUAL(Beat * 2, lines[1].StartTick);

    auto const [sung, rest] = LyricLineText(syllables, lines[0], Beat);
    VERIFY_ARE_EQUAL(std::wstring{ L"Happy birth" }, sung);
    VERIFY_ARE_EQUAL(std::wstring{ L"day" }, rest);

    VERIFY_ARE_EQUAL(size_t{ 0 }, LyricLineAtTick(lines, -5));
    VERIFY_ARE_EQUAL(size_t{ 1 }, LyricLineAtTick(lines, Beat * 2 + 1));
    VERIFY_ARE_EQUAL(size_t{ 2 }, LyricLineAtTick(lines, 99999));

    // Lyrics that never say where a line ends still break into lines that fit.
    std::vector<Lyric> endless{};

    for (int64_t i = 0; i < 20; ++i)
    {
        endless.push_back(Lyric{ i * Beat, L"word", LyricEnd::Word });
    }

    VERIFY_ARE_EQUAL(size_t{ 3 }, LyricLines(endless).size());
}

void LyricsTests::RubyIsTypedInBrackets()
{
    // Sky (two syllables, read so-ra) and "wo", then "miru" with its kanji read mi, a word with
    // brackets of its own, and a held syllable that has a reading.
    std::wstring_view const typed{ L"\u7A7A[\u305D\u3089]-\u3092 \u898B[\u307F]-\u308B\n[[x]]-_[\u3089 ]]]" };
    auto const syllables = ParseLyricsText(typed, 1000);

    VERIFY_ARE_EQUAL(size_t{ 6 }, syllables.size());
    VerifySyllable(syllables[0], 0, L"\u7A7A", LyricEnd::None);
    VERIFY_ARE_EQUAL(std::wstring{ L"\u305D\u3089" }, syllables[0].Ruby);
    VerifySyllable(syllables[1], 0, L"\u3092", LyricEnd::Word);
    VERIFY_IS_TRUE(syllables[1].Ruby.empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"\u307F" }, syllables[2].Ruby);
    VerifySyllable(syllables[3], 0, L"\u308B", LyricEnd::Line);
    VerifySyllable(syllables[4], 0, L"[x]", LyricEnd::None);
    VerifySyllable(syllables[5], 0, L"", LyricEnd::None);
    VERIFY_ARE_EQUAL(std::wstring{ L"\u3089 ]" }, syllables[5].Ruby);

    // What the editor shows reads back the same.
    VERIFY_IS_TRUE(syllables == ParseLyricsText(LyricsToText(syllables), 1000));

    // Ruby with nothing in front of it reads the syllable before, as RP-026 has it, and a
    // reading can have spaces in it.
    auto const before = ParseLyricsText(L"mi ca-sa [my house]", 1000);
    VERIFY_ARE_EQUAL(size_t{ 3 }, before.size());
    VerifySyllable(before[2], 0, L"sa", LyricEnd::Word);
    VERIFY_ARE_EQUAL(std::wstring{ L"my house" }, before[2].Ruby);

    // A reading that never closes ends with its line.
    auto const open = ParseLyricsText(L"a[b\nc", 1000);
    VERIFY_ARE_EQUAL(size_t{ 2 }, open.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, open[0].Ruby);
    VerifySyllable(open[0], 0, L"a", LyricEnd::Line);
    VerifySyllable(open[1], 0, L"c", LyricEnd::None);
}

void LyricsTests::RubyTravelsInFilesAndMessages()
{
    // RP-026: ruby in brackets after the text it reads, or on its own after it.
    std::vector<LyricFileText> const events{
        { 0, "\xE7\xA9\xBA[\xE3\x81\x9D\xE3\x82\x89]" },
        { Beat, "\xE3\x82\x92 " },
        { Beat * 2, "casa" },
        { Beat * 2, "[house] " },
        { Beat * 3, "" },
        { Beat * 3, "[\xE3\x82\x89] " },
    };

    auto const syllables = LyricsFromFileText(events, false, SequenceLimits{});
    VERIFY_ARE_EQUAL(size_t{ 4 }, syllables.size());
    VerifySyllable(syllables[0], 0, L"\u7A7A", LyricEnd::None);
    VERIFY_ARE_EQUAL(std::wstring{ L"\u305D\u3089" }, syllables[0].Ruby);
    VerifySyllable(syllables[2], Beat * 2, L"casa", LyricEnd::Word);
    VERIFY_ARE_EQUAL(std::wstring{ L"house" }, syllables[2].Ruby);
    VerifySyllable(syllables[3], Beat * 3, L"", LyricEnd::Word);
    VERIFY_ARE_EQUAL(std::wstring{ L"\u3089" }, syllables[3].Ruby);

    auto const written = LyricsToFileText(syllables);
    VERIFY_ARE_EQUAL(std::string{ "casa[house] " }, written[2].Text);
    VERIFY_IS_TRUE(syllables == LyricsFromFileText(written, false, SequenceLimits{}));

    // Ruby Data: status 3, ending a word of its own unless its syllable ends a line or a verse.
    auto const ruby = RubyDataPackets(Lyric{ 0, L"x", LyricEnd::None, L"ab" }, 0);
    VERIFY_ARE_EQUAL(size_t{ 1 }, ruby.size());
    VERIFY_ARE_EQUAL(0xD0100203u, ruby[0][0]);
    VERIFY_ARE_EQUAL(0x61622000u, ruby[0][1]);
    VERIFY_ARE_EQUAL(0x61620D00u, RubyDataPackets(Lyric{ 0, L"x", LyricEnd::Line, L"ab" }, 0)[0][1]);
    VERIFY_IS_TRUE(RubyDataPackets(Lyric{ 0, L"x", LyricEnd::Word }, 0).empty());

    auto const language = RubyLanguagePackets(L"ja", 0);
    VERIFY_ARE_EQUAL(0xD0100204u, language[0][0]);
    VERIFY_ARE_EQUAL(0x6A610000u, language[0][1]);

    // The singing track sends each reading with its syllable, and the ruby's language with the
    // lyrics'.
    auto sequence = SungSequence();
    auto sung = HappyBirthday();
    sung[2].Ruby = L"berth";
    sequence.Lyrics = LyricsTrack{ L"en", L"t-voice", sung, nullptr, L"en-fonipa" };

    RenderOptions options{};
    options.Lyrics = true;

    std::vector<RenderedMessage> messages{};
    RenderTrack(sequence, sequence.Tracks[0], 0, Beat * 8, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 1 }, CountLyricMessages(messages, 0x03));
    VERIFY_ARE_EQUAL(size_t{ 1 }, CountLyricMessages(messages, 0x04));

    // The sequence file keeps both.
    NormalizeSequence(sequence);
    auto const text = WriteSequenceJson(sequence);

    Sequence read{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, read).Succeeded());
    VERIFY_IS_TRUE(read.Lyrics.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"en-fonipa" }, read.Lyrics->RubyLanguage);
    VERIFY_IS_TRUE(sequence.Lyrics->Syllables == read.Lyrics->Syllables);
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));
}

void LyricsTests::ClipFilesBringTheirLyrics()
{
    // Exported from a sequence and read back, the way an imported clip file arrives.
    auto sequence = SungSequence();
    auto sung = HappyBirthday();
    sung[0].Ruby = L"hap";
    sung[3].Text = L"daaaaaaaaaaaaaaaaaay";
    sung.push_back(Lyric{ Beat * 3, L"", LyricEnd::Word });
    sequence.Lyrics = LyricsTrack{ L"en", L"t-voice", sung, nullptr, L"en" };

    auto const file = ExportTrackToClipFile(sequence, sequence.Tracks[0], ClipFileText{});
    auto const bytes = WriteClipFile(file);

    ClipFile read{};
    VERIFY_IS_TRUE(ReadClipFile(bytes, read).Succeeded());

    auto imported = ImportClipFile(read);
    auto& clip = imported.Content;

    // A message on a channel of its own stays in the clip, and so does anything else.
    auto const elsewhere = LyricDataPackets(Lyric{ 0, L"other", LyricEnd::Word }, 0)[0];
    clip.Events.push_back(ClipEvent{ 0, { (elsewhere[0] & 0xFFCFFFFFu) | 0x00020000u, elsewhere[1], elsewhere[2], elsewhere[3] }, 4 });
    SortClip(clip);

    auto const eventsBefore = clip.Events.size();
    auto const lyrics = TakeLyricsFromClip(clip, SequenceLimits{});

    VERIFY_IS_TRUE(lyrics.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, lyrics->Language);
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, lyrics->RubyLanguage);
    VERIFY_ARE_EQUAL(sung.size(), lyrics->Syllables.size());

    for (size_t i = 0; i < sung.size(); ++i)
    {
        VerifySyllable(lyrics->Syllables[i], sung[i].Tick, sung[i].Text, sung[i].End);
        VERIFY_ARE_EQUAL(sung[i].Ruby, lyrics->Syllables[i].Ruby);
    }

    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Events.size());
    VERIFY_IS_TRUE(eventsBefore > clip.Events.size());
    VERIFY_ARE_EQUAL(0x00020000u, clip.Events[0].Words[0] & 0x003F0000u);

    // A clip with no lyrics gives none, and loses nothing.
    Clip plain{};
    plain.Events.push_back(ClipEvent{ 0, { 0x40B00700u, 0x80000000u, 0, 0 }, 2 });
    VERIFY_IS_FALSE(TakeLyricsFromClip(plain, SequenceLimits{}).has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, plain.Events.size());

    // A Continue or an End with nothing before it is left alone.
    Clip broken{};
    broken.Events.push_back(ClipEvent{ 0, { 0xD0D00201u, 0x61000000u, 0, 0 }, 4 });
    VERIFY_IS_FALSE(TakeLyricsFromClip(broken, SequenceLimits{}).has_value());
}

void LyricsTests::ClipFileLyricsFromAnotherAppComeInOnce()
{
    // Written by hand, the way another app might: 480 ticks a beat, and the language in the
    // configuration header. Flex Data to the group, status bank 2: status 1 is Lyrics, status 2
    // Lyrics Language. Form is in bits 22 and 23: 0 Complete, 1 Start, 2 Continue, 3 End.
    auto const flex = [](int64_t tick, uint32_t word0, uint32_t a, uint32_t b, uint32_t c)
    {
        return ClipEvent{ tick, { word0, a, b, c }, 4 };
    };

    ClipFile file{};
    file.TicksPerQuarterNote = 480;
    file.Configuration.push_back(flex(0, 0xD0100202u, 0x656E0000u, 0, 0));                      // "en"

    file.Events.push_back(ClipEvent{ 0, { 0x40903C00u, 0xC0000000u, 0, 0 }, 2 });
    file.Events.push_back(flex(0, 0xD0100201u, 0x48656C00u, 0, 0));                              // "Hel"
    file.Events.push_back(flex(240, 0xD0100201u, 0x6C6F2000u, 0, 0));                            // "lo "

    // One syllable in three packets, with an e acute (C3 A9) split between the last two.
    file.Events.push_back(flex(480, 0xD0500201u, 0x61626364u, 0x65666768u, 0x696A6B6Cu));      // "abcdefghijkl"
    file.Events.push_back(flex(480, 0xD0900201u, 0x6D6E6F70u, 0x71727374u, 0x757677C3u));      // "mnopqrstuvw" C3
    file.Events.push_back(flex(480, 0xD0D00201u, 0xA9730D00u, 0, 0));                            // A9 "s\r"

    // A melisma, and the end of the verse it finishes.
    file.Events.push_back(flex(960, 0xD0100201u, 0, 0, 0));
    file.Events.push_back(flex(960, 0xD0100201u, 0x200D0A00u, 0, 0));
    file.Events.push_back(ClipEvent{ 1920, { 0x40803C00u, 0, 0, 0 }, 2 });
    file.EndTick = 1920;

    ClipFile read{};
    VERIFY_IS_TRUE(ReadClipFile(WriteClipFile(file), read).Succeeded());

    auto imported = ImportClipFile(read);
    auto& clip = imported.Content;
    clip.Id = L"c-clip";

    // The language is a lyric message, not a start-up message.
    VERIFY_IS_TRUE(imported.Startup.empty());

    auto lyrics = TakeLyricsFromClip(clip, SequenceLimits{});
    VERIFY_IS_TRUE(lyrics.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, lyrics->Language);
    VERIFY_ARE_EQUAL(size_t{ 4 }, lyrics->Syllables.size());
    VerifySyllable(lyrics->Syllables[0], 0, L"Hel", LyricEnd::None);
    VerifySyllable(lyrics->Syllables[1], Beat / 2, L"lo", LyricEnd::Word);
    VerifySyllable(lyrics->Syllables[2], Beat, L"abcdefghijklmnopqrstuvw\u00E9s", LyricEnd::Line);
    VerifySyllable(lyrics->Syllables[3], Beat * 2, L"", LyricEnd::Paragraph);

    // Nothing of the lyrics is left in the clip, so the words go out once, from the Lyrics row.
    VERIFY_ARE_EQUAL(size_t{ 0 }, clip.Events.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Notes.size());

    Sequence sequence{};
    sequence.Clips.push_back(clip);
    sequence.Tracks.push_back(PlacedTrack(L"t-clip", clip.Id, 0));
    lyrics->TrackId = L"t-clip";
    sequence.Lyrics = std::move(lyrics);

    size_t expected{ 0 };

    for (auto const& syllable : sequence.Lyrics->Syllables)
    {
        expected += LyricDataPackets(syllable, 0).size();
    }

    RenderOptions options{};
    options.Lyrics = true;

    std::vector<RenderedMessage> messages{};
    RenderTrack(sequence, sequence.Tracks[0], 0, Beat * 4, messages, options);
    VERIFY_ARE_EQUAL(expected, CountLyricMessages(messages, 0x01));
    VERIFY_ARE_EQUAL(size_t{ 1 }, CountLyricMessages(messages, 0x02));
}

void LyricsTests::EditingAndReopeningKeepsBothLanguages()
{
    Sequence song{};
    VERIFY_IS_TRUE(ReadSequenceJson(LR"({"fileVersion":1,"ticksPerQuarterNote":480,"tracks":[],"lyrics":{"language":"en","syllables":[[480,"Sky","line"],[960,"blue","verse"]]}})", song).Succeeded());
    auto const original = song.Lyrics;
    VERIFY_IS_TRUE(original && original->Streams.empty());
    VERIFY_IS_TRUE(WriteSequenceJson(song).find(L"\"streams\"") == std::wstring::npos);

    // Keep existing times uses the original words as the starting point for a new language.
    // Extra syllables without a singer go a beat apart; simply opening the first box doesn't
    // strip its imported final verse break.
    auto& lyrics = *song.Lyrics;
    lyrics.Syllables = EditedLyricWords(std::nullopt, original->Syllables, song, L"", LyricPlacement::KeepTimes, 0);
    VERIFY_IS_TRUE(AddLyricStream(lyrics, L"ja"));
    auto& second = lyrics.Streams.back();
    second.RubyLanguage = L"ja-Hira";
    second.Syllables = EditedLyricWords(L"\u7A7A[\u305D\u3089]\nA-o", {}, song, L"", LyricPlacement::KeepTimes, 0);
    VERIFY_IS_FALSE(lyrics.Id.empty());
    VERIFY_IS_FALSE(second.Id.empty());
    VERIFY_ARE_NOT_EQUAL(lyrics.Id, second.Id);
    VERIFY_IS_TRUE(original->Syllables == lyrics.Syllables);
    VERIFY_ARE_EQUAL(size_t{ 3 }, second.Syllables.size());
    VerifySyllable(second.Syllables[0], Beat, L"\u7A7A", LyricEnd::Line);
    VerifySyllable(second.Syllables[2], 3 * Beat, L"o", LyricEnd::None);
    VERIFY_ARE_EQUAL(std::wstring{ L"\u305D\u3089" }, second.Syllables[0].Ruby);

    // An edit to the other language must now use its own times, not revert to the primary's.
    second.Syllables[1].Tick = 3 * Beat / 2;
    second.Syllables = EditedLyricWords(L"\u7A7A[\u305D\u3089]\nAo-i", second.Syllables, song, L"", LyricPlacement::KeepTimes, 0);
    auto const change = MakeLyricsChange(original, song.Lyrics);
    auto const saved = WriteSequenceJson(song);
    Sequence reopened{};
    VERIFY_IS_TRUE(ReadSequenceJson(saved, reopened).Succeeded());
    VERIFY_ARE_EQUAL(LyricStreamsFileVersion, reopened.FileVersion);
    VERIFY_IS_TRUE(reopened.Lyrics && reopened.Lyrics->Streams.size() == 1);
    VERIFY_IS_TRUE(original->Syllables == reopened.Lyrics->Syllables);
    VERIFY_ARE_EQUAL(lyrics.Id, reopened.Lyrics->Id);
    auto const& translated = reopened.Lyrics->Streams.front();
    VERIFY_ARE_EQUAL(second.Id, translated.Id);
    VERIFY_IS_FALSE(translated.Channel.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"ja" }, translated.Language);
    VERIFY_ARE_EQUAL(std::wstring{ L"ja-Hira" }, translated.RubyLanguage);
    VERIFY_IS_TRUE(second.Syllables == translated.Syllables);
    VerifySyllable(translated.Syllables[1], 3 * Beat / 2, L"Ao", LyricEnd::None);
    VERIFY_ARE_EQUAL(saved, WriteSequenceJson(reopened));
    change->Revert(reopened);
    VERIFY_IS_TRUE(reopened.Lyrics->Streams.empty());
    VERIFY_ARE_EQUAL(BaseFileVersion, FileVersionToWrite(reopened));
    change->Apply(reopened);
    VERIFY_ARE_EQUAL(second.Id, reopened.Lyrics->Streams.front().Id);

    // Clearing the main words keeps the other language as the main words, ID and all.
    reopened.Lyrics->Syllables.clear();
    NormalizeLyrics(*reopened.Lyrics, SequenceLimits{});
    VERIFY_IS_TRUE(reopened.Lyrics->Streams.empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"ja" }, reopened.Lyrics->Language);
    VERIFY_ARE_EQUAL(second.Id, reopened.Lyrics->Id);
    VERIFY_IS_TRUE(second.Syllables == reopened.Lyrics->Syllables);

    // What an unreleased build wrote as "translation" reads as one more stream, sent on the
    // second channel as it was.
    SequenceLimits limits{};
    limits.MaximumLyrics = 2;
    Sequence bounded{};
    auto const result = ReadSequenceJson(LR"({"fileVersion":4,"tracks":[],"ticksPerQuarterNote":480,"lyrics":{"syllables":[[480,"Sky"]],"translation":{"language":"ja","syllables":[["bad"],[960,"A"],[1440,"o"]],"future":true}}})", bounded, limits);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 2 }, result.SkippedItems);
    VERIFY_IS_TRUE(bounded.Lyrics && bounded.Lyrics->Streams.size() == 1);
    auto const& legacy = bounded.Lyrics->Streams.front();
    VERIFY_ARE_EQUAL(size_t{ 1 }, legacy.Syllables.size());
    VerifySyllable(legacy.Syllables.front(), 2 * Beat, L"A", LyricEnd::None);
    VERIFY_ARE_EQUAL(std::wstring{ L"ja" }, legacy.Language);
    VERIFY_IS_TRUE(legacy.Channel == uint8_t{ 1 });
    VERIFY_IS_FALSE(legacy.Id.empty());
    VERIFY_IS_TRUE(legacy.Unknown != nullptr && legacy.Unknown.HasKey(L"future"));
    auto const rewritten = WriteSequenceJson(bounded);
    VERIFY_IS_TRUE(rewritten.find(L"\"streams\"") != std::wstring::npos);
    VERIFY_IS_TRUE(rewritten.find(L"\"translation\"") == std::wstring::npos);
}

void LyricsTests::BothLanguagesFollowTheirOwnLines()
{
    std::vector<Lyric> const words{ { 0, L"good", LyricEnd::Word }, { 2 * Beat, L"night", LyricEnd::Line } };
    std::vector<Lyric> const translated{ { 0, L"buenas", LyricEnd::Line }, { Beat, L"no", LyricEnd::None }, { 8 * Beat, L"ches", LyricEnd::Word } };
    auto const lines = LyricLines(words);
    auto const other = LyricLines(translated);
    auto const at = LyricDisplayAt(words, lines, Beat);
    auto const also = LyricDisplayAt(translated, other, Beat);
    VERIFY_ARE_EQUAL(size_t{ 0 }, at.Line);
    VERIFY_ARE_EQUAL(size_t{ 1 }, also.Line);
    VERIFY_ARE_EQUAL(std::wstring{ L"good " }, LyricLineText(words, lines[at.Line], Beat).first);
    VERIFY_ARE_EQUAL(std::wstring{ L"no" }, LyricLineText(translated, other[also.Line], Beat).first);
    VERIFY_ARE_EQUAL(size_t{ 1 }, also.Sung);
    VERIFY_ARE_EQUAL(SIZE_MAX, LyricDisplayAt(words, lines, 8 * Beat).Line);
    VERIFY_ARE_EQUAL(size_t{ 2 }, LyricDisplayAt(translated, other, 8 * Beat).Sung);
}

void LyricsTests::BilingualClipMessagesUseSeparateChannels()
{
    auto song = SungSequence();
    auto& voice = song.Tracks[0];
    voice.Destination.Channel = 12;
    voice.Destination.Group = 5;
    song.Lyrics = LyricsTrack{ L"en", voice.Id, { { Beat, L"blue", LyricEnd::Word } }, nullptr };
    VERIFY_IS_TRUE(AddLyricStream(*song.Lyrics, L"es"));
    auto& second = song.Lyrics->Streams.back();
    second.RubyLanguage = L"es-fonipa";
    second.Channel = uint8_t{ 1 };
    second.Syllables = { { Beat / 2, L"abcdefghijkl\u00E9s", LyricEnd::None, L"abc" }, { Beat, L"", LyricEnd::Paragraph } };

    RenderOptions options{};
    options.Lyrics = true;
    options.LaneStartValues = true;
    std::vector<RenderedMessage> messages{};
    RenderTrack(song, voice, Beat / 2, Beat, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 2 }, CountLyricMessages(messages, 2));
    VERIFY_IS_TRUE(messages.size() >= 4);
    VERIFY_ARE_EQUAL(0xD0000202u, messages[0].Words[0]);
    VERIFY_ARE_EQUAL(0xD0010202u, messages[1].Words[0]);
    VERIFY_ARE_EQUAL(0xD0010204u, messages[2].Words[0]);
    VERIFY_ARE_EQUAL(0xD0410201u, messages[3].Words[0]);

    auto const file = ExportTrackToClipFile(song, voice, ClipFileText{});
    ClipFile read{};
    VERIFY_IS_TRUE(ReadClipFile(WriteClipFile(file), read).Succeeded());
    auto imported = ImportClipFile(read);
    for (auto const& event : imported.Content.Events)
    {
        if ((event.Words[0] & 0xF000FF00u) != 0xD0000200u) { continue; }
        VERIFY_ARE_EQUAL(5u, (event.Words[0] >> 24) & 0xF);
        VERIFY_IS_TRUE(((event.Words[0] >> 16) & 0x3Fu) <= 1u);
    }

    // Even a message on the same channel in another group belongs to neither set of words.
    imported.Content.Events.push_back(ClipEvent{ 0, { 0xD3010201u, 0x78000000u, 0, 0 }, 4 });
    SortClip(imported.Content);
    auto const lyrics = TakeLyricsFromClip(imported.Content, SequenceLimits{});
    VERIFY_IS_TRUE(lyrics && lyrics->Streams.size() == 1);
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, lyrics->Language);
    VERIFY_IS_TRUE(lyrics->Channel == uint8_t{ 0 });
    VERIFY_IS_TRUE(song.Lyrics->Syllables == lyrics->Syllables);
    auto const& taken = lyrics->Streams.front();
    VERIFY_IS_TRUE(taken.Channel == uint8_t{ 1 });
    VERIFY_IS_FALSE(taken.Id.empty());
    VERIFY_ARE_EQUAL(second.Language, taken.Language);
    VERIFY_ARE_EQUAL(second.RubyLanguage, taken.RubyLanguage);
    VERIFY_IS_TRUE(second.Syllables == taken.Syllables);
    VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Content.Events.size());
    VERIFY_ARE_EQUAL(0xD3010201u, imported.Content.Events.front().Words[0]);

    // The destination rewrites the group but not the Flex Data channel. Keep the third voice in
    // the clip, but don't mix it into the second language on this track's output.
    song.Clips.front().Events = imported.Content.Events;
    messages.clear();
    RenderTrack(song, voice, 4 * Beat, 5 * Beat, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 0 }, CountLyricMessages(messages, 1));
}

void LyricsTests::SingleLanguageExportsDoNotMixTheWords()
{
    auto song = SungSequence();
    song.Lyrics = LyricsTrack{ L"en", song.Tracks[0].Id, { { 0, L"sky", LyricEnd::Word } }, nullptr };
    VERIFY_IS_TRUE(AddLyricStream(*song.Lyrics, L"es"));
    auto& second = song.Lyrics->Streams.back();
    second.Channel = uint8_t{ 1 };
    second.Syllables = { { 0, L"cielo", LyricEnd::Word } };
    auto const lrc = LyricsToLrc(*song.Lyrics, song.Tempo, song.Name);
    VERIFY_IS_TRUE(lrc.find("sky") != std::string::npos && lrc.find("cielo") == std::string::npos);

    // The other language, when it's the one asked for.
    auto const otherLrc = LyricsToLrc(LyricsWithOnlyStream(*song.Lyrics, 1), song.Tempo, song.Name);
    VERIFY_IS_TRUE(otherLrc.find("cielo") != std::string::npos && otherLrc.find("sky") == std::string::npos);

    auto const verifyFile = [](std::vector<uint8_t> const& bytes, std::string const& expected)
    {
        midifile::MidiSequence file{};
        VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(std::span<uint8_t const>{ bytes }, file).Succeeded());
        std::vector<std::string> words{};
        uint16_t trackIndex{ 0 };
        for (auto const& event : file.TextEvents)
        {
            if (event.Kind == midifile::TextKind::Lyric)
            {
                words.push_back(event.Text);
                trackIndex = event.TrackIndex;
            }
        }
        VERIFY_ARE_EQUAL(size_t{ 1 }, words.size());
        VERIFY_ARE_EQUAL(expected, words.front());
        return trackIndex;
    };
    auto const songFile = ExportStandardMidiFile(song, {}, ClipFileText{});
    VERIFY_IS_TRUE(songFile.Succeeded);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, verifyFile(songFile.Bytes, "sky "));

    // Sung by the main words' singer, as it has none of its own.
    auto const otherFile = ExportStandardMidiFile(song, {}, ClipFileText{}, 1);
    VERIFY_IS_TRUE(otherFile.Succeeded);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, verifyFile(otherFile.Bytes, "cielo "));

    // The performance SMF receives packets, not the song model. Don't let an earlier stream on
    // another channel hide the first language or come out as a second word on the same track.
    PerformanceRecording performance{};
    performance.Tracks.push_back(PerformanceTrack{ L"voice", L"Voice" });
    performance.Messages = {
        { 0, 0, 1, { 0x20903C60u, 0, 0, 0 } },
        { 0, 0, 4, { 0xD0010201u, 0x6369656Cu, 0x6F200000u, 0 } },
        { 1000, 0, 4, { 0xD0000201u, 0x736B7920u, 0, 0 } },
        { 2000, 0, 1, { 0x20803C00u, 0, 0, 0 } },
    };
    auto const performanceFile = WritePerformanceStandardMidiFile(performance);
    VERIFY_IS_TRUE(performanceFile.Succeeded);
    verifyFile(performanceFile.Bytes, "sky ");
}

void LyricsTests::ThreeStreamsRoundTrip()
{
    auto song = SungSequence();
    auto syllables = HappyBirthday();

    for (auto& syllable : syllables)
    {
        syllable.Tick += Beat * 4;
    }

    song.Lyrics = LyricsTrack{ L"en", L"t-voice", syllables, nullptr };
    song.Lyrics->Id = L"ly-main";

    // One set of words is written exactly as before, at the first file version.
    VERIFY_ARE_EQUAL(BaseFileVersion, FileVersionToWrite(song));
    auto const single = WriteSequenceJson(song);
    VERIFY_IS_TRUE(single.find(L"\"fileVersion\": 1") != std::wstring::npos);
    auto const singleLyrics = LyricsToJsonText(*song.Lyrics);
    VERIFY_IS_TRUE(singleLyrics.find(L"\"streams\"") == std::wstring::npos);
    VERIFY_IS_TRUE(singleLyrics.find(L"ly-main") == std::wstring::npos);
    VERIFY_IS_TRUE(singleLyrics.find(L"\"channel\"") == std::wstring::npos);
    Sequence singleRead{};
    VERIFY_IS_TRUE(ReadSequenceJson(single, singleRead).Succeeded());
    VERIFY_ARE_EQUAL(BaseFileVersion, singleRead.FileVersion);
    VERIFY_ARE_EQUAL(single, WriteSequenceJson(singleRead));

    auto& lyrics = *song.Lyrics;
    lyrics.Name = L"English";

    LyricStream spanish{};
    spanish.Id = L"ly-es";
    spanish.Name = L"Espa\u00F1ol";
    spanish.Language = L"es";
    spanish.TrackId = L"t-drums";
    spanish.Channel = uint8_t{ 1 };
    spanish.Syllables = { { Beat / 4, L"cie", LyricEnd::None }, { Beat * 3 / 4, L"lo", LyricEnd::Word } };
    spanish.Unknown = winrt::Windows::Data::Json::JsonObject::Parse(L"{\"later\":[1,2]}");
    lyrics.Streams.push_back(spanish);

    LyricStream japanese{};
    japanese.Id = L"ly-ja";
    japanese.Language = L"ja";
    japanese.RubyLanguage = L"ja-Hira";
    japanese.Channel = uint8_t{ 2 };
    japanese.Syllables = { { Beat * 4, L"\u7A7A", LyricEnd::Word, L"\u305D\u3089" } };
    lyrics.Streams.push_back(japanese);

    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::None), static_cast<int>(CheckLyricStreams(song, lyrics, SequenceLimits{})));
    VERIFY_ARE_EQUAL(LyricStreamsFileVersion, FileVersionToWrite(song));

    auto const saved = WriteSequenceJson(song);
    VERIFY_IS_TRUE(saved.find(L"\"fileVersion\": 4") != std::wstring::npos);
    Sequence reopened{};
    auto const result = ReadSequenceJson(saved, reopened);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 0 }, result.SkippedItems);
    VERIFY_ARE_EQUAL(LyricStreamsFileVersion, reopened.FileVersion);
    VERIFY_IS_TRUE(reopened.Lyrics && reopened.Lyrics->Streams.size() == 2);

    auto const& primary = *reopened.Lyrics;
    VERIFY_ARE_EQUAL(std::wstring{ L"ly-main" }, primary.Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"English" }, primary.Name);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, primary.TrackId);
    VERIFY_IS_FALSE(primary.Channel.has_value());
    VERIFY_IS_TRUE(syllables == primary.Syllables);

    auto const& es = primary.Streams[0];
    VERIFY_ARE_EQUAL(spanish.Id, es.Id);
    VERIFY_ARE_EQUAL(spanish.Name, es.Name);
    VERIFY_ARE_EQUAL(spanish.Language, es.Language);
    VERIFY_ARE_EQUAL(spanish.TrackId, es.TrackId);
    VERIFY_IS_TRUE(es.Channel == uint8_t{ 1 });
    VERIFY_IS_TRUE(spanish.Syllables == es.Syllables);
    VERIFY_IS_TRUE(es.Unknown != nullptr && es.Unknown.HasKey(L"later"));

    auto const& ja = primary.Streams[1];
    VERIFY_ARE_EQUAL(japanese.Id, ja.Id);
    VERIFY_ARE_EQUAL(japanese.Language, ja.Language);
    VERIFY_ARE_EQUAL(japanese.RubyLanguage, ja.RubyLanguage);
    VERIFY_IS_TRUE(ja.TrackId.empty());
    VERIFY_IS_TRUE(ja.Channel == uint8_t{ 2 });
    VERIFY_IS_TRUE(japanese.Syllables == ja.Syllables);

    VERIFY_ARE_EQUAL(saved, WriteSequenceJson(reopened));
}

void LyricsTests::StreamIdsSurviveEditsSwapAndUndo()
{
    auto song = SungSequence();
    auto syllables = HappyBirthday();

    for (auto& syllable : syllables)
    {
        syllable.Tick += Beat * 4;
    }

    song.Lyrics = LyricsTrack{ L"en", L"t-voice", syllables, nullptr };
    auto const before = song.Lyrics;

    auto edited = *song.Lyrics;
    VERIFY_IS_TRUE(AddLyricStream(edited, L"es"));
    VERIFY_IS_TRUE(AddLyricStream(edited, L"fr"));
    auto const mainId = edited.Id;
    auto const spanishId = edited.Streams[0].Id;
    auto const frenchId = edited.Streams[1].Id;
    VERIFY_IS_FALSE(mainId.empty());
    VERIFY_ARE_NOT_EQUAL(mainId, spanishId);
    VERIFY_ARE_NOT_EQUAL(spanishId, frenchId);
    edited.Streams[0].TrackId = L"t-drums";
    edited.Streams[0].Channel = uint8_t{ 1 };

    // Each stream's words go on its own singer's notes. Words not typed again stay as they are.
    edited = EditedLyricStreams(edited, { std::nullopt, L"cie-lo", L"ciel" }, song, LyricPlacement::OnNotes, 0);
    VERIFY_IS_TRUE(syllables == edited.Syllables);
    VERIFY_ARE_EQUAL(size_t{ 2 }, edited.Streams[0].Syllables.size());
    VERIFY_ARE_EQUAL(Beat / 4, edited.Streams[0].Syllables[0].Tick);
    VERIFY_ARE_EQUAL(std::wstring{ L"cie" }, edited.Streams[0].Syllables[0].Text);
    VERIFY_ARE_EQUAL(Beat * 3 / 4, edited.Streams[0].Syllables[1].Tick);
    VERIFY_ARE_EQUAL(size_t{ 1 }, edited.Streams[1].Syllables.size());
    VERIFY_ARE_EQUAL(Beat * 4, edited.Streams[1].Syllables[0].Tick);
    VERIFY_ARE_EQUAL(mainId, edited.Id);
    VERIFY_ARE_EQUAL(spanishId, edited.Streams[0].Id);
    VERIFY_ARE_EQUAL(frenchId, edited.Streams[1].Id);
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::None), static_cast<int>(CheckLyricStreams(song, edited, SequenceLimits{})));

    auto const change = MakeLyricsChange(before, edited);
    change->Apply(song);
    VERIFY_ARE_EQUAL(spanishId, song.Lyrics->Streams[0].Id);

    // Set as primary swaps the words with their IDs, singers and channels. Every stream is still
    // sung where it was.
    auto swapped = *song.Lyrics;
    VERIFY_IS_TRUE(SetLyricStreamAsPrimary(swapped, 1, song));
    VERIFY_ARE_EQUAL(spanishId, swapped.Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"es" }, swapped.Language);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-drums" }, swapped.TrackId);
    VERIFY_IS_TRUE(swapped.Channel == uint8_t{ 1 });
    VERIFY_IS_TRUE(edited.Streams[0].Syllables == swapped.Syllables);
    VERIFY_ARE_EQUAL(mainId, swapped.Streams[0].Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, swapped.Streams[0].Language);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, swapped.Streams[0].TrackId);
    VERIFY_IS_TRUE(swapped.Streams[0].Channel == uint8_t{ 0 });
    VERIFY_IS_TRUE(syllables == swapped.Streams[0].Syllables);
    VERIFY_ARE_EQUAL(frenchId, swapped.Streams[1].Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, LyricSingerTrackId(song, swapped, 2));
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::None), static_cast<int>(CheckLyricStreams(song, swapped, SequenceLimits{})));

    // Undo and redo bring back the same IDs.
    auto const swap = MakeLyricsChange(song.Lyrics, swapped);
    swap->Apply(song);
    VERIFY_ARE_EQUAL(spanishId, song.Lyrics->Id);
    swap->Revert(song);
    VERIFY_ARE_EQUAL(mainId, song.Lyrics->Id);
    VERIFY_ARE_EQUAL(spanishId, song.Lyrics->Streams[0].Id);
    change->Revert(song);
    VERIFY_IS_TRUE(song.Lyrics->Streams.empty());
    change->Apply(song);
    VERIFY_ARE_EQUAL(mainId, song.Lyrics->Id);
    VERIFY_ARE_EQUAL(frenchId, song.Lyrics->Streams[1].Id);

    // Swapping back gives the first arrangement.
    VERIFY_IS_TRUE(SetLyricStreamAsPrimary(swapped, 1, song));
    VERIFY_ARE_EQUAL(mainId, swapped.Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, swapped.TrackId);
    VERIFY_ARE_EQUAL(spanishId, swapped.Streams[0].Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-drums" }, swapped.Streams[0].TrackId);
    VERIFY_IS_TRUE(swapped.Streams[0].Channel == uint8_t{ 1 });
    VERIFY_IS_FALSE(SetLyricStreamAsPrimary(swapped, 0, song));
    VERIFY_IS_FALSE(SetLyricStreamAsPrimary(swapped, 3, song));

    // A copy gets its own ID and no channel, so it doesn't send on top of the one it copies.
    auto& lyrics = *song.Lyrics;
    VERIFY_IS_TRUE(DuplicateLyricStream(lyrics, 0, SequenceLimits{}));
    auto const mainCopy = lyrics.Streams.back();
    VERIFY_IS_FALSE(mainCopy.Id.empty());
    VERIFY_IS_TRUE(mainCopy.Id != mainId && mainCopy.Id != spanishId && mainCopy.Id != frenchId);
    VERIFY_IS_FALSE(mainCopy.Channel.has_value());
    VERIFY_IS_TRUE(mainCopy.TrackId.empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, mainCopy.Language);
    VERIFY_IS_TRUE(syllables == mainCopy.Syllables);
    VERIFY_IS_TRUE(DuplicateLyricStream(lyrics, 1, SequenceLimits{}));
    VERIFY_ARE_EQUAL(std::wstring{ L"t-drums" }, lyrics.Streams.back().TrackId);
    VERIFY_IS_FALSE(lyrics.Streams.back().Channel.has_value());
    VERIFY_IS_FALSE(DuplicateLyricStream(lyrics, 9, SequenceLimits{}));

    // Never past the most words a song holds.
    SequenceLimits tight{};
    tight.MaximumLyrics = LyricSyllableCount(lyrics) + 5;
    VERIFY_IS_FALSE(DuplicateLyricStream(lyrics, 0, tight));
    VERIFY_IS_TRUE(DuplicateLyricStream(lyrics, 1, tight));

    VERIFY_IS_FALSE(RemoveLyricStream(lyrics, 0));
    VERIFY_IS_TRUE(RemoveLyricStream(lyrics, LyricStreamCount(lyrics) - 1));
    VERIFY_IS_FALSE(RemoveLyricStream(lyrics, LyricStreamCount(lyrics)));
    VERIFY_ARE_EQUAL(frenchId, lyrics.Streams[1].Id);

    // Never more streams than a song holds.
    while (LyricStreamCount(lyrics) < MaximumLyricStreams)
    {
        VERIFY_IS_TRUE(AddLyricStream(lyrics, L"de"));
    }

    VERIFY_IS_FALSE(AddLyricStream(lyrics, L"it"));
    VERIFY_IS_FALSE(DuplicateLyricStream(lyrics, 1, SequenceLimits{}));
    VERIFY_ARE_EQUAL(MaximumLyricStreams, LyricStreamCount(lyrics));

    // Deleting a singer's track leaves its words, sung by the main words' singer.
    song.Tracks.erase(song.Tracks.begin() + 1);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, LyricSingerTrackId(song, lyrics, 1));
    VERIFY_ARE_EQUAL(spanishId, lyrics.Streams[0].Id);
    VERIFY_ARE_EQUAL(size_t{ 2 }, lyrics.Streams[0].Syllables.size());

    // Only the streams asked for are shown, after the main words, in their own order.
    auto const shown = ShownLyricStreams(lyrics, { frenchId, L"ly-gone", spanishId });
    VERIFY_ARE_EQUAL(size_t{ 3 }, shown.size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, shown[0]);
    VERIFY_ARE_EQUAL(size_t{ 1 }, shown[1]);
    VERIFY_ARE_EQUAL(size_t{ 2 }, shown[2]);
    VERIFY_ARE_EQUAL(size_t{ 1 }, ShownLyricStreams(lyrics, {}).size());
    VERIFY_IS_TRUE(FindLyricStream(lyrics, frenchId) == size_t{ 2 });
    VERIFY_IS_FALSE(FindLyricStream(lyrics, L"ly-gone").has_value());
}

void LyricsTests::BadStreamsAreRejected()
{
    using winrt::Windows::Data::Json::JsonObject;

    // Each stream with an ID or channel that can't be used is left out whole.
    size_t skipped{ 0 };
    auto const lyrics = ReadLyricsJson(JsonObject::Parse(LR"({"lyrics":{"id":"ly-main","syllables":[[0,"a"]],"streams":[
        {"id":"ly-a","syllables":[[0,"b"]]},
        {"id":"ly-a","syllables":[[0,"duplicate"]]},
        {"id":"ly-main","syllables":[[0,"main"]]},
        {"id":"","syllables":[[0,"empty"]]},
        {"syllables":[[0,"missing"]]},
        {"id":7,"syllables":[[0,"number"]]},
        {"id":"ly-16","channel":16,"syllables":[[0,"x"]]},
        {"id":"ly-negative","channel":-1,"syllables":[[0,"x"]]},
        {"id":"ly-half","channel":1.5,"syllables":[[0,"x"]]},
        {"id":"ly-text","channel":"2","syllables":[[0,"x"]]},
        "not a stream",
        {"id":"ly-c","channel":15,"syllables":[[0,"c"]]}
    ]}})"), SequenceLimits{}, skipped);
    VERIFY_ARE_EQUAL(size_t{ 10 }, skipped);
    VERIFY_IS_TRUE(lyrics && lyrics->Streams.size() == 2);
    VERIFY_ARE_EQUAL(std::wstring{ L"ly-main" }, lyrics->Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"ly-a" }, lyrics->Streams[0].Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, lyrics->Streams[0].Syllables.at(0).Text);
    VERIFY_IS_FALSE(lyrics->Streams[0].Channel.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"ly-c" }, lyrics->Streams[1].Id);
    VERIFY_IS_TRUE(lyrics->Streams[1].Channel == uint8_t{ 15 });

    // No more than the most streams a song holds.
    std::wstring many{ LR"({"lyrics":{"syllables":[[0,"a"]],"streams":[)" };

    for (int i = 0; i < 20; ++i)
    {
        many += i == 0 ? L"" : L",";
        many += L"{\"id\":\"ly-" + std::to_wstring(i) + L"\",\"syllables\":[[0,\"w\"]]}";
    }

    many += L"]}}";
    skipped = 0;
    auto const full = ReadLyricsJson(JsonObject::Parse(many), SequenceLimits{}, skipped);
    VERIFY_ARE_EQUAL(size_t{ 5 }, skipped);
    VERIFY_IS_TRUE(full && full->Streams.size() == MaximumLyricStreams - 1);
    VERIFY_IS_FALSE(full->Id.empty());

    // The main words keep their syllables with an ID or channel that can't be used.
    skipped = 0;
    auto const badMain = ReadLyricsJson(JsonObject::Parse(LR"({"lyrics":{"id":"","channel":99,"syllables":[[0,"a"]],"streams":[{"id":"ly-b","channel":1,"syllables":[[0,"b"]]}]}})"), SequenceLimits{}, skipped);
    VERIFY_ARE_EQUAL(size_t{ 2 }, skipped);
    VERIFY_IS_TRUE(badMain && badMain->Streams.size() == 1);
    VERIFY_ARE_EQUAL(size_t{ 1 }, badMain->Syllables.size());
    VERIFY_IS_FALSE(badMain->Id.empty());
    VERIFY_ARE_NOT_EQUAL(std::wstring{ L"ly-b" }, badMain->Id);
    VERIFY_IS_FALSE(badMain->Channel.has_value());
    VERIFY_IS_TRUE(badMain->Streams[0].Channel == uint8_t{ 1 });

    // Every stream's words count toward the most a song holds.
    SequenceLimits small{};
    small.MaximumLyrics = 3;
    skipped = 0;
    auto const bounded = ReadLyricsJson(JsonObject::Parse(LR"({"lyrics":{"syllables":[[0,"a"],[1,"b"]],"streams":[{"id":"ly-b","syllables":[[0,"c"],[1,"d"]]},{"id":"ly-c","syllables":[[0,"e"]]}]}})"), small, skipped);
    VERIFY_ARE_EQUAL(size_t{ 2 }, skipped);
    VERIFY_IS_TRUE(bounded && bounded->Streams.size() == 1);
    VERIFY_ARE_EQUAL(size_t{ 3 }, LyricSyllableCount(*bounded));

    // What the editor won't apply, rather than cutting anything off.
    auto song = SungSequence();
    LyricsTrack check{ L"en", L"t-voice", { { 0, L"a", LyricEnd::Word } }, nullptr };
    auto const problem = [&song](LyricsTrack const& candidate, SequenceLimits const& limits)
    {
        return static_cast<int>(CheckLyricStreams(song, candidate, limits));
    };
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::None), problem(check, SequenceLimits{}));

    auto crowded = check;

    for (size_t i = 0; i < MaximumLyricStreams; ++i)
    {
        LyricStream stream{};
        stream.Id = L"ly-" + std::to_wstring(i);
        stream.Syllables = { { 0, L"w", LyricEnd::Word } };
        crowded.Streams.push_back(std::move(stream));
    }

    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::TooManyStreams), problem(crowded, SequenceLimits{}));

    auto wordy = check;
    VERIFY_IS_TRUE(AddLyricStream(wordy, L"es"));
    wordy.Streams[0].Syllables = { { 0, L"b", LyricEnd::None }, { 1, L"c", LyricEnd::Word } };
    SequenceLimits twoWords{};
    twoWords.MaximumLyrics = 2;
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::TooManyWords), problem(wordy, twoWords));
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::None), problem(wordy, SequenceLimits{}));

    SequenceLimits shortText{};
    shortText.MaximumTextLength = 3;
    auto longText = wordy;
    longText.Streams[0].Syllables[1].Text = L"abcd";
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::TextTooLong), problem(longText, shortText));
    longText.Streams[0].Syllables[1].Text = L"abc";
    longText.Streams[0].Syllables[1].Ruby = L"abcd";
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::TextTooLong), problem(longText, shortText));

    auto badChannel = wordy;
    badChannel.Streams[0].Channel = uint8_t{ 16 };
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::BadChannel), problem(badChannel, SequenceLimits{}));
    badChannel.Streams[0].Channel = uint8_t{ 1 };
    badChannel.Channel = uint8_t{ 16 };
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::BadChannel), problem(badChannel, SequenceLimits{}));

    // Two streams sung by the same track on the same channel would mix their words.
    auto clash = wordy;
    clash.Streams[0].Channel = uint8_t{ 0 };
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::ChannelClash), problem(clash, SequenceLimits{}));
    auto const found = FindLyricChannelClash(song, clash);
    VERIFY_IS_TRUE(found.has_value());
    VERIFY_ARE_EQUAL(size_t{ 0 }, found->First);
    VERIFY_ARE_EQUAL(size_t{ 1 }, found->Second);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, found->Channel);

    // Different tracks are different places, unless they send to the same group of one endpoint.
    clash.Streams[0].TrackId = L"t-drums";
    VERIFY_IS_FALSE(FindLyricChannelClash(song, clash).has_value());
    song.Tracks[0].Destination.Endpoint = EndpointRef{ L"Synth", L"synth-1" };
    song.Tracks[1].Destination.Endpoint = EndpointRef{ L"Synth", L"synth-1" };
    VERIFY_IS_TRUE(FindLyricChannelClash(song, clash).has_value());
    song.Tracks[1].Destination.Group = 1;
    VERIFY_IS_FALSE(FindLyricChannelClash(song, clash).has_value());
    VERIFY_IS_FALSE(FindLyricChannelClash(song, check).has_value());
}

void LyricsTests::StreamsSendOnTheirChannels()
{
    auto song = SungSequence();
    auto syllables = HappyBirthday();

    for (auto& syllable : syllables)
    {
        syllable.Tick += Beat * 4;
    }

    song.Lyrics = LyricsTrack{ L"en", L"t-voice", syllables, nullptr };
    RenderOptions options{};
    options.Lyrics = true;

    auto const groupLyrics = [](std::vector<RenderedMessage> const& messages)
    {
        return static_cast<size_t>(std::count_if(messages.begin(), messages.end(),
            [](RenderedMessage const& message) { return (message.Words[0] & 0xF030FF00u) == 0xD0100200u; }));
    };

    // One set of words goes to the whole group, as it always has.
    auto sends = LyricStreamsToSend(song, *song.Lyrics);
    VERIFY_ARE_EQUAL(size_t{ 1 }, sends.size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, sends[0].Stream);
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, sends[0].TrackId);
    VERIFY_IS_FALSE(sends[0].Channel.has_value());
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, LyricChannelsSentBy(song, L"t-voice"));

    std::vector<RenderedMessage> messages{};
    RenderTrack(song, song.Tracks[0], Beat * 4, Beat * 5, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 2 }, CountLyricMessages(messages, 1));
    VERIFY_IS_TRUE(groupLyrics(messages) > 0);
    VERIFY_IS_TRUE(std::none_of(messages.begin(), messages.end(),
        [](RenderedMessage const& message) { return ChannelOfLyric(message.Words[0]).has_value(); }));

    // Another language with no channel is shown but not sent.
    auto& lyrics = *song.Lyrics;
    VERIFY_IS_TRUE(AddLyricStream(lyrics, L"es"));
    lyrics.Streams[0].Syllables = { { Beat * 4, L"cie", LyricEnd::None }, { Beat * 4 + Beat / 2, L"lo", LyricEnd::Word } };
    VERIFY_ARE_EQUAL(size_t{ 1 }, LyricStreamsToSend(song, lyrics).size());
    VERIFY_IS_FALSE(LyricStreamsToSend(song, lyrics)[0].Channel.has_value());

    // With channels, the main words send on the first channel unless they're given one, and
    // each stream with a channel sends from its singer's track.
    lyrics.Streams[0].Channel = uint8_t{ 3 };
    VERIFY_IS_TRUE(AddLyricStream(lyrics, L"fr"));
    lyrics.Streams[1].TrackId = L"t-drums";
    lyrics.Streams[1].Channel = uint8_t{ 5 };
    lyrics.Streams[1].Syllables = { { Beat / 4, L"ciel", LyricEnd::Word } };
    VERIFY_IS_TRUE(AddLyricStream(lyrics, L"de"));
    lyrics.Streams[2].Channel = uint8_t{ 3 };
    lyrics.Streams[2].Syllables = { { Beat * 4, L"Him", LyricEnd::None }, { Beat * 4 + Beat / 2, L"mel", LyricEnd::Word } };
    VERIFY_IS_TRUE(AddLyricStream(lyrics, L"it"));
    lyrics.Streams[3].Syllables = { { Beat * 4, L"cielo", LyricEnd::Word } };

    sends = LyricStreamsToSend(song, lyrics);
    VERIFY_ARE_EQUAL(size_t{ 3 }, sends.size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, sends[0].Stream);
    VERIFY_IS_TRUE(sends[0].Channel == uint8_t{ 0 });
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, sends[0].TrackId);
    VERIFY_ARE_EQUAL(size_t{ 1 }, sends[1].Stream);
    VERIFY_IS_TRUE(sends[1].Channel == uint8_t{ 3 });
    VERIFY_ARE_EQUAL(std::wstring{ L"t-voice" }, sends[1].TrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, sends[2].Stream);
    VERIFY_IS_TRUE(sends[2].Channel == uint8_t{ 5 });
    VERIFY_ARE_EQUAL(std::wstring{ L"t-drums" }, sends[2].TrackId);

    // The German words would mix with the Spanish, so the editor says so and they aren't sent.
    auto const clash = FindLyricChannelClash(song, lyrics);
    VERIFY_IS_TRUE(clash.has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, clash->First);
    VERIFY_ARE_EQUAL(size_t{ 3 }, clash->Second);
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, clash->Channel);
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::ChannelClash), static_cast<int>(CheckLyricStreams(song, lyrics, SequenceLimits{})));

    lyrics.Channel = uint8_t{ 7 };
    VERIFY_IS_TRUE(LyricStreamsToSend(song, lyrics)[0].Channel == uint8_t{ 7 });
    VERIFY_ARE_EQUAL(uint16_t{ (1u << 7) | (1u << 3) }, LyricChannelsSentBy(song, L"t-voice"));
    VERIFY_ARE_EQUAL(uint16_t{ 1u << 5 }, LyricChannelsSentBy(song, L"t-drums"));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, LyricChannelsSentBy(song, L"t-nobody"));

    auto const countOn = [](std::vector<RenderedMessage> const& rendered, uint8_t channel)
    {
        return static_cast<size_t>(std::count_if(rendered.begin(), rendered.end(), [channel](RenderedMessage const& message)
        {
            return IsChannelLyric(message.Words[0], channel) && (message.Words[0] & 0xFF) == 1;
        }));
    };

    messages.clear();
    RenderTrack(song, song.Tracks[0], Beat * 4, Beat * 5, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 2 }, countOn(messages, 7));
    VERIFY_ARE_EQUAL(size_t{ 2 }, countOn(messages, 3));
    VERIFY_ARE_EQUAL(size_t{ 4 }, CountLyricMessages(messages, 1));
    VERIFY_ARE_EQUAL(size_t{ 0 }, groupLyrics(messages));

    messages.clear();
    RenderTrack(song, song.Tracks[1], 0, Beat, messages, options);
    VERIFY_ARE_EQUAL(size_t{ 1 }, countOn(messages, 5));
    VERIFY_ARE_EQUAL(size_t{ 1 }, CountLyricMessages(messages, 1));

    // A clip file keeps each channel's words, and they come back as streams with their channels.
    // The lowest channel comes back as the main words.
    auto const file = ExportTrackToClipFile(song, song.Tracks[0], ClipFileText{});
    ClipFile read{};
    VERIFY_IS_TRUE(ReadClipFile(WriteClipFile(file), read).Succeeded());
    auto imported = ImportClipFile(read);
    auto const taken = TakeLyricsFromClip(imported.Content, SequenceLimits{});
    VERIFY_IS_TRUE(taken && taken->Streams.size() == 1);
    VERIFY_ARE_EQUAL(std::wstring{ L"es" }, taken->Language);
    VERIFY_IS_TRUE(taken->Channel == uint8_t{ 3 });
    VERIFY_IS_TRUE(lyrics.Streams[0].Syllables == taken->Syllables);
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, taken->Streams[0].Language);
    VERIFY_IS_TRUE(taken->Streams[0].Channel == uint8_t{ 7 });
    VERIFY_IS_TRUE(syllables == taken->Streams[0].Syllables);
    VERIFY_ARE_EQUAL(static_cast<int>(LyricStreamsProblem::None), static_cast<int>(CheckLyricStreams(song, *taken, SequenceLimits{})));
}

void LyricsTests::StandardMidiFilesKeepASecondLanguage()
{
    auto sequence = SungSequence();
    auto syllables = HappyBirthday();

    for (auto& syllable : syllables)
    {
        syllable.Tick += Beat * 4;
    }

    sequence.Lyrics = LyricsTrack{ L"", L"t-voice", syllables, nullptr };
    auto const exported = ExportStandardMidiFile(sequence, {}, ClipFileText{});
    VERIFY_IS_TRUE(exported.Succeeded);
    midifile::MidiSequence file{};
    VERIFY_IS_TRUE(midifile::ParseStandardMidiFile(std::span<uint8_t const>{ exported.Bytes }, file).Succeeded());

    // As another app might write it: a second language's words on the drum track.
    std::vector<midifile::TextEvent> others{};

    for (auto const& text : file.TextEvents)
    {
        if (text.Kind == midifile::TextKind::Lyric && text.TrackIndex == 1)
        {
            auto copy = text;
            copy.TrackIndex = 2;
            copy.Text = "x" + copy.Text;
            others.push_back(std::move(copy));
        }
    }

    VERIFY_ARE_EQUAL(syllables.size(), others.size());
    file.TextEvents.insert(file.TextEvents.end(), others.begin(), others.end());

    auto const imported = ImportStandardMidiFile(file, L"Song.mid");
    VERIFY_IS_TRUE(imported.Lyrics.has_value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Tracks.size());
    VERIFY_IS_TRUE(syllables == imported.Lyrics->Syllables);
    VERIFY_ARE_EQUAL(imported.Tracks[0].Id, imported.Lyrics->TrackId);
    VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Lyrics->Streams.size());
    VERIFY_ARE_EQUAL(size_t{ 0 }, imported.LyricTracksLeftOut);

    auto const& second = imported.Lyrics->Streams.front();
    VERIFY_IS_FALSE(second.Id.empty());
    VERIFY_ARE_NOT_EQUAL(imported.Lyrics->Id, second.Id);
    VERIFY_ARE_EQUAL(imported.Tracks[1].Id, second.TrackId);
    VERIFY_IS_FALSE(second.Channel.has_value());
    VERIFY_ARE_EQUAL(syllables.size(), second.Syllables.size());

    for (size_t i = 0; i < syllables.size(); ++i)
    {
        VerifySyllable(second.Syllables[i], syllables[i].Tick, L"x" + syllables[i].Text, syllables[i].End);
    }

    // The same words twice is one set of words, as before.
    for (auto& text : file.TextEvents)
    {
        if (text.TrackIndex == 2)
        {
            text.Text.erase(0, 1);
        }
    }

    auto const repeated = ImportStandardMidiFile(file, L"Song.mid");
    VERIFY_IS_TRUE(repeated.Lyrics && repeated.Lyrics->Streams.empty());
}
