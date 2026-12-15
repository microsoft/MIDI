// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MusicXmlExportTests.h"

#include "ChordTheory.h"
#include "MusicXmlExport.h"
#include "MusicXmlImport.h"
#include "SequenceSerializer.h"

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Quarter = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // ---- building sequences ----

    Note Played(_In_ int64_t tick, _In_ int64_t length, _In_ uint8_t number, _In_ uint8_t channel = 0)
    {
        Note note{};
        note.Tick = tick;
        note.Length = length;
        note.Channel = channel;
        note.Number = number;
        note.Velocity = 0x8000;
        return note;
    }

    // A track playing one clip, once, from the start, on the notes' channel.
    Track& AddTrack(
        _Inout_ Sequence& sequence,
        _In_ std::wstring const& id,
        _In_ std::wstring const& name,
        _In_ std::vector<Note> notes,
        _In_ int64_t clipLength,
        _In_ uint8_t channel = 0)
    {
        std::stable_sort(notes.begin(), notes.end(), [](Note const& a, Note const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
        });

        Clip clip{};
        clip.Id = L"c-" + id;
        clip.Length = clipLength;
        clip.Loop = false;
        clip.Notes = std::move(notes);
        sequence.Clips.push_back(std::move(clip));

        Track track{};
        track.Id = id;
        track.Name = name;
        track.Destination.Channel = static_cast<int8_t>(channel);

        Placement placement{};
        placement.ClipId = L"c-" + id;
        track.Timeline.push_back(placement);

        sequence.Tracks.push_back(std::move(track));
        return sequence.Tracks.back();
    }

    // ---- exporting and reading back ----

    void LogLeftOut(_In_ MusicXmlLeftOut const& leftOut)
    {
        Log::Comment(String().Format(
            L"Left out: lengths %zu, octave up %zu, out of range %zu, details %zu, crowded %zu, messages %zu, start-up %zu, lanes %zu, "
            L"ramps %zu, ramps as jumps %zu, keys %zu, loose %zu, ruby %zu, lyrics %zu, characters %zu, cut short %d",
            leftOut.UnwrittenLengths, leftOut.PartsWrittenOctaveUp, leftOut.NotesOutOfRange, leftOut.NoteDetails, leftOut.CrowdedParts,
            leftOut.SkippedMessages, leftOut.SkippedStartupMessages, leftOut.SkippedLanes, leftOut.TempoRamps, leftOut.TempoRampsAsJumps,
            leftOut.KeyScalesNotNamed, leftOut.LooseSyllables, leftOut.RubyLeftOut, leftOut.LyricsNotExported, leftOut.UnwritableCharacters,
            leftOut.CutShort ? 1 : 0));
    }

    // Exports, and checks the sequence is just as it was.
    MusicXmlExport Export(
        _In_ Sequence const& sequence,
        _In_ std::vector<std::wstring> const& ids = {},
        _In_ MusicXmlText const& text = {})
    {
        auto const before = WriteSequenceJson(sequence);
        auto exported = ExportMusicXml(sequence, ids, text);

        LogLeftOut(exported.LeftOut);
        VERIFY_IS_TRUE(exported.Succeeded);
        VERIFY_IS_FALSE(exported.Bytes.empty());
        VERIFY_IS_TRUE(before == WriteSequenceJson(sequence));

        return exported;
    }

    // The file as UTF-8, byte for byte, to search.
    std::string Text(_In_ MusicXmlExport const& exported)
    {
        return std::string{ reinterpret_cast<char const*>(exported.Bytes.data()), exported.Bytes.size() };
    }

    size_t Count(_In_ std::string_view text, _In_ std::string_view needle)
    {
        size_t count{ 0 };

        for (auto at = text.find(needle); at != std::string_view::npos; at = text.find(needle, at + needle.size()))
        {
            ++count;
        }

        return count;
    }

    // From <part id="..."> to its </part>.
    std::string_view PartText(_In_ std::string_view text, _In_ std::string_view id)
    {
        auto const open = std::format("<part id=\"{}\">", id);
        auto const start = text.find(open);

        if (start == std::string_view::npos)
        {
            return {};
        }

        auto const end = text.find("</part>", start);
        return text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
    }

    ImportedMusicXml ReadBack(_In_ MusicXmlExport const& exported)
    {
        auto imported = ImportMusicXml(std::span<uint8_t const>{ exported.Bytes }, L"test.musicxml");
        VERIFY_IS_TRUE(imported.Status == MusicXmlStatus::Read);
        return imported;
    }

    // A note as it sounds: where, how long, which note and on which channel.
    struct Sounding
    {
        int64_t Tick{ 0 };
        int64_t Length{ 0 };
        uint8_t Number{ 0 };
        uint8_t Channel{ 0 };

        auto operator<=>(Sounding const&) const = default;
    };

    std::vector<Sounding> SoundingNotes(_In_ std::vector<Note> const& notes)
    {
        std::vector<Sounding> result{};

        for (auto const& note : notes)
        {
            result.push_back(Sounding{ note.Tick, note.Length, note.Number, note.Channel });
        }

        std::sort(result.begin(), result.end());
        return result;
    }

    std::vector<Sounding> ImportedNotes(_In_ ImportedMusicXml const& imported, _In_ size_t index)
    {
        VERIFY_IS_TRUE(index < imported.Tracks.size() && index < imported.Clips.size());

        auto const& track = imported.Tracks[index];
        auto const start = track.Timeline.empty() ? int64_t{ 0 } : track.Timeline.front().Tick;

        auto result = SoundingNotes(imported.Clips[index].Notes);

        for (auto& note : result)
        {
            note.Tick += start;
        }

        return result;
    }

    void VerifySameNotes(_In_ std::vector<Sounding> const& expected, _In_ std::vector<Sounding> const& actual)
    {
        for (size_t i = 0; i < std::max(expected.size(), actual.size()); ++i)
        {
            auto const describe = [](std::vector<Sounding> const& notes, size_t at)
            {
                return at < notes.size() ?
                    std::format(L"{} for {}, note {} on channel {}", notes[at].Tick, notes[at].Length, notes[at].Number, notes[at].Channel) :
                    std::wstring{ L"none" };
            };

            if (i >= expected.size() || i >= actual.size() || expected[i] != actual[i])
            {
                Log::Comment(String().Format(L"Note %zu: expected %s, read %s", i, describe(expected, i).c_str(), describe(actual, i).c_str()));
            }
        }

        VERIFY_ARE_EQUAL(expected.size(), actual.size());
        VERIFY_IS_TRUE(expected == actual);
    }

    // ---- fixtures for a separate MusicXML reader ----

    struct FixturePart
    {
        std::wstring Id{};
        bool Percussion{ false };
        bool WrittenOctaveUp{ false };
        std::vector<Sounding> Notes{};
    };

    struct FixtureLyrics
    {
        std::wstring Part{};

        // The syllables sung on notes, which a reader finds on the note at each tick.
        std::vector<std::pair<int64_t, std::wstring>> Syllables{};
    };

    // JSON text with everything outside printable ASCII as \u escapes, one for each UTF-16 unit,
    // so the file is plain ASCII.
    void AppendJsonString(_Inout_ std::string& json, _In_ std::wstring_view text)
    {
        json += '"';

        for (auto const c : text)
        {
            if (c == L'"' || c == L'\\')
            {
                json += '\\';
                json += static_cast<char>(c);
            }
            else if (c >= 0x20 && c < 0x7F)
            {
                json += static_cast<char>(c);
            }
            else
            {
                json += std::format("\\u{:04x}", static_cast<unsigned>(c));
            }
        }

        json += '"';
    }

    std::set<int> ChordPitchClassSet(_In_ ChordEvent const& chord)
    {
        std::set<int> result{};

        for (auto const pitchClass : midiapp::ChordPitchClasses(midiapp::ChordSymbol{ chord.Root, chord.Type, chord.Bass }))
        {
            result.insert(pitchClass % 12);
        }

        if (chord.Bass)
        {
            result.insert(*chord.Bass % 12);
        }

        return result;
    }

    // What the score should hold, for the reader: every part's sounding notes, the tempo map and
    // meters as the sequence has them, the lyrics and the chords.
    std::string FixtureJson(
        _In_ std::wstring_view name,
        _In_ Sequence const& sequence,
        _In_ std::vector<FixturePart> const& parts,
        _In_opt_ FixtureLyrics const* lyrics,
        _In_ std::wstring_view chordPart)
    {
        std::string json{ "{\"name\":" };
        AppendJsonString(json, name);
        json += std::format(",\"ticksPerQuarter\":{},\"parts\":[", TicksPerQuarterNote);

        for (size_t p = 0; p < parts.size(); ++p)
        {
            auto const& part = parts[p];

            json += p == 0 ? "{\"id\":" : ",{\"id\":";
            AppendJsonString(json, part.Id);
            json += std::format(",\"percussion\":{},\"writtenOctaveUp\":{},\"notes\":[", part.Percussion, part.WrittenOctaveUp);

            for (size_t n = 0; n < part.Notes.size(); ++n)
            {
                auto const& note = part.Notes[n];
                json += std::format("{}[{},{},{},{}]", n == 0 ? "" : ",", note.Tick, note.Length, note.Number, note.Channel);
            }

            json += "]}";
        }

        json += "],\"tempo\":[";

        for (size_t i = 0; i < sequence.Tempo.size(); ++i)
        {
            auto const& point = sequence.Tempo[i];
            json += std::format("{}[{},{},{}]", i == 0 ? "" : ",", point.Tick, point.BeatsPerMinute, point.RampToNext);
        }

        json += "],\"meter\":[";

        for (size_t i = 0; i < sequence.Meter.size(); ++i)
        {
            auto const& change = sequence.Meter[i];
            json += std::format("{}[{},{},{}]", i == 0 ? "" : ",", change.Tick, change.Numerator, change.Denominator);
        }

        json += "],\"lyrics\":";

        if (lyrics != nullptr)
        {
            json += "{\"part\":";
            AppendJsonString(json, lyrics->Part);
            json += ",\"syllables\":[";

            for (size_t i = 0; i < lyrics->Syllables.size(); ++i)
            {
                json += std::format("{}[{},", i == 0 ? "" : ",", lyrics->Syllables[i].first);
                AppendJsonString(json, lyrics->Syllables[i].second);
                json += ']';
            }

            json += "]}";
        }
        else
        {
            json += "null";
        }

        json += ",\"chords\":";

        if (!chordPart.empty() && sequence.Harmony)
        {
            json += "{\"part\":";
            AppendJsonString(json, chordPart);
            json += ",\"items\":[";

            auto const& chords = sequence.Harmony->Chords;

            for (size_t i = 0; i < chords.size(); ++i)
            {
                auto const& chord = chords[i];
                json += std::format("{}[{},{},{},[", i == 0 ? "" : ",", chord.Tick, chord.Length, chord.Root);

                bool first{ true };

                for (auto const pitchClass : ChordPitchClassSet(chord))
                {
                    json += std::format("{}{}", first ? "" : ",", pitchClass);
                    first = false;
                }

                json += chord.Bass ? std::format("],{}]", *chord.Bass) : std::string{ "],null]" };
            }

            json += "]}";
        }
        else
        {
            json += "null";
        }

        json += "}\n";
        return json;
    }

    // Saves the score and what it should hold when MIDI_SEQUENCER_MUSICXML_FIXTURES names a
    // folder. Otherwise does nothing.
    void SaveFixture(
        _In_ std::wstring const& name,
        _In_ MusicXmlExport const& exported,
        _In_ Sequence const& sequence,
        _In_ std::vector<FixturePart> const& parts,
        _In_opt_ FixtureLyrics const* lyrics = nullptr,
        _In_ std::wstring_view chordPart = {})
    {
        wchar_t* folder{ nullptr };
        size_t length{ 0 };

        if (_wdupenv_s(&folder, &length, L"MIDI_SEQUENCER_MUSICXML_FIXTURES") != 0 || folder == nullptr)
        {
            return;
        }

        std::filesystem::path const directory{ folder };
        free(folder);

        if (directory.empty())
        {
            return;
        }

        std::error_code error{};
        std::filesystem::create_directories(directory, error);

        {
            std::ofstream score{ directory / (name + L".musicxml"), std::ios::binary };
            score.write(reinterpret_cast<char const*>(exported.Bytes.data()), static_cast<std::streamsize>(exported.Bytes.size()));
            VERIFY_IS_TRUE(score.good());
        }

        {
            std::ofstream expected{ directory / (name + L".expected.json"), std::ios::binary };
            expected << FixtureJson(name, sequence, parts, lyrics, chordPart);
            VERIFY_IS_TRUE(expected.good());
        }

        Log::Comment(String().Format(L"Saved fixture %s", name.c_str()));
    }

    // ---- MusicXML 4.0's chord kinds, from the specification ----
    //
    // https://www.w3.org/2021/06/musicxml40/musicxml-reference/data-types/kind-value/ gives each
    // kind's degrees, and the degree-alter and degree-type elements say how a degree changes one:
    // an added degree is altered from where it is in a dominant chord, an altered one from where
    // it is in the kind.

    using Degrees = std::map<int, int>;     // degree, semitones above the root

    Degrees With(_In_ Degrees degrees, _In_ std::initializer_list<std::pair<int, int>> more)
    {
        for (auto const& [degree, semitones] : more)
        {
            degrees[degree] = semitones;
        }

        return degrees;
    }

    std::map<std::wstring_view, Degrees> SpecificationKinds()
    {
        Degrees const major{ { 1, 0 }, { 3, 4 }, { 5, 7 } };
        Degrees const minor{ { 1, 0 }, { 3, 3 }, { 5, 7 } };
        auto const dominant = With(major, { { 7, 10 } });
        auto const majorSeventh = With(major, { { 7, 11 } });
        auto const minorSeventh = With(minor, { { 7, 10 } });

        return {
            { L"major", major },
            { L"minor", minor },
            { L"augmented", { { 1, 0 }, { 3, 4 }, { 5, 8 } } },
            { L"diminished", { { 1, 0 }, { 3, 3 }, { 5, 6 } } },
            { L"dominant", dominant },
            { L"major-seventh", majorSeventh },
            { L"minor-seventh", minorSeventh },
            { L"diminished-seventh", { { 1, 0 }, { 3, 3 }, { 5, 6 }, { 7, 9 } } },
            { L"augmented-seventh", { { 1, 0 }, { 3, 4 }, { 5, 8 }, { 7, 10 } } },
            { L"half-diminished", { { 1, 0 }, { 3, 3 }, { 5, 6 }, { 7, 10 } } },
            { L"major-minor", With(minor, { { 7, 11 } }) },
            { L"major-sixth", With(major, { { 6, 9 } }) },
            { L"minor-sixth", With(minor, { { 6, 9 } }) },
            { L"dominant-ninth", With(dominant, { { 9, 14 } }) },
            { L"major-ninth", With(majorSeventh, { { 9, 14 } }) },
            { L"minor-ninth", With(minorSeventh, { { 9, 14 } }) },
            { L"dominant-11th", With(dominant, { { 9, 14 }, { 11, 17 } }) },
            { L"major-11th", With(majorSeventh, { { 9, 14 }, { 11, 17 } }) },
            { L"minor-11th", With(minorSeventh, { { 9, 14 }, { 11, 17 } }) },
            { L"dominant-13th", With(dominant, { { 9, 14 }, { 11, 17 }, { 13, 21 } }) },
            { L"major-13th", With(majorSeventh, { { 9, 14 }, { 11, 17 }, { 13, 21 } }) },
            { L"minor-13th", With(minorSeventh, { { 9, 14 }, { 11, 17 }, { 13, 21 } }) },
            { L"suspended-second", { { 1, 0 }, { 2, 2 }, { 5, 7 } } },
            { L"suspended-fourth", { { 1, 0 }, { 4, 5 }, { 5, 7 } } },
            { L"power", { { 1, 0 }, { 5, 7 } } },
        };
    }

    // The pitch classes above the root a kind and its degrees spell, or none when the kind isn't
    // one of the specification's or a degree it alters isn't in the kind.
    std::set<int> SpecificationPitchClasses(_In_ MusicXmlChordKind const& kind)
    {
        Degrees const dominant{ { 1, 0 }, { 2, 2 }, { 3, 4 }, { 4, 5 }, { 5, 7 }, { 6, 9 }, { 7, 10 }, { 9, 14 }, { 11, 17 }, { 13, 21 } };

        auto const kinds = SpecificationKinds();
        auto const found = kinds.find(kind.Kind);

        if (found == kinds.end())
        {
            return {};
        }

        auto degrees = found->second;

        for (auto const& degree : kind.Degrees)
        {
            switch (degree.Type)
            {
            case MusicXmlDegreeType::Add:
                if (auto const base = dominant.find(degree.Value); base != dominant.end())
                {
                    degrees[degree.Value] = base->second + degree.Alter;
                }
                else
                {
                    return {};
                }
                break;

            case MusicXmlDegreeType::Alter:
                if (auto const there = degrees.find(degree.Value); there != degrees.end())
                {
                    there->second += degree.Alter;
                }
                else
                {
                    return {};
                }
                break;

            case MusicXmlDegreeType::Subtract:
                if (degrees.erase(degree.Value) == 0)
                {
                    return {};
                }
                break;
            }
        }

        std::set<int> result{};

        for (auto const& [degree, semitones] : degrees)
        {
            result.insert(((semitones % 12) + 12) % 12);
        }

        return result;
    }

    int LetterPitchClass(_In_ wchar_t step)
    {
        switch (step)
        {
        case L'C': return 0;
        case L'D': return 2;
        case L'E': return 4;
        case L'F': return 5;
        case L'G': return 7;
        case L'A': return 9;
        case L'B': return 11;
        default: return -100;
        }
    }
}

