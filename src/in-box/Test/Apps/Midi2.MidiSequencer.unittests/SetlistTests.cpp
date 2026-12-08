// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SetlistTests.h"

#include "RemoteControl.h"
#include "Setlist.h"

#include <cmath>
#include <string>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    std::wstring Song(std::wstring const& path, std::wstring const& more = {})
    {
        return L"{\"path\":\"" + path + L"\"" + more + L"}";
    }

    std::wstring SetlistText(std::wstring const& songs, std::wstring const& more = {})
    {
        return L"{\"setlistVersion\":1" + more + L",\"songs\":[" + songs + L"]}";
    }
}

void SetlistTests::ASetlistFileKeepsItsSongsAndMovesWithThem()
{
    Setlist setlist{};
    setlist.Name = L"Friday night";
    setlist.SwitchAtSongEnd = true;
    setlist.Entries.push_back(SetlistEntry{ L"C:\\Gigs\\Songs\\Opener.midisequence", 0, 0, {} });
    setlist.Entries.push_back(SetlistEntry{ L"D:\\Other\\Slow one.midisequence", -2, 92.5, L"{\"lights\":\"blue\"}" });
    setlist.Unknown = L"{\"venue\":\"Blue Room\"}";

    auto const text = WriteSetlistJson(setlist, L"C:\\Gigs");

    // A song in the setlist's folder is kept relative to it; one elsewhere keeps its full path.
    VERIFY_IS_TRUE(text.find(L"\"Songs\\\\Opener.midisequence\"") != std::wstring::npos);
    VERIFY_IS_TRUE(text.find(L"D:\\\\Other\\\\Slow one.midisequence") != std::wstring::npos);

    // Defaults are left out.
    VERIFY_IS_TRUE(text.find(L"\"transpose\":0") == std::wstring::npos);
    VERIFY_IS_TRUE(text.find(L"\"tempo\":0") == std::wstring::npos);

    Setlist back{};
    auto const result = ReadSetlistJson(text, L"C:\\Gigs", back);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 0 }, result.SkippedEntries);
    VERIFY_IS_TRUE(back == setlist);

    // Copied with its songs to another drive, the relative song follows it; the full path doesn't.
    Setlist moved{};
    VERIFY_IS_TRUE(ReadSetlistJson(text, L"E:\\Backup\\Gigs", moved).Succeeded());
    VERIFY_ARE_EQUAL(std::wstring{ L"E:\\Backup\\Gigs\\Songs\\Opener.midisequence" }, moved.Entries[0].Path);
    VERIFY_ARE_EQUAL(std::wstring{ L"D:\\Other\\Slow one.midisequence" }, moved.Entries[1].Path);

    // An older file with no extra keys reads as it is.
    Setlist plain{};
    VERIFY_IS_TRUE(ReadSetlistJson(SetlistText(Song(L"a.midisequence")), L"C:\\Gigs", plain).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 1 }, plain.Entries.size());
    VERIFY_IS_FALSE(plain.SwitchAtSongEnd);
    VERIFY_IS_TRUE(plain.Unknown.empty());

    // A newer version is read for what this one knows.
    Setlist newer{};
    auto const newerResult = ReadSetlistJson(L"{\"setlistVersion\":7,\"songs\":[" + Song(L"a.midisequence") + L"]}", L"C:\\Gigs", newer);
    VERIFY_IS_TRUE(newerResult.Succeeded());
    VERIFY_IS_TRUE(newerResult.FromNewerVersion);
}

