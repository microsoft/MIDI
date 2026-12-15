// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequenceModelTests.h"
#include "SequenceTestData.h"

#include "SequenceEdits.h"
#include "SequencePattern.h"
#include "SequencePatternLocks.h"
#include "SequenceSerializer.h"
#include "SequencePack.h"
#include "MidiAppFileIo.h"
#include "ZipArchive.h"

#include <windows.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    bool Contains(std::wstring const& text, std::wstring_view part)
    {
        return text.find(part) != std::wstring::npos;
    }

    // A file's bytes: the text as UTF-8, with a byte order mark or without.
    std::vector<uint8_t> Utf8Bytes(_In_ std::wstring const& text, _In_ bool byteOrderMark)
    {
        std::vector<uint8_t> bytes{};

        if (byteOrderMark)
        {
            bytes = { 0xEF, 0xBB, 0xBF };
        }

        auto const utf8 = ToUtf8(text);
        auto const* first = reinterpret_cast<uint8_t const*>(utf8.data());
        bytes.insert(bytes.end(), first, first + utf8.size());

        return bytes;
    }

    // A zip starts with "PK", 3, 4. A newer version saves some sequences as one.
    std::vector<uint8_t> ZipBytes(_In_ size_t size)
    {
        std::vector<uint8_t> bytes(size, 0);
        bytes[0] = 0x50;
        bytes[1] = 0x4B;
        bytes[2] = 0x03;
        bytes[3] = 0x04;

        return bytes;
    }

    // A folder of the test's own in %TEMP%. It's always new, so removing it can't touch anything else.
    class ScratchFolder
    {
    public:
        ScratchFolder()
        {
            static int s_count{ 0 };

            wchar_t temp[MAX_PATH + 1]{};

            if (::GetTempPathW(MAX_PATH + 1, temp) == 0)
            {
                return;
            }

            m_root = std::filesystem::path{ temp } / (L"MidiSequencerNewerFormatTest-" +
                std::to_wstring(::GetCurrentProcessId()) + L"-" +
                std::to_wstring(::GetTickCount64()) + L"-" +
                std::to_wstring(++s_count));

            m_created = ::CreateDirectoryW(m_root.c_str(), nullptr) != FALSE;
        }

        ~ScratchFolder()
        {
            if (m_created)
            {
                std::error_code ec{};
                std::filesystem::remove_all(m_root, ec);
            }
        }

        ScratchFolder(_In_ ScratchFolder const&) = delete;
        ScratchFolder& operator=(_In_ ScratchFolder const&) = delete;

        bool Created() const noexcept { return m_created; }

        std::wstring Path(_In_ std::wstring const& name) const { return (m_root / name).wstring(); }

        bool Write(_In_ std::wstring const& name, _In_ std::vector<uint8_t> const& bytes) const
        {
            std::ofstream file{ m_root / name, std::ios::binary };
            file.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            file.close();

            return !file.fail();
        }

    private:
        std::filesystem::path m_root{};
        bool m_created{ false };
    };

    Sequence ReadOrFail(std::wstring const& text, SequenceReadResult* resultOut = nullptr, SequenceLimits const& limits = {})
    {
        Sequence sequence{};
        auto const result = ReadSequenceJson(text, sequence, limits);

        VERIFY_IS_TRUE(result.Succeeded());

        if (resultOut != nullptr)
        {
            *resultOut = result;
        }

        return sequence;
    }

    // The smallest file the reader accepts, with whatever goes in the middle.
    std::wstring MinimalFile(std::wstring_view inner)
    {
        return std::format(L"{{ \"fileVersion\": 1, \"tracks\": [], {} }}", inner);
    }
}

void SequenceSerializerTests::ASequenceRoundTrips()
{
    auto const original = testdata::SampleSequence();
    auto const text = WriteSequenceJson(original);

    Log::Comment(String().Format(L"%zu characters", text.size()));

    auto const read = ReadOrFail(text);

    // Written again, it is the same text, character for character.
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(read));

    VERIFY_ARE_EQUAL(original.Name, read.Name);
    VERIFY_IS_TRUE(read.Provenance.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"composite" }, read.Provenance->DigitalSourceType);
    VERIFY_IS_TRUE(original.Tempo == read.Tempo);
    VERIFY_IS_TRUE(original.Meter == read.Meter);
    VERIFY_IS_TRUE(original.Tags == read.Tags);
    VERIFY_ARE_EQUAL(original.Scenes.size(), read.Scenes.size());
    VERIFY_ARE_EQUAL(original.Clips.size(), read.Clips.size());

    for (size_t i = 0; i < original.Clips.size(); ++i)
    {
        VERIFY_IS_TRUE(original.Clips[i].Notes == read.Clips[i].Notes);
        VERIFY_IS_TRUE(original.Clips[i].Events == read.Clips[i].Events);
        VERIFY_ARE_EQUAL(original.Clips[i].Seed, read.Clips[i].Seed);
        VERIFY_ARE_EQUAL(static_cast<int>(original.Clips[i].Origin), static_cast<int>(read.Clips[i].Origin));
    }

    auto const bass = FindTrack(read, L"t-bass");
    VERIFY_IS_NOT_NULL(bass);
    VERIFY_IS_TRUE(FindTrack(original, L"t-bass")->Destination == bass->Destination);
    VERIFY_IS_TRUE(FindTrack(original, L"t-bass")->Source == bass->Source);
    VERIFY_IS_TRUE(FindTrack(original, L"t-bass")->Startup == bass->Startup);
    VERIFY_IS_TRUE(FindTrack(original, L"t-bass")->Timeline == bass->Timeline);
    VERIFY_IS_TRUE(FindTrack(original, L"t-bass")->Tags == bass->Tags);

    auto const pad = FindTrack(read, L"t-pad");
    VERIFY_IS_NOT_NULL(pad);
    VERIFY_IS_TRUE(pad->Muted);
    VERIFY_ARE_EQUAL(int8_t{ -1 }, pad->Destination.Channel);

    // What a person reading the file sees.
    VERIFY_IS_TRUE(Contains(text, L"\"channel\": \"asRecorded\""));
    VERIFY_IS_TRUE(Contains(text, L"[960, 2000, 1, 52, 24576, 16384]"));
    VERIFY_IS_TRUE(Contains(text, L"[480, 403, 1, 40, 36044, 0, 0, 0, 60]"));
    VERIFY_IS_TRUE(Contains(text, L"[0, \"40B14A00 80000000\"]"));
    VERIFY_IS_TRUE(Contains(text, L"{ \"tick\": 61440, \"text\": \"Drop\", \"color\": \"#F2C14E\" }"));
}