void MusicXmlExportTests::HeaderAndPartsAreTheSameEveryTime()
{
    Sequence sequence{};
    AddTrack(sequence, L"t1", L"Piano", { Played(0, Bar, 60) }, Bar);
    AddTrack(sequence, L"t2", L"Bass", { Played(0, Bar, 36) }, Bar);
    AddTrack(sequence, L"t3", L"Strings", { Played(0, Bar, 67) }, Bar);

    // t3 goes in a folder, which is exported as the tracks in it.
    Track folder{};
    folder.Id = L"f";
    folder.IsFolder = true;
    folder.Name = L"Folder";
    folder.Children.push_back(std::move(sequence.Tracks.back()));
    sequence.Tracks.pop_back();
    sequence.Tracks.push_back(std::move(folder));

    MusicXmlText text{};
    text.Title = L"Song & Dance";
    text.Composer = L"Pete";
    text.Copyright = L"\u00A9 2026 Contoso";
    text.Software = L"Windows MIDI Sequencer";

    auto const exported = Export(sequence, {}, text);
    auto const xml = Text(exported);

    VERIFY_IS_TRUE(xml.starts_with("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<score-partwise version=\"4.0\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<work-title>Song &amp; Dance</work-title>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<creator type=\"composer\">Pete</creator>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<rights>\xC2\xA9 2026 Contoso</rights>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<software>Windows MIDI Sequencer</software>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<supports element=\"accidental\" type=\"no\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<supports element=\"beam\" type=\"no\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<supports element=\"stem\" type=\"no\"/>"));

    // Parts in the order the tracks are drawn, and none for the folder itself.
    VERIFY_ARE_EQUAL(size_t{ 3 }, Count(xml, "<score-part "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<score-part id=\"P1\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<score-part id=\"P2\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<score-part id=\"P3\">"));
    VERIFY_IS_TRUE(xml.find("<part-name>Piano</part-name>") < xml.find("<part-name>Bass</part-name>"));
    VERIFY_IS_TRUE(xml.find("<part-name>Bass</part-name>") < xml.find("<part-name>Strings</part-name>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<part-name>Folder</part-name>"));
    VERIFY_ARE_EQUAL(size_t{ 3 }, Count(xml, "<divisions>1</divisions>"));

    // The same bytes every time.
    VERIFY_IS_TRUE(exported.Bytes == Export(sequence, {}, text).Bytes);

    auto const imported = ReadBack(exported);
    VERIFY_IS_TRUE(imported.HadDoctype);
    VERIFY_IS_TRUE(imported.Title == text.Title);
    VERIFY_IS_TRUE(imported.Copyright == text.Copyright);
    VERIFY_ARE_EQUAL(size_t{ 3 }, imported.Tracks.size());
    VERIFY_IS_TRUE(imported.Tracks[0].Name == L"Piano");
    VERIFY_IS_TRUE(imported.Tracks[1].Name == L"Bass");
    VERIFY_IS_TRUE(imported.Tracks[2].Name == L"Strings");
    VerifySameNotes({ Sounding{ 0, Bar, 36, 0 } }, ImportedNotes(imported, 1));

    // Only the tracks asked for.
    auto const bass = Text(Export(sequence, { L"t2" }, text));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(bass, "<score-part "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(bass, "<part-name>Bass</part-name>"));

    auto const inFolder = Text(Export(sequence, { L"f" }, text));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(inFolder, "<score-part "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(inFolder, "<part-name>Strings</part-name>"));

    SaveFixture(L"header", exported, sequence, {
        FixturePart{ L"P1", false, false, { Sounding{ 0, Bar, 60, 0 } } },
        FixturePart{ L"P2", false, false, { Sounding{ 0, Bar, 36, 0 } } },
        FixturePart{ L"P3", false, false, { Sounding{ 0, Bar, 67, 0 } } } });
}