void SetlistTests::ASetlistFileIsCheckedAndCapped()
{
    Setlist setlist{};

    VERIFY_IS_TRUE(SetlistReadStatus::NotJson == ReadSetlistJson(L"not json", L"C:\\Gigs", setlist).Status);
    VERIFY_IS_TRUE(SetlistReadStatus::NotASetlist == ReadSetlistJson(L"{\"songs\":[]}", L"C:\\Gigs", setlist).Status);
    VERIFY_IS_TRUE(SetlistReadStatus::NotASetlist == ReadSetlistJson(L"{\"setlistVersion\":1,\"songs\":{}}", L"C:\\Gigs", setlist).Status);
    VERIFY_IS_TRUE(SetlistReadStatus::TooLarge == ReadSetlistJson(std::wstring(MaximumSetlistFileBytes + 1, L' '), L"C:\\Gigs", setlist).Status);

    // Only sequence files, by a path that means one file.
    std::wstring const longName(MaximumSetlistPathLength, L'x');
    auto const songs =
        Song(L"..\\\\Songs\\\\Up one.midisequence") + L"," +
        Song(L"\\\\\\\\server\\\\share\\\\Shared.midisequence") + L"," +
        Song(L"C:/Forward/Slashes.MIDISEQUENCE") + L"," +
        Song(L"C:\\\\Notes.txt") + L"," +
        Song(L"\\\\\\\\?\\\\C:\\\\Device.midisequence") + L"," +
        Song(L"\\\\\\\\.\\\\pipe\\\\Pipe.midisequence") + L"," +
        Song(L"C:\\\\Song.midisequence:stream") + L"," +
        Song(L"C:\\\\a:b.midisequence") + L"," +
        Song(L"\\\\Rooted\\\\NoDrive.midisequence") + L"," +
        Song(L"C:DriveRelative.midisequence") + L"," +
        Song(L"C:\\\\" + longName + L".midisequence") + L"," +
        Song(L"C:\\\\Tab\\tName.midisequence") + L"," +
        Song(L"C:\\\\Wild*.midisequence") + L"," +
        Song(L"C:\\\\.midisequence") + L"," +
        L"{\"path\":5}," +
        L"\"just text\"";

    auto const result = ReadSetlistJson(SetlistText(songs), L"C:\\Gigs", setlist);
    VERIFY_IS_TRUE(result.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 3 }, setlist.Entries.size());
    VERIFY_ARE_EQUAL(size_t{ 13 }, result.SkippedEntries);
    VERIFY_ARE_EQUAL(std::wstring{ L"C:\\Songs\\Up one.midisequence" }, setlist.Entries[0].Path);
    VERIFY_ARE_EQUAL(std::wstring{ L"\\\\server\\share\\Shared.midisequence" }, setlist.Entries[1].Path);
    VERIFY_ARE_EQUAL(std::wstring{ L"C:\\Forward\\Slashes.MIDISEQUENCE" }, setlist.Entries[2].Path);

    // A relative path needs the setlist's folder.
    VERIFY_IS_FALSE(ResolveSetlistPath(L"Song.midisequence", L"").has_value());
    VERIFY_IS_TRUE(ResolveSetlistPath(L"C:\\Song.midisequence", L"").has_value());

    // Values out of range are brought into it, and a long name is cut short.
    auto const values = Song(L"a.midisequence", L",\"transpose\":99.4,\"tempo\":5000") + L"," +
        Song(L"b.midisequence", L",\"transpose\":-2.6,\"tempo\":-5") + L"," +
        Song(L"c.midisequence", L",\"transpose\":\"up\",\"tempo\":2");

    auto const valuesResult = ReadSetlistJson(SetlistText(values, L",\"name\":\"" + std::wstring(MaximumSetlistNameLength + 50, L'n') + L"\""), L"C:\\Gigs", setlist);
    VERIFY_IS_TRUE(valuesResult.Succeeded());
    VERIFY_ARE_EQUAL(MaximumSetlistNameLength, setlist.Name.size());
    VERIFY_ARE_EQUAL(MaximumSetlistTranspose, setlist.Entries[0].Transpose);
    VERIFY_ARE_EQUAL(MaximumBeatsPerMinute, setlist.Entries[0].BeatsPerMinute);
    VERIFY_ARE_EQUAL(-3, setlist.Entries[1].Transpose);
    VERIFY_ARE_EQUAL(0.0, setlist.Entries[1].BeatsPerMinute);
    VERIFY_ARE_EQUAL(0, setlist.Entries[2].Transpose);
    VERIFY_ARE_EQUAL(MinimumBeatsPerMinute, setlist.Entries[2].BeatsPerMinute);

    // No more songs than the cap; the rest are counted as left out.
    std::wstring many{};

    for (size_t i = 0; i < MaximumSetlistEntries + 20; ++i)
    {
        many += (i == 0 ? L"" : L",") + Song(L"Song " + std::to_wstring(i) + L".midisequence");
    }

    auto const manyResult = ReadSetlistJson(SetlistText(many), L"C:\\Gigs", setlist);
    VERIFY_IS_TRUE(manyResult.Succeeded());
    VERIFY_ARE_EQUAL(MaximumSetlistEntries, setlist.Entries.size());
    VERIFY_ARE_EQUAL(size_t{ 20 }, manyResult.SkippedEntries);

    // Nothing written can't be read back the same way.
    Setlist bad{};
    bad.Entries.push_back(SetlistEntry{ L"C:\\Notes.txt" });
    bad.Entries.push_back(SetlistEntry{ L"C:\\Good.midisequence", 500, 0, {} });
    Setlist back{};
    VERIFY_IS_TRUE(ReadSetlistJson(WriteSetlistJson(bad, L"C:\\Gigs"), L"C:\\Gigs", back).Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 1 }, back.Entries.size());
    VERIFY_ARE_EQUAL(MaximumSetlistTranspose, back.Entries[0].Transpose);
}