void SequenceSerializerTests::KeysFromANewerBuildSurvive()
{
    std::wstring const text = LR"({
  "fileVersion": 1,
  "futureSetting": { "b": 2, "a": [1, 2] },
  "scenes": [ { "id": "s-1", "name": "One", "followAction": "next" } ],
  "tracks": [ { "id": "t-1", "kind": "track", "name": "Keys", "automation": [ { "lane": "cc74" } ], "slots": [ "c-1" ] } ],
  "clips": [ { "id": "c-1", "kind": "notes", "name": "Hook", "length": 3840, "loop": true, "grooveTemplate": "mpc60" } ]
})";

    auto const read = ReadOrFail(text);
    auto const written = WriteSequenceJson(read);

    // Windows.Data.Json may keep an object's keys in its own order, so look for each part.
    VERIFY_IS_TRUE(Contains(written, L"\"futureSetting\": {"));
    VERIFY_IS_TRUE(Contains(written, L"\"b\":2"));
    VERIFY_IS_TRUE(Contains(written, L"\"a\":[1,2]"));
    VERIFY_IS_TRUE(Contains(written, L"\"followAction\": \"next\""));
    VERIFY_IS_TRUE(Contains(written, L"\"automation\": [{\"lane\":\"cc74\"}]"));
    VERIFY_IS_TRUE(Contains(written, L"\"grooveTemplate\": \"mpc60\""));

    // And they stay the same through a second trip.
    VERIFY_ARE_EQUAL(written, WriteSequenceJson(ReadOrFail(written)));
}

void SequenceSerializerTests::ANewerFileIsFlagged()
{
    SequenceReadResult result{};
    ReadOrFail(LR"({ "fileVersion": 7, "tracks": [] })", &result);
    VERIFY_IS_TRUE(result.FromNewerVersion);

    ReadOrFail(LR"({ "fileVersion": 1, "tracks": [] })", &result);
    VERIFY_IS_FALSE(result.FromNewerVersion);
}