void MusicXmlExportTests::TimingIsExactWithTiesAndDurations()
{
    // A note across the bar line, and a note 7 ticks long, which is no note value: it's written
    // with its exact duration, as is the rest after it.
    Sequence sequence{};
    std::vector<Note> const notes{ Played(3 * Quarter, 2 * Quarter, 60), Played(5 * Quarter, 7, 62) };
    AddTrack(sequence, L"t1", L"Lead", notes, 2 * Bar);

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<divisions>960</divisions>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<measure "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<tie type=\"start\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<tie type=\"stop\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<tied type=\"start\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<tied type=\"stop\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<duration>7</duration>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, exported.LeftOut.UnwrittenLengths);
    VERIFY_IS_FALSE(exported.LeftOut.CutShort);

    VerifySameNotes(SoundingNotes(notes), ImportedNotes(ReadBack(exported), 0));

    SaveFixture(L"timing", exported, sequence, { FixturePart{ L"P1", false, false, SoundingNotes(notes) } });
}

void MusicXmlExportTests::OverlappingNotesGoInVoices()
{
    // Two notes together are a chord. A third starting under them goes in a voice of its own.
    {
        Sequence sequence{};
        std::vector<Note> const notes{ Played(0, 2 * Quarter, 60), Played(0, 2 * Quarter, 67), Played(Quarter, 2 * Quarter, 64) };
        AddTrack(sequence, L"t1", L"Keys", notes, Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<chord/>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<backup>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<forward>"));
        VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<voice>2</voice>"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.CrowdedParts);

        VerifySameNotes(SoundingNotes(notes), ImportedNotes(ReadBack(exported), 0));

        SaveFixture(L"overlaps", exported, sequence, { FixturePart{ L"P1", false, false, SoundingNotes(notes) } });
    }

    // Five staggered notes need five voices: every one is kept, and the part is counted as
    // crowded.
    {
        Sequence sequence{};
        std::vector<Note> notes{};
        uint8_t number{ 60 };

        for (int64_t start = 0; start <= 960; start += 240)
        {
            notes.push_back(Played(start, Bar, number));
            number = static_cast<uint8_t>(number + (number == 64 ? 1 : 2));
        }

        AddTrack(sequence, L"t1", L"Pad", notes, 2 * Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_IS_TRUE(Count(xml, "<voice>5</voice>") > 0);
        VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.CrowdedParts);

        VerifySameNotes(SoundingNotes(notes), ImportedNotes(ReadBack(exported), 0));

        SaveFixture(L"crowded", exported, sequence, { FixturePart{ L"P1", false, false, SoundingNotes(notes) } });
    }
}

void MusicXmlExportTests::MeterChangesStartMeasures()
{
    Sequence sequence{};
    sequence.Meter = { MeterChange{ 0, 4, 4 }, MeterChange{ Bar, 3, 4 }, MeterChange{ Bar + 3 * Quarter, 6, 8 } };

    std::vector<Note> const notes{ Played(0, Bar, 60), Played(Bar, 3 * Quarter, 62), Played(Bar + 3 * Quarter, 3 * Quarter, 64) };
    AddTrack(sequence, L"t1", L"Lead", notes, Bar + 6 * Quarter);

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 3 }, Count(xml, "<measure "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<beats>4</beats>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<beats>3</beats>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<beats>6</beats>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<beat-type>4</beat-type>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<beat-type>8</beat-type>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.UnwrittenLengths);

    auto const imported = ReadBack(exported);
    VERIFY_IS_TRUE(imported.Meter == sequence.Meter);
    VerifySameNotes(SoundingNotes(notes), ImportedNotes(imported, 0));

    SaveFixture(L"meter", exported, sequence, { FixturePart{ L"P1", false, false, SoundingNotes(notes) } });
}