void SetlistTests::NextAndPreviousStopAtTheEnds()
{
    Setlist setlist{};
    VERIFY_IS_FALSE(SetlistStep(setlist, std::nullopt, true).has_value());

    setlist.Entries.push_back(SetlistEntry{ L"C:\\Set\\One.midisequence" });
    setlist.Entries.push_back(SetlistEntry{ L"C:\\Set\\Two.midisequence" });
    setlist.Entries.push_back(SetlistEntry{ L"C:\\Set\\One.midisequence" });

    // Not started: Next goes to the first song, Previous nowhere.
    VERIFY_ARE_EQUAL(size_t{ 0 }, SetlistStep(setlist, std::nullopt, true).value());
    VERIFY_IS_FALSE(SetlistStep(setlist, std::nullopt, false).has_value());

    VERIFY_ARE_EQUAL(size_t{ 1 }, SetlistStep(setlist, size_t{ 0 }, true).value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, SetlistStep(setlist, size_t{ 2 }, false).value());
    VERIFY_IS_FALSE(SetlistStep(setlist, size_t{ 2 }, true).has_value());
    VERIFY_IS_FALSE(SetlistStep(setlist, size_t{ 0 }, false).has_value());

    // A place that's gone (the list got shorter) counts as not started.
    VERIFY_ARE_EQUAL(size_t{ 0 }, SetlistStep(setlist, size_t{ 9 }, true).value());

    // A song in the list twice is where it was opened from; case and slashes don't matter.
    VERIFY_ARE_EQUAL(size_t{ 0 }, SetlistPositionOf(setlist, L"c:/set/one.MIDISEQUENCE", std::nullopt).value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, SetlistPositionOf(setlist, L"C:\\Set\\One.midisequence", size_t{ 2 }).value());
    VERIFY_ARE_EQUAL(size_t{ 0 }, SetlistPositionOf(setlist, L"C:\\Set\\One.midisequence", size_t{ 1 }).value());
    VERIFY_IS_FALSE(SetlistPositionOf(setlist, L"C:\\Set\\Three.midisequence", std::nullopt).has_value());
    VERIFY_IS_FALSE(SetlistPositionOf(setlist, L"", std::nullopt).has_value());
}

void SetlistTests::ASetlistTempoScalesTheSongsTempo()
{
    Sequence song{};
    song.Tempo = { TempoPoint{ 0, 100.0, false }, TempoPoint{ 3840, 150.0, true }, TempoPoint{ 7680, 900.0, false } };

    VERIFY_ARE_EQUAL(1.0, SetlistTempoFactor(song, 0));
    VERIFY_IS_TRUE(std::abs(SetlistTempoFactor(song, 120.0) - 1.2) < 1e-9);

    auto played = song;
    ApplySetlistTempo(played, 120.0);

    // The start is the setlist's tempo, changes and ramps keep their shape, and nothing goes past
    // the top of the range.
    VERIFY_IS_TRUE(std::abs(played.Tempo[0].BeatsPerMinute - 120.0) < 1e-9);
    VERIFY_IS_TRUE(std::abs(played.Tempo[1].BeatsPerMinute - 180.0) < 1e-9);
    VERIFY_IS_TRUE(played.Tempo[1].RampToNext);
    VERIFY_ARE_EQUAL(3840, played.Tempo[1].Tick);
    VERIFY_ARE_EQUAL(MaximumBeatsPerMinute, played.Tempo[2].BeatsPerMinute);

    // No tempo of its own: the song's.
    auto same = song;
    ApplySetlistTempo(same, 0);
    VERIFY_IS_TRUE(same.Tempo == song.Tempo);

    // A song with no tempo map gets the setlist's.
    Sequence bare{};
    bare.Tempo.clear();
    ApplySetlistTempo(bare, 92.0);
    VERIFY_ARE_EQUAL(size_t{ 1 }, bare.Tempo.size());
    VERIFY_ARE_EQUAL(92.0, bare.Tempo[0].BeatsPerMinute);
}

void SetlistTests::RemoteNotesStepThroughTheSetlist()
{
    // Note on, channel 16, group 1.
    uint32_t const next = 0x209F0000u | (static_cast<uint32_t>(RemoteNoteSetlistNext) << 8) | 0x7Fu;
    uint32_t const previous = 0x209F0000u | (static_cast<uint32_t>(RemoteNoteSetlistPrevious) << 8) | 0x7Fu;

    auto const forward = ParseRemoteMessage(&next, 1);
    VERIFY_IS_TRUE(forward.has_value());
    VERIFY_IS_TRUE(forward->Action == RemoteAction::SetlistNext);

    auto const back = ParseRemoteMessage(&previous, 1);
    VERIFY_IS_TRUE(back.has_value());
    VERIFY_IS_TRUE(back->Action == RemoteAction::SetlistPrevious);

    // A note off, or the same note on a track's channel, does nothing.
    uint32_t const off = 0x208F0000u | (static_cast<uint32_t>(RemoteNoteSetlistNext) << 8) | 0x40u;
    VERIFY_IS_FALSE(ParseRemoteMessage(&off, 1).has_value());

    uint32_t const trackChannel = 0x20900000u | (static_cast<uint32_t>(RemoteNoteSetlistNext) << 8) | 0x7Fu;
    VERIFY_IS_FALSE(ParseRemoteMessage(&trackChannel, 1).has_value());
}