void SequenceSerializerTests::EventLanesNeedTheirOwnFileVersion()
{
    SequenceReadResult result{};

    // Nothing that needs version 2 in it: the file stays at 1, so an older build can still read it.
    Sequence plain{};
    VERIFY_ARE_EQUAL(BaseFileVersion, MinimumFileVersion(plain));
    VERIFY_ARE_EQUAL(BaseFileVersion, FileVersionToWrite(plain));
    VERIFY_IS_TRUE(Contains(WriteSequenceJson(plain), L"\"fileVersion\": 1"));

    // An event lane in a pattern needs 2. An empty list of lanes doesn't.
    auto const text = std::wstring{ LR"({ "fileVersion": 1, "tracks": [ { "id": "t-1", "kind": "track", "name": "Keys", "slots": [ "c-1" ] } ],
  "clips": [ { "id": "c-1", "kind": "pattern", "name": "Beat", "length": 3840, "loop": true, "settings": {
    "mode": "drums", "stepCount": 16, "eventLanes": [
      { "id": "e-1", "name": "Cutoff", "target": "controller", "number": 74, "channel": 2, "futureKey": [1, 2],
        "steps": [ [0, 1073741824], [8, 2147483648, { "chance": 40, "condition": "1:2", "nudge": 5 }] ] },
      { "id": "e-2", "target": "arbitraryMessage", "steps": [ [0, 1] ] }
    ] } } ] })" };

    auto sequence = ReadOrFail(text, &result);
    VERIFY_IS_FALSE(result.FromNewerVersion);
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.SkippedItems);

    auto const& lanes = sequence.Clips[0].Pattern->EventLanes;
    VERIFY_ARE_EQUAL(size_t{ 1 }, lanes.size());
    VERIFY_ARE_EQUAL(static_cast<int>(LaneTarget::Controller), static_cast<int>(lanes[0].Target));
    VERIFY_ARE_EQUAL(uint16_t{ 74 }, lanes[0].Number);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, lanes[0].Channel);
    VERIFY_ARE_EQUAL(size_t{ 2 }, lanes[0].Steps.size());
    VERIFY_ARE_EQUAL(uint32_t{ 2147483648u }, lanes[0].Steps[1].Value);
    VERIFY_ARE_EQUAL(uint8_t{ 40 }, lanes[0].Steps[1].Chance);
    VERIFY_ARE_EQUAL(int16_t{ 5 }, lanes[0].Steps[1].Nudge);

    VERIFY_ARE_EQUAL(PatternEventLanesFileVersion, MinimumFileVersion(sequence));

    auto const written = WriteSequenceJson(sequence);
    VERIFY_IS_TRUE(Contains(written, L"\"fileVersion\": 2"));
    VERIFY_IS_TRUE(Contains(written, L"\"futureKey\""));
    VERIFY_IS_FALSE(Contains(written, L"arbitraryMessage"));

    // The lane comes back as it went out.
    auto const again = ReadOrFail(written);
    VERIFY_ARE_EQUAL(written, WriteSequenceJson(again));

    sequence.Clips[0].Pattern->EventLanes.clear();
    VERIFY_ARE_EQUAL(BaseFileVersion, MinimumFileVersion(sequence));
    VERIFY_ARE_EQUAL(BaseFileVersion, FileVersionToWrite(sequence));

    // A file read at a higher version keeps it on a save, whatever the content needs.
    sequence.FileVersion = MaximumReadableFileVersion + 3;
    VERIFY_ARE_EQUAL(MaximumReadableFileVersion + 3, FileVersionToWrite(sequence));
    VERIFY_IS_TRUE(Contains(WriteSequenceJson(sequence), std::format(L"\"fileVersion\": {}", MaximumReadableFileVersion + 3)));

    // What this build holds isn't "from a newer version". What's past it is.
    ReadOrFail(std::format(L"{{ \"fileVersion\": {}, \"tracks\": [] }}", MaximumReadableFileVersion), &result);
    VERIFY_IS_FALSE(result.FromNewerVersion);

    ReadOrFail(std::format(L"{{ \"fileVersion\": {}, \"tracks\": [] }}", MaximumReadableFileVersion + 1), &result);
    VERIFY_IS_TRUE(result.FromNewerVersion);
}

void SequenceSerializerTests::StepLocksNeedTheirOwnFileVersion()
{
    SequenceReadResult result{};

    Sequence song{};
    song.Tempo = { TempoPoint{ 0, 120.0, false } };

    Clip clip{};
    clip.Id = L"c-p";
    clip.Kind = ClipKind::Pattern;
    clip.Name = L"Beat";
    clip.Length = TicksPerQuarterNote * 4;
    clip.Pattern = MakeDrumPattern();
    clip.Pattern->Lanes[0].Steps.resize(2);
    clip.Pattern->Lanes[0].Steps[0].Index = 0;
    clip.Pattern->Lanes[0].Steps[1].Index = 4;
    song.Clips = { clip };

    Track track{};
    track.Id = L"t-1";
    track.Name = L"Drums";
    track.Timeline = { Placement{ L"c-p", 0, clip.Length } };
    song.Tracks = { track };
    NormalizeSequence(song);

    // A pattern without locks is written exactly as before, at version 1.
    auto const plain = WriteSequenceJson(song);
    VERIFY_ARE_EQUAL(BaseFileVersion, MinimumFileVersion(song));
    VERIFY_IS_TRUE(Contains(plain, L"\"fileVersion\": 1"));
    VERIFY_IS_FALSE(Contains(plain, L"\"locks\""));
    VERIFY_IS_FALSE(Contains(plain, L"\"lockRestores\""));

    // A lock needs version 6, and only the step with it changes.
    auto& step = song.Clips[0].Pattern->Lanes[0].Steps[0];
    VERIFY_IS_TRUE(SetStepLock(step, StepLock{ LaneTarget::Controller, 74, 0x40000000 }));
    VERIFY_IS_TRUE(SetStepLock(step, StepLock{ LaneTarget::Controller, 71, 0x50000000 }));
    VERIFY_IS_TRUE(SetStepLock(step, StepLock{ LaneTarget::Registered, 3, 0x12345678 }));
    VERIFY_IS_TRUE(SetStepLock(step, StepLock{ LaneTarget::Assignable, 9, 0x01020304 }));
    VERIFY_IS_FALSE(SetStepLock(step, StepLock{ LaneTarget::Controller, 1, 1 }));
    VERIFY_IS_FALSE(SetStepLock(step, StepLock{ LaneTarget::PitchBend, 0, 1 }));
    SetLockRestore(*song.Clips[0].Pattern, 74, 0x20000000);

    VERIFY_ARE_EQUAL(PatternStepLocksFileVersion, MinimumFileVersion(song));
    VERIFY_ARE_EQUAL(uint32_t{ 6 }, PatternStepLocksFileVersion);

    auto const written = WriteSequenceJson(song);
    VERIFY_IS_TRUE(Contains(written, L"\"fileVersion\": 6"));
    VERIFY_IS_TRUE(Contains(written, L"[\"controller\", 74, 1073741824]"));
    VERIFY_IS_TRUE(Contains(written, L"[\"perNoteRegistered\", 3, 305419896]"));
    VERIFY_IS_TRUE(Contains(written, L"[\"perNoteAssignable\", 9, 16909060]"));
    VERIFY_IS_TRUE(Contains(written, L"\"lockRestores\""));

    // It comes back as it went out.
    auto const again = ReadOrFail(written, &result);
    VERIFY_IS_FALSE(result.FromNewerVersion);
    VERIFY_ARE_EQUAL(size_t{ 0 }, result.SkippedItems);
    VERIFY_IS_TRUE(again.Clips[0].Pattern->Lanes[0].Steps == song.Clips[0].Pattern->Lanes[0].Steps);
    VERIFY_IS_TRUE(again.Clips[0].Pattern->LockRestores == song.Clips[0].Pattern->LockRestores);
    VERIFY_ARE_EQUAL(written, WriteSequenceJson(again));

    // A lock this build can't read, or past the most a step keeps, is skipped and counted.
    auto damaged = written;
    std::wstring const first{ L"[\"controller\", 74, 1073741824]" };
    damaged.replace(damaged.find(first), first.size(), first + L", [\"controller\", 1, 5], [\"futureTarget\", 2, 5], [\"controller\", 300, 5]");

    auto const read = ReadOrFail(damaged, &result);
    VERIFY_ARE_EQUAL(size_t{ 3 }, result.SkippedItems);

    auto const& locked = read.Clips[0].Pattern->Lanes[0].Steps[0];
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, locked.LockCount);
    VERIFY_IS_NOT_NULL(FindStepLock(locked, LaneTarget::Controller, 1));
    VERIFY_IS_NULL(FindStepLock(locked, LaneTarget::Assignable, 9));

    // A "Restore to" value alone still needs 6. Without either, the file is as it was.
    auto restoreOnly = song;
    restoreOnly.Clips[0].Pattern->Lanes[0].Steps[0].Locks = {};
    restoreOnly.Clips[0].Pattern->Lanes[0].Steps[0].LockCount = 0;
    VERIFY_ARE_EQUAL(PatternStepLocksFileVersion, MinimumFileVersion(restoreOnly));

    VERIFY_IS_TRUE(RemoveStepLock(step, LaneTarget::Controller, 74));
    VERIFY_IS_TRUE(RemoveStepLock(step, LaneTarget::Controller, 71));
    VERIFY_IS_TRUE(RemoveStepLock(step, LaneTarget::Registered, 3));
    VERIFY_IS_TRUE(RemoveStepLock(step, LaneTarget::Assignable, 9));
    SetLockRestore(*song.Clips[0].Pattern, 74, DefaultLockRestore(74));
    VERIFY_ARE_EQUAL(BaseFileVersion, MinimumFileVersion(song));
    VERIFY_ARE_EQUAL(plain, WriteSequenceJson(song));
}