void MusicXmlExportTests::TempoRampsBecomeHiddenSteps()
{
    // 60 to 120 over a bar: a hidden step every 40 ticks (a MIDI clock), at the tempo the ramp
    // has there, between the marks shown at each end.
    Sequence sequence{};
    sequence.Tempo = { TempoPoint{ 0, 60.0, true }, TempoPoint{ Bar, 120.0, false } };

    std::vector<Note> const notes{ Played(0, 2 * Bar, 60) };
    AddTrack(sequence, L"t1", L"Lead", notes, 2 * Bar);

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 95 }, Count(xml, "<metronome print-object=\"no\">"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<metronome>"));
    VERIFY_ARE_EQUAL(size_t{ 97 }, Count(xml, "<sound tempo="));
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.TempoRamps);
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.TempoRampsAsJumps);

    auto const imported = ReadBack(exported);
    VERIFY_ARE_EQUAL(size_t{ 97 }, imported.Tempo.size());

    for (size_t i = 0; i < imported.Tempo.size(); ++i)
    {
        auto const& point = imported.Tempo[i];
        auto const expected = 60.0 + 0.625 * static_cast<double>(i);

        if (point.Tick != static_cast<int64_t>(i) * 40 || std::abs(point.BeatsPerMinute - expected) > 0.01)
        {
            Log::Comment(String().Format(L"Tempo %zu: %lld at %f, expected %lld at %f", i, point.Tick, point.BeatsPerMinute, static_cast<int64_t>(i) * 40, expected));
        }

        VERIFY_ARE_EQUAL(static_cast<int64_t>(i) * 40, point.Tick);
        VERIFY_IS_TRUE(std::abs(point.BeatsPerMinute - expected) <= 0.01);
    }

    VerifySameNotes(SoundingNotes(notes), ImportedNotes(imported, 0));

    SaveFixture(L"tempo-ramp", exported, sequence, { FixturePart{ L"P1", false, false, SoundingNotes(notes) } });
}

void MusicXmlExportTests::TempoRampsPastTheBudgetJump()
{
    // 17 ramps of 4095 steps each: 16 fit in the 65536 step budget, and the last is written as a
    // jump at each end, and counted.
    Sequence sequence{};
    sequence.Tempo.clear();

    for (int64_t i = 0; i < 18; ++i)
    {
        sequence.Tempo.push_back(TempoPoint{ i * 163840, i % 2 == 0 ? 60.0 : 120.0, i < 17 });
    }

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 16 * 4095 }, Count(xml, "<metronome print-object=\"no\">"));
    VERIFY_ARE_EQUAL(size_t{ 18 }, Count(xml, "<metronome>"));
    VERIFY_ARE_EQUAL(size_t{ 16 }, exported.LeftOut.TempoRamps);
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.TempoRampsAsJumps);
    VERIFY_IS_FALSE(exported.LeftOut.CutShort);
}

void MusicXmlExportTests::KeysAndModes()
{
    Sequence sequence{};
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys = {
        KeyChange{ 0, 2, ScaleKind::Major },
        KeyChange{ Bar, 9, ScaleKind::Dorian },
        KeyChange{ 2 * Bar, 0, ScaleKind::MajorPentatonic } };

    AddTrack(sequence, L"t1", L"Lead", { Played(0, 3 * Bar, 60) }, 3 * Bar);

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    // D major, A Dorian (G major's notes) and C major pentatonic, which MusicXML has no mode for:
    // written as C major and counted.
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<fifths>2</fifths>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<fifths>1</fifths>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<fifths>0</fifths>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<mode>major</mode>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<mode>dorian</mode>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.KeyScalesNotNamed);

    auto const imported = ReadBack(exported);
    VERIFY_IS_TRUE(imported.Harmony.has_value());
    VERIFY_ARE_EQUAL(size_t{ 3 }, imported.Harmony->Keys.size());
    VERIFY_IS_TRUE(imported.Harmony->Keys[0] == (KeyChange{ 0, 2, ScaleKind::Major }));
    VERIFY_IS_TRUE(imported.Harmony->Keys[1] == (KeyChange{ Bar, 9, ScaleKind::Dorian }));
    VERIFY_IS_TRUE(imported.Harmony->Keys[2] == (KeyChange{ 2 * Bar, 0, ScaleKind::Major }));

    // Drums have no key.
    Sequence drums{};
    drums.Harmony = sequence.Harmony;
    AddTrack(drums, L"t1", L"Drums", { Played(0, Quarter, 36, 9) }, 3 * Bar, 9);

    auto const drumExport = Export(drums);
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(Text(drumExport), "<fifths>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, drumExport.LeftOut.KeyScalesNotNamed);
}

void MusicXmlExportTests::PitchesAreSpelledInTheKey()
{
    // Every note in every key spells back to itself, with at most one sharp or flat, never B♯,
    // and in octaves 9 and below.
    size_t wrong{ 0 };

    auto const check = [&wrong](uint8_t number, KeyChange const* key)
    {
        auto const pitch = SpellMusicXmlPitch(number, key);
        auto const sounds = (pitch.Octave + 1) * 12 + LetterPitchClass(pitch.Step) + pitch.Alter;

        bool const right = sounds == number &&
            pitch.Alter >= -1 && pitch.Alter <= 1 &&
            !(pitch.Step == L'B' && pitch.Alter > 0) &&
            (number % 12 != 0 || (pitch.Step == L'C' && pitch.Alter == 0)) &&
            pitch.Octave >= -1 && pitch.Octave <= 9;

        if (!right)
        {
            if (++wrong <= 10)
            {
                Log::Comment(String().Format(L"Note %u in %s: %c alter %d octave %d", number,
                    key == nullptr ? L"no key" : std::format(L"root {} scale {}", key->Root, static_cast<int>(key->Scale)).c_str(),
                    pitch.Step, pitch.Alter, pitch.Octave));
            }
        }
    };

    for (int number = 0; number < 128; ++number)
    {
        check(static_cast<uint8_t>(number), nullptr);

        for (uint8_t root = 0; root < 12; ++root)
        {
            for (size_t scale = 0; scale < midiapp::ScaleKindCount; ++scale)
            {
                KeyChange const key{ 0, root, static_cast<ScaleKind>(scale) };
                check(static_cast<uint8_t>(number), &key);
            }
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 0 }, wrong);

    // G♭ major's six flats spell B as C♭, an octave up from where B is.
    KeyChange const gFlat{ 0, 6, ScaleKind::Major };
    VERIFY_IS_TRUE(SpellMusicXmlPitch(11, &gFlat) == (MusicXmlPitch{ L'C', -1, 0 }));
    VERIFY_IS_TRUE(SpellMusicXmlPitch(71, &gFlat) == (MusicXmlPitch{ L'C', -1, 5 }));
    VERIFY_IS_TRUE(SpellMusicXmlPitch(0, nullptr) == (MusicXmlPitch{ L'C', 0, -1 }));
    VERIFY_IS_TRUE(SpellMusicXmlPitch(60, nullptr) == (MusicXmlPitch{ L'C', 0, 4 }));
    VERIFY_IS_TRUE(SpellMusicXmlPitch(127, nullptr) == (MusicXmlPitch{ L'G', 0, 9 }));
}

void MusicXmlExportTests::LowPartsAreWrittenAnOctaveUp()
{
    // B-1, below a score's lowest octave: written as B0, with a transposition saying it sounds an
    // octave lower.
    {
        Sequence sequence{};
        AddTrack(sequence, L"t1", L"Bass", { Played(0, Bar, 11) }, Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.PartsWrittenOctaveUp);
        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.NotesOutOfRange);
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<diatonic>0</diatonic>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<chromatic>0</chromatic>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<octave-change>-1</octave-change>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<step>B</step>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<octave>0</octave>"));

        VerifySameNotes({ Sounding{ 0, Bar, 11, 0 } }, ImportedNotes(ReadBack(exported), 0));
    }

    // In G♭ major the same note is C♭0, which a score can write as it is.
    {
        Sequence sequence{};
        sequence.Harmony = HarmonyTrack{};
        sequence.Harmony->Keys = { KeyChange{ 0, 6, ScaleKind::Major } };
        AddTrack(sequence, L"t1", L"Bass", { Played(0, Bar, 11) }, Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.PartsWrittenOctaveUp);
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<octave-change>"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<transpose>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<step>C</step>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<alter>-1</alter>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<octave>0</octave>"));

        VerifySameNotes({ Sounding{ 0, Bar, 11, 0 } }, ImportedNotes(ReadBack(exported), 0));

        SaveFixture(L"low-part-flat-key", exported, sequence, { FixturePart{ L"P1", false, false, { Sounding{ 0, Bar, 11, 0 } } } });
    }

    // MIDI's lowest and highest B: written an octave up, the high one is B9, still in range.
    {
        Sequence sequence{};
        std::vector<Note> const notes{ Played(0, Bar, 0), Played(Bar, Bar, 119) };
        AddTrack(sequence, L"t1", L"Wide", notes, 2 * Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.PartsWrittenOctaveUp);
        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.NotesOutOfRange);
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<octave-change>-1</octave-change>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<octave>9</octave>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<octave>0</octave>"));

        VerifySameNotes(SoundingNotes(notes), ImportedNotes(ReadBack(exported), 0));

        SaveFixture(L"low-part", exported, sequence, { FixturePart{ L"P1", false, true, SoundingNotes(notes) } });
    }

    // A part that needs both ends at once: C9 can't go an octave up, so B-1 is left out and
    // counted, and nothing is transposed.
    {
        Sequence sequence{};
        AddTrack(sequence, L"t1", L"Both ends", { Played(0, Bar, 11), Played(Bar, Bar, 120) }, 2 * Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.PartsWrittenOctaveUp);
        VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.NotesOutOfRange);
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<octave-change>"));

        VerifySameNotes({ Sounding{ Bar, Bar, 120, 0 } }, ImportedNotes(ReadBack(exported), 0));

        // The reader should find only the note that was kept.
        SaveFixture(L"both-ends", exported, sequence, { FixturePart{ L"P1", false, false, { Sounding{ Bar, Bar, 120, 0 } } } });
    }

    // In a sharp key, C0 is still C0, never B♯ an octave down, so the part isn't moved, and the B
    // and C on each side of every octave line keep their octaves.
    {
        Sequence sequence{};
        sequence.Harmony = HarmonyTrack{};
        sequence.Harmony->Keys = { KeyChange{ 0, 11, ScaleKind::Major } };

        std::vector<Note> const notes{
            Played(0, Quarter, 12), Played(Quarter, Quarter, 23), Played(2 * Quarter, Quarter, 24),
            Played(3 * Quarter, Quarter, 35), Played(Bar, Quarter, 36), Played(Bar + Quarter, Quarter, 127) };
        AddTrack(sequence, L"t1", L"Sharp key", notes, 2 * Bar);

        auto const exported = Export(sequence);
        auto const xml = Text(exported);

        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.PartsWrittenOctaveUp);
        VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.NotesOutOfRange);
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<octave-change>"));

        VerifySameNotes(SoundingNotes(notes), ImportedNotes(ReadBack(exported), 0));

        SaveFixture(L"sharp-key-octave-lines", exported, sequence, { FixturePart{ L"P1", false, false, SoundingNotes(notes) } });
    }
}