void SequenceSerializerTests::LyricStreamsNeedTheirOwnFileVersion()
{
    // One set of words stays at version 1, so an older build still reads it.
    Sequence song{};
    song.Lyrics = LyricsTrack{ L"en", {}, { Lyric{ 0, L"sky", LyricEnd::Word } }, nullptr };
    song.Lyrics->Id = L"ly-main";
    VERIFY_ARE_EQUAL(BaseFileVersion, MinimumFileVersion(song));
    VERIFY_IS_TRUE(Contains(WriteSequenceJson(song), L"\"fileVersion\": 1"));

    // A name for the main words needs version 4, and so does another set of words.
    song.Lyrics->Name = L"English";
    VERIFY_ARE_EQUAL(LyricStreamsFileVersion, MinimumFileVersion(song));
    VERIFY_IS_TRUE(Contains(WriteSequenceJson(song), L"\"fileVersion\": 4"));

    song.Lyrics->Name.clear();
    LyricStream spanish{};
    spanish.Id = L"ly-es";
    spanish.Language = L"es";
    spanish.Syllables = { Lyric{ 0, L"cielo", LyricEnd::Word } };
    song.Lyrics->Streams.push_back(spanish);
    VERIFY_ARE_EQUAL(LyricStreamsFileVersion, MinimumFileVersion(song));

    auto const written = WriteSequenceJson(song);
    VERIFY_IS_TRUE(Contains(written, L"\"fileVersion\": 4"));
    VERIFY_IS_TRUE(Contains(written, L"\"streams\""));
    VERIFY_ARE_EQUAL(written, WriteSequenceJson(ReadOrFail(written)));

    // Taking the other words away goes back to version 1.
    song.Lyrics->Streams.clear();
    VERIFY_ARE_EQUAL(BaseFileVersion, MinimumFileVersion(song));
    VERIFY_ARE_EQUAL(BaseFileVersion, FileVersionToWrite(song));
}