void MusicXmlExportTests::DrumsKeepEveryNoteNumber()
{
    // Every note number on channel 10, the drum channel, is an instrument of the part, written by
    // its number: even 0 to 11, which have no place on a staff.
    Sequence sequence{};
    std::vector<Note> notes{};

    for (int number = 0; number < 128; ++number)
    {
        notes.push_back(Played(number * Quarter, Quarter, static_cast<uint8_t>(number), 9));
    }

    AddTrack(sequence, L"t1", L"Drums", notes, 128 * Quarter, 9);

    MusicXmlText text{};
    text.DrumNames = { DrumName{ 36, L"Kick" } };

    auto const exported = Export(sequence, {}, text);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<sign>percussion</sign>"));
    VERIFY_ARE_EQUAL(size_t{ 128 }, Count(xml, "<midi-unpitched>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<instruments>128</instruments>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<instrument-name>Kick</instrument-name>"));
    VERIFY_ARE_EQUAL(size_t{ 12 }, Count(xml, "<unpitched/>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<pitch>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.NotesOutOfRange);
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.PartsWrittenOctaveUp);

    VerifySameNotes(SoundingNotes(notes), ImportedNotes(ReadBack(exported), 0));

    SaveFixture(L"drums", exported, sequence, { FixturePart{ L"P1", true, false, SoundingNotes(notes) } });
}

void MusicXmlExportTests::NotationOverrideChoosesTheStaff()
{
    // On channel 10, Auto writes drums and Pitched writes pitches.
    {
        Sequence sequence{};
        AddTrack(sequence, L"t1", L"Bells", { Played(0, Quarter, 76, 9) }, Bar, 9);

        auto const automatic = Text(Export(sequence));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(automatic, "<unpitched>"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(automatic, "<pitch>"));

        sequence.Tracks[0].Notation = TrackNotation::Pitched;

        auto const pitched = Export(sequence);
        auto const xml = Text(pitched);
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<unpitched"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<pitch>"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<midi-unpitched>"));

        VerifySameNotes({ Sounding{ 0, Quarter, 76, 9 } }, ImportedNotes(ReadBack(pitched), 0));
    }

    // On another channel, Auto writes pitches and Percussion writes drums.
    {
        Sequence sequence{};
        AddTrack(sequence, L"t1", L"Kit", { Played(0, Quarter, 38, 0) }, Bar, 0);

        auto const automatic = Text(Export(sequence));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(automatic, "<pitch>"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(automatic, "<unpitched"));

        sequence.Tracks[0].Notation = TrackNotation::Percussion;

        auto const percussion = Export(sequence);
        auto const xml = Text(percussion);
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<unpitched>"));
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<pitch>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<midi-unpitched>39</midi-unpitched>"));
        VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<midi-channel>1</midi-channel>"));

        VerifySameNotes({ Sounding{ 0, Quarter, 38, 0 } }, ImportedNotes(ReadBack(percussion), 0));
    }
}

void MusicXmlExportTests::ExportedTagsMergeIntoTheSongAndUndo()
{
    Sequence source{};
    AddTrack(source, L"piano", L"Piano", { Played(0, Bar, 60) }, Bar).Tags = { { Quarter + 7, L"Tr\u00E8s doux " } };
    Track cues{};
    cues.Id = L"cues";
    cues.Name = L"Cues";
    cues.Tags = { { Bar + 17, L"Lights <up>" } };
    source.Tracks.push_back(std::move(cues));
    source.Tags = { { Quarter + 7, L"Bridge & coda" }, { Quarter + 7, L"Bridge & coda" } };
    auto imported = ReadBack(Export(source));

    Sequence song{};
    AddTrack(song, L"bass", L"Bass", { Played(0, Bar, 48) }, Bar).Tags = { { 1, L"Count in" } };
    song.Tags = { { Quarter + 7, L"Existing", 0x123456u }, { Bar, L"End" } };
    auto const before = WriteSequenceJson(song);
    auto tracksBefore = song.Tracks;
    ChangeList changes{};
    AppendMusicXmlParts(song, imported, changes);
    changes.push_back(MakeTracksChange(std::move(tracksBefore), song.Tracks));
    UndoStack history{};
    history.Commit(L"Import", std::move(changes));

    auto expectedTags = source.Tags;
    expectedTags.insert(expectedTags.begin(), Tag{ Quarter + 7, L"Existing", 0x123456u });
    expectedTags.push_back(Tag{ Bar, L"End" });
    VERIFY_IS_TRUE(song.Tags == expectedTags);
    VERIFY_ARE_EQUAL(size_t{ 3 }, song.Tracks.size());
    VERIFY_IS_TRUE(song.Tracks.at(1).Tags == source.Tracks.at(0).Tags);
    VERIFY_IS_TRUE(song.Tracks.at(2).Tags == source.Tracks.at(1).Tags);
    VERIFY_IS_TRUE(song.Tracks.at(2).Timeline.empty());
    VERIFY_ARE_EQUAL(size_t{ 2 }, song.Clips.size());
    auto const after = WriteSequenceJson(song);
    VERIFY_IS_TRUE(history.Undo(song));
    VERIFY_IS_TRUE(WriteSequenceJson(song) == before);
    VERIFY_IS_TRUE(history.Redo(song));
    VERIFY_IS_TRUE(WriteSequenceJson(song) == after);
}

void MusicXmlExportTests::LyricsGoOnTheSingingPart()
{
    Sequence sequence{};
    std::vector<Note> const voice{
        Played(0, Quarter, 60), Played(Quarter, Quarter, 62), Played(2 * Quarter, Quarter, 64),
        Played(3 * Quarter, Quarter, 65), Played(Bar, Quarter, 67), Played(Bar + Quarter, Quarter, 69) };
    std::vector<Note> const piano{ Played(0, 2 * Bar, 48) };

    AddTrack(sequence, L"t1", L"Voice", voice, 2 * Bar);
    AddTrack(sequence, L"t2", L"Piano", piano, 2 * Bar);

    LyricsTrack lyrics{};
    lyrics.Language = L"en";
    lyrics.TrackId = L"t1";
    lyrics.Syllables = {
        Lyric{ 0, L"hel", LyricEnd::None },
        Lyric{ Quarter, L"lo", LyricEnd::Word },
        Lyric{ 2 * Quarter, L"sing", LyricEnd::None },
        Lyric{ 3 * Quarter, L"", LyricEnd::None },
        Lyric{ Bar, L"", LyricEnd::Line },
        Lyric{ Bar + Quarter, L"la", LyricEnd::Paragraph, L"\u3089" },
        Lyric{ Bar + 2 * Quarter, L"oh", LyricEnd::Word } };
    sequence.Lyrics = lyrics;

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<syllabic>begin</syllabic>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<syllabic>end</syllabic>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<syllabic>single</syllabic>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<syllabic>middle</syllabic>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<extend type=\"start\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<extend type=\"continue\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<extend type=\"stop\"/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<end-line/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<end-paragraph/>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<words xml:lang=\"en\">oh</words>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(PartText(xml, "P2"), "<lyric"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.LooseSyllables);
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.RubyLeftOut);
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.LeftOut.LyricsNotExported);

    auto const imported = ReadBack(exported);
    VERIFY_IS_TRUE(imported.Lyrics.has_value());

    auto const& read = imported.Lyrics->Syllables;
    std::vector<std::pair<int64_t, std::wstring>> const expected{
        { 0, L"hel" }, { Quarter, L"lo" }, { 2 * Quarter, L"sing" }, { 3 * Quarter, L"" }, { Bar, L"" }, { Bar + Quarter, L"la" } };

    for (size_t i = 0; i < read.size(); ++i)
    {
        Log::Comment(String().Format(L"Syllable %zu: %lld \"%s\" end %d", i, read[i].Tick, read[i].Text.c_str(), static_cast<int>(read[i].End)));
    }

    VERIFY_ARE_EQUAL(expected.size(), read.size());

    for (size_t i = 0; i < expected.size(); ++i)
    {
        VERIFY_ARE_EQUAL(expected[i].first, read[i].Tick);
        VERIFY_IS_TRUE(expected[i].second == read[i].Text);
    }

    VERIFY_IS_TRUE(read[1].End == LyricEnd::Word);
    VERIFY_IS_TRUE(read[2].End == LyricEnd::Line);
    VERIFY_IS_TRUE(read[5].End == LyricEnd::Paragraph);

    VerifySameNotes(SoundingNotes(voice), ImportedNotes(imported, 0));
    VerifySameNotes(SoundingNotes(piano), ImportedNotes(imported, 1));

    FixtureLyrics const fixtureLyrics{ L"P1", { { 0, L"hel" }, { Quarter, L"lo" }, { 2 * Quarter, L"sing" }, { Bar + Quarter, L"la" } } };
    SaveFixture(L"lyrics", exported, sequence, {
        FixturePart{ L"P1", false, false, SoundingNotes(voice) },
        FixturePart{ L"P2", false, false, SoundingNotes(piano) } }, &fixtureLyrics);

    // Without the singing track, the lyrics have nowhere to go, and say so.
    auto const pianoOnly = Export(sequence, { L"t2" });
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(Text(pianoOnly), "<lyric"));
    VERIFY_ARE_EQUAL(size_t{ 7 }, pianoOnly.LeftOut.LyricsNotExported);
}