void SequenceSerializerTests::TrackScriptConversionKeepsTheOriginalAndRoundTripsExactBytes()
{
    ScratchFolder folder;
    auto const path = folder.Path(L"Keys.midisequence");
    Sequence song{};
    song.Tracks.emplace_back().IsFolder = true;
    song.Tracks.front().Id = L"folder";
    auto& track = song.Tracks.front().Children.emplace_back();
    track.Id = L"../../keys:1";
    bool converted{};
    VERIFY_IS_TRUE(SaveSequenceFile(path, SnapshotSequenceFile(song), converted));
    VERIFY_IS_FALSE(converted);
    auto const original = midiapp::ReadFileBytes(path, 1024 * 1024);
    VERIFY_IS_TRUE(original.Succeeded());
    VERIFY_IS_FALSE(SaveSequenceFile(path, SequenceFileSnapshot{ "replacement", {} }, converted, path));
    VERIFY_IS_TRUE(midiapp::ReadFileBytes(path, 1024 * 1024).Bytes == original.Bytes);
    VERIFY_IS_TRUE(SaveSequenceFile(folder.Path(L"Copy.midisequence"), SnapshotSequenceFile(song), converted, path));
    auto const bytes = std::make_shared<std::string const>("\xEF\xBB\xBF// keys\r\nfunction onMessage(m){ forward(m); }\r\n");
    auto& script = track.Script.emplace();
    script.Bytes = bytes;
    script.Enabled = false;
    script.PassThroughOnError = true;
    VERIFY_IS_TRUE(SaveSequenceFile(path, SnapshotSequenceFile(song), converted));
    VERIFY_IS_TRUE(converted);
    auto const earlier = std::filesystem::directory_iterator(folder.Path(L"Earlier versions"));
    VERIFY_IS_TRUE(earlier != std::filesystem::directory_iterator{});
    VERIFY_IS_TRUE(midiapp::ReadFileBytes(earlier->path().c_str(), 1024 * 1024).Bytes == original.Bytes);
    auto packed = midiapp::ReadFileBytes(path, 1024 * 1024);
    VERIFY_IS_TRUE(midiapp::StartsWithZipSignature(packed.Bytes));
    Sequence again{};
    VERIFY_IS_TRUE(ReadSequenceBytes(packed.Bytes, again).Succeeded());
    auto const& attachment = again.Tracks.at(0).Children.at(0).Script;
    VERIFY_IS_TRUE(attachment && attachment->Bytes && *attachment->Bytes == *bytes);
    VERIFY_IS_FALSE(attachment->Enabled);
    VERIFY_IS_TRUE(attachment->PassThroughOnError);
    VERIFY_IS_FALSE(attachment->ChangedOutside);
    VERIFY_ARE_EQUAL(TrackScriptFileVersion, again.FileVersion);
    VERIFY_IS_TRUE(SaveSequenceFile(path, SnapshotSequenceFile(again), converted));
    VERIFY_IS_FALSE(converted);
    VERIFY_IS_TRUE(midiapp::ReadFileBytes(path, 1024 * 1024).Bytes == packed.Bytes);
    again.Tracks.at(0).Children.at(0).Script.reset();
    VERIFY_IS_TRUE(SaveSequenceFile(path, SnapshotSequenceFile(again), converted));
    VERIFY_IS_FALSE(midiapp::FileStartsWithZipSignature(path));
    VERIFY_IS_TRUE(ReadSequenceFile(path, 1024 * 1024, again)->Succeeded());
    VERIFY_ARE_EQUAL(BaseFileVersion, again.FileVersion);
}

namespace
{
    std::vector<midiapp::ZipEntry> StoredSongEntries()
    {
        ScratchFolder folder;
        auto path = folder.Path(L"Demo.midisequence");
        Sequence song{};
        auto& track = song.Tracks.emplace_back();
        track.Id = L"keys";
        track.Script.emplace().Bytes = std::make_shared<std::string const>("function onMessage(m){ forward(m); }\r\n");
        bool converted{};
        VERIFY_IS_TRUE(SaveSequenceFile(path, SnapshotSequenceFile(song), converted));
        auto file = midiapp::ReadFileBytes(path, 1024 * 1024);
        std::vector<midiapp::ZipEntry> entries;
        VERIFY_IS_TRUE(midiapp::ReadStoredZip(file.Bytes, 16, entries) == midiapp::ZipStatus::Read);
        return entries;
    }
}

void SequenceSerializerTests::RecompressedSongNeedsConsentAndReviewsEvenUnchangedScripts()
{
    auto entries = StoredSongEntries();
    auto bytes = midiapp::BuildZip(entries, midiapp::ZipCompression::Deflate);
    Sequence song{};
    auto pending = ReadSequenceBytes(bytes, song);
    VERIFY_IS_TRUE(pending.Status == SequenceReadStatus::NeedsPackRecovery && song.Tracks.empty());
    bytes.clear(); // The decision belongs to the snapshot, not to the file at the path now.
    VERIFY_IS_TRUE(RecoverSequencePack(pending, song).Succeeded());
    auto const& attachment = song.Tracks.at(0).Script;
    VERIFY_IS_TRUE(attachment && attachment->ChangedOutside);
    VERIFY_IS_TRUE(*attachment->Bytes == "function onMessage(m){ forward(m); }\r\n");
    for (auto& entry : entries) { if (entry.Name.ends_with(L".js")) { entry.Bytes = { '/', '/', 'x' }; } }
    pending = ReadSequenceBytes(midiapp::BuildZip(entries, midiapp::ZipCompression::Deflate), song);
    VERIFY_IS_TRUE(RecoverSequencePack(pending, song).Succeeded());
    VERIFY_IS_TRUE(song.Tracks.at(0).Script->ChangedOutside && *song.Tracks.at(0).Script->Bytes == "//x");
}

void SequenceSerializerTests::RecompressedSongRejectsUnlistedOversizedAndDamagedEntries()
{
    auto entries = StoredSongEntries();
    Sequence song{};
    auto inspect = [&] { return ReadSequenceBytes(midiapp::BuildZip(entries, midiapp::ZipCompression::Deflate), song); };
    entries.push_back({ L"other.js", { 'x' } });
    auto pending = inspect();
    VERIFY_IS_TRUE(pending.Status == SequenceReadStatus::NeedsPackRecovery);
    VERIFY_IS_TRUE(RecoverSequencePack(pending, song).Status == SequenceReadStatus::DamagedPack && song.Tracks.empty());
    entries.back().Name = L"scripts/large.js";
    entries.back().Bytes.resize(256 * 1024 + 1);
    VERIFY_IS_TRUE(inspect().Status == SequenceReadStatus::TooLarge);
    entries.pop_back();
    auto bytes = midiapp::BuildZip(entries, midiapp::ZipCompression::Deflate);
    bytes.at(14) ^= 1; // Local CRC no longer matches the directory.
    VERIFY_IS_TRUE(ReadSequenceBytes(bytes, song).Status == SequenceReadStatus::DamagedPack);
}

void SequenceSerializerTests::ADamagedPackIsRecognizedFromItsFirstBytes()
{
    Sequence sequence{};
    sequence.Name = L"Left over";

    // The four bytes select the pack reader, not the JSON reader.
    auto const result = ReadSequenceBytes(ZipBytes(64), sequence);

    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::DamagedPack), static_cast<int>(result.Status));
    VERIFY_IS_FALSE(result.Succeeded());
    VERIFY_IS_TRUE(sequence.Name.empty());
    VERIFY_ARE_EQUAL(WriteSequenceJson(Sequence{}), WriteSequenceJson(sequence));

    sequence.Name = L"Left over";
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::DamagedPack), static_cast<int>(ReadSequenceBytes(ZipBytes(4), sequence).Status));
    VERIFY_IS_TRUE(sequence.Name.empty());

    // Near misses are only text that isn't JSON: three bytes, a zip with no files in it, and a
    // byte order mark in front.
    std::vector<std::vector<uint8_t>> const nearMisses{
        { 0x50, 0x4B, 0x03 },
        { 0x50, 0x4B, 0x05, 0x06 },
        { 0xEF, 0xBB, 0xBF, 0x50, 0x4B, 0x03, 0x04 } };

    for (auto const& bytes : nearMisses)
    {
        VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotJson), static_cast<int>(ReadSequenceBytes(bytes, sequence).Status));
    }
}

void SequenceSerializerTests::BytesReadTheSameAsText()
{
    auto const text = WriteSequenceJson(testdata::SampleSequence());

    Sequence fromText{};
    VERIFY_IS_TRUE(ReadSequenceJson(text, fromText).Succeeded());

    for (auto const byteOrderMark : { false, true })
    {
        Sequence fromBytes{};
        VERIFY_IS_TRUE(ReadSequenceBytes(Utf8Bytes(text, byteOrderMark), fromBytes).Succeeded());

        VERIFY_ARE_EQUAL(text, WriteSequenceJson(fromBytes));
        VERIFY_ARE_EQUAL(WriteSequenceJson(fromText), WriteSequenceJson(fromBytes));
    }
}

void SequenceSerializerTests::OtherBytesKeepTheirStatuses()
{
    Sequence sequence{};

    auto const status = [&](std::wstring const& text, bool byteOrderMark)
    {
        return static_cast<int>(ReadSequenceBytes(Utf8Bytes(text, byteOrderMark), sequence).Status);
    };

    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotJson), status(L"MThd", false));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotJson), status(L"[1, 2, 3]", false));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotJson), status(L"", false));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotASequence), status(L"{}", false));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotASequence), status(L"{}", true));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotASequence), status(LR"({ "formatVersion": 1, "pages": [] })", true));
}

void SequenceSerializerTests::AFileIsReadFromItsPath()
{
    ScratchFolder folder{};
    VERIFY_IS_TRUE(folder.Created());

    auto const text = WriteSequenceJson(testdata::SampleSequence());
    constexpr uint64_t room = 16u * 1024 * 1024;
    constexpr uint64_t tiny = 16;

    VERIFY_IS_TRUE(folder.Write(L"Plain.midisequence", Utf8Bytes(text, false)));
    VERIFY_IS_TRUE(folder.Write(L"Marked.midisequence", Utf8Bytes(text, true)));
    VERIFY_IS_TRUE(folder.Write(L"Newer.midisequence", ZipBytes(1024)));

    Sequence sequence{};

    for (auto const* name : { L"Plain.midisequence", L"Marked.midisequence" })
    {
        auto const read = ReadSequenceFile(folder.Path(name), room, sequence);

        VERIFY_IS_TRUE(read.has_value());
        VERIFY_IS_TRUE(read->Succeeded());
        VERIFY_ARE_EQUAL(text, WriteSequenceJson(sequence));
    }

    // A zip is recognized, and no sequence comes out, whether the whole file could be read or
    // it was over the limit.
    for (auto const limit : { room, tiny })
    {
        sequence.Name = L"Left over";
        auto const newer = ReadSequenceFile(folder.Path(L"Newer.midisequence"), limit, sequence);

        VERIFY_IS_TRUE(newer.has_value());
        VERIFY_ARE_EQUAL(static_cast<int>(limit == room ? SequenceReadStatus::DamagedPack : SequenceReadStatus::TooLarge), static_cast<int>(newer->Status));
        VERIFY_IS_TRUE(sequence.Name.empty());
    }

    // A sequence over the limit, and a file that isn't there, aren't read, and aren't mistaken
    // for a newer format.
    sequence.Name = L"Left over";
    VERIFY_IS_FALSE(ReadSequenceFile(folder.Path(L"Plain.midisequence"), tiny, sequence).has_value());
    VERIFY_IS_TRUE(sequence.Name.empty());
    VERIFY_IS_FALSE(ReadSequenceFile(folder.Path(L"Missing.midisequence"), room, sequence).has_value());
}