void MusicXmlExportTests::EveryLyricStreamCanBeWritten()
{
    Sequence sequence{};
    std::vector<Note> const notes{
        Played(0, Quarter, 60), Played(Quarter, Quarter, 62), Played(2 * Quarter, Quarter, 64), Played(3 * Quarter, Quarter, 65) };

    AddTrack(sequence, L"t1", L"Voice", notes, Bar);
    AddTrack(sequence, L"t2", L"Alto", notes, Bar);

    LyricsTrack lyrics{};
    lyrics.Language = L"en";
    lyrics.TrackId = L"t1";
    lyrics.Syllables = { Lyric{ 0, L"sky", LyricEnd::Word }, Lyric{ Quarter, L"blue", LyricEnd::Word } };

    LyricStream spanish{};
    spanish.Id = L"ly-es";
    spanish.Language = L"es";
    spanish.Syllables = { Lyric{ 0, L"cie", LyricEnd::None }, Lyric{ Quarter, L"lo", LyricEnd::Word } };
    lyrics.Streams.push_back(spanish);

    LyricStream japanese{};
    japanese.Id = L"ly-ja";
    japanese.Language = L"ja";
    japanese.RubyLanguage = L"ja-Hira";
    japanese.TrackId = L"t2";
    japanese.Syllables = { Lyric{ 0, L"\u7A7A", LyricEnd::Word, L"\u305D\u3089" } };
    lyrics.Streams.push_back(japanese);

    sequence.Lyrics = lyrics;

    // The main words only, just as a song with no other languages is written.
    auto mainOnly = sequence;
    mainOnly.Lyrics->Streams.clear();

    auto const primary = Export(sequence);
    VERIFY_IS_TRUE(primary.Bytes == Export(mainOnly).Bytes);
    VERIFY_ARE_EQUAL(size_t{ 0 }, primary.LeftOut.RubyLeftOut);

    // Every set of words: the main words are lyric 1, the others 2 and up, each on its singer's part.
    MusicXmlText text{};
    text.AllLyricStreams = true;
    auto const all = Export(sequence, {}, text);
    auto const xml = Text(all);

    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(PartText(xml, "P1"), "<lyric number=\"1\">"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(PartText(xml, "P1"), "<lyric number=\"2\">"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(PartText(xml, "P1"), "<lyric number=\"3\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(PartText(xml, "P2"), "<lyric number=\"3\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(PartText(xml, "P2"), "<lyric"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<text xml:lang=\"en\">"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<text xml:lang=\"es\">"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<text xml:lang=\"ja\">\xE7\xA9\xBA</text>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, all.LeftOut.RubyLeftOut);
    VERIFY_ARE_EQUAL(size_t{ 0 }, all.LeftOut.LyricsNotExported);

    auto const imported = ReadBack(all);
    VERIFY_IS_TRUE(imported.Lyrics.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"en" }, imported.Lyrics->Language);
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Lyrics->Syllables.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Lyrics->Streams.size());

    auto const& es = imported.Lyrics->Streams.at(0);
    VERIFY_ARE_EQUAL(std::wstring{ L"es" }, es.Language);
    VERIFY_IS_TRUE(es.TrackId.empty());
    VERIFY_ARE_EQUAL(size_t{ 2 }, es.Syllables.size());

    auto const& ja = imported.Lyrics->Streams.at(1);
    VERIFY_ARE_EQUAL(std::wstring{ L"ja" }, ja.Language);
    VERIFY_ARE_EQUAL(imported.Tracks.at(1).Id, ja.TrackId);
}

void MusicXmlExportTests::ChordSymbolsGoOnTheLyricsOrFirstPart()
{
    Sequence sequence{};
    AddTrack(sequence, L"t1", L"Piano", { Played(0, 2 * Bar, 48) }, 2 * Bar);
    AddTrack(sequence, L"t2", L"Voice", { Played(0, Quarter, 60) }, 2 * Bar);

    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Chords = {
        ChordEvent{ 0, 2 * Quarter, 0, ChordType::Major },
        ChordEvent{ Bar, 2 * Quarter, 0, ChordType::Major, uint8_t{ 4 } } };

    LyricsTrack lyrics{};
    lyrics.TrackId = L"t2";
    lyrics.Syllables = { Lyric{ 0, L"la", LyricEnd::Word } };
    sequence.Lyrics = lyrics;

    // On the part that sings, with "no chord" where a chord ends before the next.
    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(PartText(xml, "P1"), "<harmony>"));
    VERIFY_ARE_EQUAL(size_t{ 4 }, Count(PartText(xml, "P2"), "<harmony>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(xml, "<kind text=\"N.C.\">none</kind>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<bass-step>E</bass-step>"));

    FixtureLyrics const fixtureLyrics{ L"P2", { { 0, L"la" } } };
    SaveFixture(L"chord-placement", exported, sequence, {
        FixturePart{ L"P1", false, false, { Sounding{ 0, 2 * Bar, 48, 0 } } },
        FixturePart{ L"P2", false, false, { Sounding{ 0, Quarter, 60, 0 } } } },
        &fixtureLyrics, L"P2");

    // With no lyrics, on the first part.
    sequence.Lyrics.reset();

    auto const first = Text(Export(sequence));
    VERIFY_ARE_EQUAL(size_t{ 4 }, Count(PartText(first, "P1"), "<harmony>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(PartText(first, "P2"), "<harmony>"));
}

void MusicXmlExportTests::ChordKindsMatchTheSpecification()
{
    // Each chord type's MusicXML kind and degrees spell the notes the app plays for it.
    for (size_t type = 0; type < midiapp::ChordTypeCount; ++type)
    {
        auto const kind = MusicXmlChordKindOf(static_cast<ChordType>(type));
        auto const spelled = SpecificationPitchClasses(kind);

        std::set<int> played{};

        for (auto const interval : midiapp::ChordIntervals(static_cast<ChordType>(type)))
        {
            played.insert(interval % 12);
        }

        if (spelled != played)
        {
            Log::Comment(String().Format(L"Chord type %zu as %s: %zu pitch classes spelled, %zu played", type, std::wstring{ kind.Kind }.c_str(), spelled.size(), played.size()));
        }

        VERIFY_IS_FALSE(spelled.empty());
        VERIFY_IS_TRUE(spelled == played);
    }

    // And each comes back as the same notes on the same root.
    Sequence sequence{};
    sequence.Harmony = HarmonyTrack{};

    for (size_t type = 0; type < midiapp::ChordTypeCount; ++type)
    {
        auto const last = type + 1 == midiapp::ChordTypeCount;
        auto const tick = static_cast<int64_t>(type) * Quarter;

        sequence.Harmony->Chords.push_back(ChordEvent{ tick, last ? 10 * Bar - tick : Quarter, static_cast<uint8_t>(type % 12), static_cast<ChordType>(type) });
    }

    AddTrack(sequence, L"t1", L"Piano", { Played(0, 10 * Bar, 60) }, 10 * Bar);

    auto const exported = Export(sequence);
    auto const xml = Text(exported);
    VERIFY_ARE_EQUAL(midiapp::ChordTypeCount, Count(xml, "<harmony>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<kind text=\"N.C.\">"));

    // Keep the minor seventh in the base kind while retaining the visible suspension suffix.
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<kind text=\"7sus4\">dominant</kind>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<kind text=\"7sus2\">dominant</kind>"));

    auto const imported = ReadBack(exported);
    Log::Comment(String().Format(L"Read back %zu approximated, %zu skipped", imported.Changes.ApproximatedChords, imported.Changes.SkippedChords));

    VERIFY_IS_TRUE(imported.Harmony.has_value());
    auto const& read = imported.Harmony->Chords;
    auto const& chords = sequence.Harmony->Chords;
    VERIFY_ARE_EQUAL(chords.size(), read.size());

    for (size_t i = 0; i < chords.size(); ++i)
    {
        if (ChordPitchClassSet(chords[i]) != ChordPitchClassSet(read[i]))
        {
            Log::Comment(String().Format(L"Chord %zu: type %d read back as type %d", i, static_cast<int>(chords[i].Type), static_cast<int>(read[i].Type)));
        }

        VERIFY_ARE_EQUAL(chords[i].Tick, read[i].Tick);
        VERIFY_ARE_EQUAL(chords[i].Root, read[i].Root);
        VERIFY_IS_FALSE(read[i].Bass.has_value());
        VERIFY_IS_TRUE(ChordPitchClassSet(chords[i]) == ChordPitchClassSet(read[i]));

        if (i + 1 < chords.size())
        {
            VERIFY_ARE_EQUAL(chords[i].Length, read[i].Length);
        }
    }

    SaveFixture(L"chord-kinds", exported, sequence, { FixturePart{ L"P1", false, false, { Sounding{ 0, 10 * Bar, 60, 0 } } } }, nullptr, L"P1");
}