void SequenceSerializerTests::SomethingElseIsRefused()
{
    Sequence sequence{};

    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotJson), static_cast<int>(ReadSequenceJson(L"MThd", sequence).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotJson), static_cast<int>(ReadSequenceJson(L"[1, 2, 3]", sequence).Status));
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotASequence), static_cast<int>(ReadSequenceJson(L"{}", sequence).Status));

    // A MIDI Glass layout is JSON, but not a sequence.
    VERIFY_ARE_EQUAL(static_cast<int>(SequenceReadStatus::NotASequence),
        static_cast<int>(ReadSequenceJson(LR"({ "formatVersion": 1, "pages": [] })", sequence).Status));
}

void SequenceSerializerTests::DamagedValuesAreClampedOrSkipped()
{
    SequenceReadResult result{};

    auto const read = ReadOrFail(MinimalFile(LR"(
  "tempo": [ { "tick": -50, "bpm": 1e300 }, "fast" ],
  "meter": [ { "tick": 0, "numerator": 900, "denominator": 3 } ],
  "tags": [ { "tick": 10, "text": "" }, "not a tag", { "tick": 20, "text": "Real\u202E tag" } ],
  "clips": [ {
    "id": "c-1", "length": -10,
    "notes": [ [0, 10, 99, 300, 70000], [5], "x", [1, 2, 3, 4, 5, 6, 7, 8, 900], ["a", 1, 1, 1, 1] ],
    "events": [ [0, "40B14A00"], [0, "zz"], [0, "20B00764"], [1] ]
  } ])"), &result);

    VERIFY_IS_TRUE(result.SkippedItems >= 7);

    VERIFY_ARE_EQUAL(int64_t{ 0 }, read.Tempo.front().Tick);
    VERIFY_ARE_EQUAL(MaximumBeatsPerMinute, read.Tempo.front().BeatsPerMinute);

    VERIFY_ARE_EQUAL(uint8_t{ 64 }, read.Meter.front().Numerator);
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, read.Meter.front().Denominator);

    // Direction overrides are taken out of text, so a name can't disguise itself.
    VERIFY_ARE_EQUAL(size_t{ 1 }, read.Tags.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Real tag" }, read.Tags[0].Text);

    auto const& clip = read.Clips.front();
    VERIFY_ARE_EQUAL(int64_t{ 1 }, clip.Length);
    VERIFY_ARE_EQUAL(size_t{ 2 }, clip.Notes.size());
    VERIFY_ARE_EQUAL(uint8_t{ 15 }, clip.Notes[0].Channel);
    VERIFY_ARE_EQUAL(uint8_t{ 127 }, clip.Notes[0].Number);
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, clip.Notes[0].Velocity);
    VERIFY_ARE_EQUAL(uint8_t{ 100 }, clip.Notes[1].Chance);

    // Only the message with the right number of words for its type survives.
    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Events.size());
    VERIFY_ARE_EQUAL(0x20B00764u, clip.Events[0].Words[0]);
}

void SequenceSerializerTests::CountsStopAtTheLimits()
{
    std::wstring notes{};

    for (int i = 0; i < 50; ++i)
    {
        notes += std::format(L"{}[{}, 10, 0, 60, 1000]", i == 0 ? L"" : L", ", i * 10);
    }

    std::wstring tracks{};

    for (int i = 0; i < 30; ++i)
    {
        tracks += std::format(L"{}{{ \"id\": \"t-{}\", \"name\": \"T\" }}", i == 0 ? L"" : L", ", i);
    }

    auto const text = std::format(L"{{ \"fileVersion\": 1, \"tracks\": [ {} ], \"clips\": [ {{ \"id\": \"c\", \"notes\": [ {} ] }} ] }}", tracks, notes);

    SequenceLimits limits{};
    limits.MaximumNotesPerClip = 20;
    limits.MaximumTracks = 10;

    SequenceReadResult result{};
    auto const read = ReadOrFail(text, &result, limits);

    VERIFY_ARE_EQUAL(size_t{ 20 }, read.Clips.front().Notes.size());
    VERIFY_ARE_EQUAL(size_t{ 10 }, read.Tracks.size());
    VERIFY_ARE_EQUAL(size_t{ 50 }, result.SkippedItems);

    // Folders nested past the limit are left out rather than followed.
    std::wstring nested{ L"{ \"id\": \"t-deep\", \"name\": \"Deep\" }" };

    for (int depth = 0; depth < 40; ++depth)
    {
        nested = std::format(L"{{ \"id\": \"f-{}\", \"kind\": \"folder\", \"name\": \"F\", \"tracks\": [ {} ] }}", depth, nested);
    }

    auto const deep = ReadOrFail(std::format(L"{{ \"fileVersion\": 1, \"tracks\": [ {} ] }}", nested));
    VERIFY_IS_NULL(FindTrack(deep, L"t-deep"));
    VERIFY_IS_TRUE(CountTracks(deep) <= SequenceLimits{}.MaximumFolderDepth);
}

void SequenceSerializerTests::AnotherResolutionIsScaled()
{
    auto const read = ReadOrFail(MinimalFile(LR"(
  "ticksPerQuarterNote": 480,
  "tags": [ { "tick": 480, "text": "Beat 2" } ],
  "clips": [ { "id": "c-1", "length": 1920, "notes": [ [480, 240, 0, 60, 1000] ], "events": [ [240, "20B00764"] ] } ])"));

    VERIFY_ARE_EQUAL(TicksPerQuarterNote, read.Tags[0].Tick);

    auto const& clip = read.Clips.front();
    VERIFY_ARE_EQUAL(TicksPerQuarterNote * 4, clip.Length);
    VERIFY_ARE_EQUAL(TicksPerQuarterNote, clip.Notes[0].Tick);
    VERIFY_ARE_EQUAL(TicksPerQuarterNote / 2, clip.Notes[0].Length);
    VERIFY_ARE_EQUAL(TicksPerQuarterNote / 2, clip.Events[0].Tick);

    // Written back at 960.
    VERIFY_IS_TRUE(Contains(WriteSequenceJson(read), L"\"ticksPerQuarterNote\": 960"));
}

void SequenceSerializerTests::MessagesReadAndWriteAsText()
{
    ClipEvent event{};

    VERIFY_IS_TRUE(UmpFromText(L"40b14a00 80000000", event));
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, event.WordCount);
    VERIFY_ARE_EQUAL(0x40B14A00u, event.Words[0]);
    VERIFY_ARE_EQUAL(0x80000000u, event.Words[1]);
    VERIFY_ARE_EQUAL(std::wstring{ L"40B14A00 80000000" }, UmpToText(event));

    VERIFY_IS_TRUE(UmpFromText(L"  20B00764  ", event));
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, event.WordCount);

    // The word count has to match the message type.
    VERIFY_IS_FALSE(UmpFromText(L"40B14A00", event));
    VERIFY_IS_FALSE(UmpFromText(L"20B00764 00000000", event));
    VERIFY_IS_FALSE(UmpFromText(L"", event));
    VERIFY_IS_FALSE(UmpFromText(L"2OB00764", event));
    VERIFY_IS_FALSE(UmpFromText(L"120B00764", event));
    VERIFY_IS_FALSE(UmpFromText(L"F0000000 0 0 0 0", event));
}

void SequenceSerializerTests::TrackNotationRoundTrips()
{
    SequenceReadResult result{};

    auto const read = ReadOrFail(LR"({ "fileVersion": 1, "tracks": [
  { "id": "t-old", "name": "Old" },
  { "id": "t-pitched", "name": "Pitched", "notation": "pitched" },
  { "id": "t-drums", "name": "Drums", "notation": "percussion" },
  { "id": "t-auto", "name": "Auto", "notation": "auto" },
  { "id": "t-newer", "name": "Newer", "notation": "tablature" },
  { "id": "t-wrong", "name": "Wrong", "notation": 2 },
  { "id": "f-1", "kind": "folder", "name": "Folder", "notation": "percussion", "tracks": [] } ] })", &result);

    // A file from before the setting, and "auto", are automatic.
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Auto), static_cast<int>(FindTrack(read, L"t-old")->Notation));
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Auto), static_cast<int>(FindTrack(read, L"t-auto")->Notation));
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Pitched), static_cast<int>(FindTrack(read, L"t-pitched")->Notation));
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Percussion), static_cast<int>(FindTrack(read, L"t-drums")->Notation));

    // A value this version doesn't know is counted, not guessed at. Folders hold no notes, so
    // one on a folder is counted too, and the folder stays automatic.
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Auto), static_cast<int>(FindTrack(read, L"t-newer")->Notation));
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Auto), static_cast<int>(FindTrack(read, L"t-wrong")->Notation));
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Auto), static_cast<int>(FindTrack(read, L"f-1")->Notation));
    VERIFY_ARE_EQUAL(size_t{ 3 }, result.SkippedItems);

    // Only the two choices are written; automatic is left out, as a file from before has it.
    auto const text = WriteSequenceJson(read);
    VERIFY_IS_TRUE(Contains(text, L"\"notation\": \"pitched\""));
    VERIFY_IS_TRUE(Contains(text, L"\"notation\": \"percussion\""));
    VERIFY_IS_FALSE(Contains(text, L"\"auto\""));
    VERIFY_IS_FALSE(Contains(text, L"tablature"));

    auto const again = ReadOrFail(text, &result);
    VERIFY_ARE_EQUAL(size_t{ 0 }, result.SkippedItems);
    VERIFY_ARE_EQUAL(text, WriteSequenceJson(again));

    // A track edit keeps it for undo, the way every other track setting is kept.
    auto song = again;
    auto before = song.Tracks;
    FindTrack(song, L"t-old")->Notation = TrackNotation::Percussion;
    auto change = MakeTracksChange(std::move(before), song.Tracks);
    change->Revert(song);
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Auto), static_cast<int>(FindTrack(song, L"t-old")->Notation));
    change->Apply(song);
    VERIFY_ARE_EQUAL(static_cast<int>(TrackNotation::Percussion), static_cast<int>(FindTrack(song, L"t-old")->Notation));
}