void MusicXmlExportTests::LeftOutMaterialIsCounted()
{
    Sequence sequence{};

    auto detailed = Played(Quarter, Quarter, 64);
    detailed.ReleaseVelocity = 12345;

    auto& track = AddTrack(sequence, L"t1", L"Lead", { Played(0, Quarter, 60), detailed }, Bar);

    // Each message keeps its own channel, so the program change for channel 6 stays there.
    track.Destination.Channel = -1;
    track.Startup = {
        ClipEvent{ 0, { 0x20C00500 }, 1 },      // program 6
        ClipEvent{ 0, { 0x20B00764 }, 1 },      // volume 100
        ClipEvent{ 0, { 0x20B00140 }, 1 },      // modulation: not a score's
        ClipEvent{ 0, { 0x20C50300 }, 1 } };    // channel 6, which plays nothing
    track.Lanes.push_back(AutomationLane{});

    auto& clip = sequence.Clips.back();
    clip.Events.push_back(ClipEvent{ 0, { 0x40B00100, 0x80000000 }, 2 });
    clip.Lanes.push_back(AutomationLane{});

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<midi-program>6</midi-program>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<volume>"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(xml, "<pan>"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, exported.LeftOut.SkippedStartupMessages);
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.SkippedMessages);
    VERIFY_ARE_EQUAL(size_t{ 2 }, exported.LeftOut.SkippedLanes);
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.LeftOut.NoteDetails);
    VERIFY_IS_TRUE(exported.LeftOut.Any());

    VerifySameNotes({ Sounding{ 0, Quarter, 60, 0 }, Sounding{ Quarter, Quarter, 64, 0 } }, ImportedNotes(ReadBack(exported), 0));
}

void MusicXmlExportTests::UnwritableCharactersAreCounted()
{
    // A control character in a pitched track's name, which names the part and its instrument,
    // and a broken surrogate in the title. The rest of each is kept.
    Sequence sequence{};
    AddTrack(sequence, L"t1", std::wstring{ L"Lead" } + L'\x01', { Played(0, Quarter, 60) }, Bar);

    MusicXmlText text{};
    text.Title = std::wstring{ L"Song" } + static_cast<wchar_t>(0xD800);

    auto const exported = Export(sequence, {}, text);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 3 }, exported.LeftOut.UnwritableCharacters);
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<part-name>Lead</part-name>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<instrument-name>Lead</instrument-name>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<work-title>Song</work-title>"));

    auto const imported = ReadBack(exported);
    VERIFY_IS_TRUE(imported.Title == L"Song");
}

void MusicXmlExportTests::EmptySequenceHasOnePart()
{
    // Nothing to play: one part with a measure's rest, so the file is still a score.
    Sequence const sequence{};

    auto const exported = Export(sequence);
    auto const xml = Text(exported);

    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<score-part "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<part-name></part-name>"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<measure "));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(xml, "<rest measure=\"yes\"/>"));
    VERIFY_IS_FALSE(exported.LeftOut.Any());
}
