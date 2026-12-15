// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "SequencePack.h"
#include "ContentPack.h"
#include "MidiAppFileIo.h"
#include "MidiScriptReview.h"
#include "RecentSequences.h"
#include <filesystem>
#include <set>

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t Primary[] = L"sequence.json";
        constexpr size_t MaximumScriptBytes = 256 * 1024;
        // Recovery may need both the expanded entries and a stored archive in memory.
        constexpr size_t MaximumRecoveryBytes = 64 * 1024 * 1024;

        bool IsTrackScriptFile(_In_ std::wstring const& file)
        {
            return file.starts_with(L"scripts/") && file.ends_with(L".js") && midiapp::IsAllowedContentPackPath(file);
        }

        SequenceReadStatus RecoveryDirectory(_In_ std::span<uint8_t const> bytes, _Inout_ midiapp::ZipReader& reader)
        {
            if (bytes.size() > MaximumRecoveryBytes) { return SequenceReadStatus::TooLarge; }
            if (reader.Open(bytes, midiapp::MaximumContentPackEntries, true) != midiapp::ZipStatus::Read) { return SequenceReadStatus::DamagedPack; }
            size_t remaining = MaximumRecoveryBytes;
            bool deflated{}, primary{}, manifest{};
            auto less = [](std::wstring const& a, std::wstring const& b)
            {
                return ::CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_LESS_THAN;
            };
            std::set<std::wstring, decltype(less)> names;
            for (auto const& item : reader.Items())
            {
                bool const folder = item.Name.ends_with(L'/');
                auto name = folder ? item.Name.substr(0, item.Name.size() - 1) : item.Name;
                if (!midiapp::IsAllowedContentPackPath(name) || !names.insert(name).second ||
                    (folder && (name.find(L'/') != name.npos || item.Size != 0))) { return SequenceReadStatus::DamagedPack; }
                auto const cap = IsTrackScriptFile(name) ? MaximumScriptBytes : name == Primary ? MaximumRecoveryBytes : size_t{ 1024 * 1024 };
                if (item.Size > cap || item.Size > remaining) { return SequenceReadStatus::TooLarge; }
                remaining -= item.Size;
                if (!folder)
                {
                    deflated |= item.Method == 8;
                    primary |= name == Primary;
                    manifest |= name == midiapp::ContentPackManifestName;
                }
            }
            return deflated && primary && manifest ? SequenceReadStatus::NeedsPackRecovery : SequenceReadStatus::DamagedPack;
        }

        bool LoadSources(_Inout_ std::vector<Track>& tracks, _In_ midiapp::OpenedContentPack const& pack, _Inout_ std::set<std::wstring>& used, _In_ bool recovered)
        {
            for (auto& track : tracks)
            {
                if (!LoadSources(track.Children, pack, used, recovered)) { return false; }
                if (!track.Script) { continue; }
                auto& script = *track.Script;
                if (!IsTrackScriptFile(script.File) || !used.insert(script.File).second) { return false; }
                auto const entry = pack.FindFile(script.File);
                if (!entry) { continue; } // A missing file is still an attachment; it drops its input.
                if (entry->Bytes.size() > MaximumScriptBytes) { return false; }
                auto source = std::make_shared<std::string const>(entry->Bytes.begin(), entry->Bytes.end());
                if (!MidiScriptSource::Read(*source)) { return false; }
                script.Bytes = std::move(source);
                script.ChangedOutside = recovered || std::ranges::find(pack.ChangedFiles, script.File) != pack.ChangedFiles.end();
            }
            return true;
        }
    }

    _Use_decl_annotations_
    std::wstring TrackScriptPath(std::wstring_view id)
    {
        // Imported track IDs can contain anything. Hash the exact ID before using it as a zip name.
        auto const utf8 = ToUtf8(id);
        auto const hash = midiapp::Sha256Hex(reinterpret_cast<uint8_t const*>(utf8.data()), utf8.size());
        if (hash.empty()) { throw std::runtime_error("Unable to hash track ID"); }
        return L"scripts/" + hash + L".js";
    }

    _Use_decl_annotations_
    SequenceFileSnapshot SnapshotSequenceFile(Sequence const& sequence)
    {
        SequenceFileSnapshot image{ ToUtf8(WriteSequenceJson(sequence)), {} };
        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            if (track.Script && !track.IsFolder) { image.Scripts.emplace_back(TrackScriptPath(track.Id), track.Script->Bytes); }
            return true;
        });
        return image;
    }

    _Use_decl_annotations_
    bool SaveSequenceFile(std::wstring const& path, SequenceFileSnapshot const& snapshot, bool& converted, std::wstring const& protectedOriginal)
    {
        converted = false;
        if (!protectedOriginal.empty())
        {
            if (SameSequencePath(path, protectedOriginal)) { return false; }
            std::error_code error;
            if (std::filesystem::exists(path, error) && std::filesystem::exists(protectedOriginal, error) &&
                std::filesystem::equivalent(path, protectedOriginal, error)) { return false; }
            if (error) { return false; }
        }
        if (snapshot.Scripts.empty()) { return midiapp::WriteFileBytes(path, snapshot.Json.data(), snapshot.Json.size()).Succeeded(); }
        if (snapshot.Scripts.size() > midiapp::MaximumContentPackEntries - 2) { return false; }
        std::vector<midiapp::ContentPackInput> files{ { Primary, { snapshot.Json.begin(), snapshot.Json.end() }, {} } };
        for (auto const& [name, bytes] : snapshot.Scripts)
        {
            if (!bytes) { continue; }
            if (bytes->size() > MaximumScriptBytes) { return false; }
            files.push_back({ name, { bytes->begin(), bytes->end() }, {} });
        }
        auto const pack = midiapp::BuildContentPack(midiapp::ContentPackKind::MidiSequence, Primary, files);
        if (pack.empty() || pack.size() > midiapp::MaximumContentPackBytes) { return false; }

        std::filesystem::path target{ path };
        std::error_code ec;
        bool const exists = std::filesystem::exists(target, ec);
        if (ec) { return false; }
        bool const converting = exists && !midiapp::FileStartsWithZipSignature(path);
        if (converting)
        {
            auto const earlier = target.parent_path() / L"Earlier versions";
            std::filesystem::create_directories(earlier, ec);
            if (ec) { return false; }
            auto const backup = earlier / (target.stem().wstring() + L"-" + NewId(L"plain") + target.extension().wstring());
            if (!::CopyFileW(path.c_str(), backup.c_str(), TRUE)) { return false; }
        }
        if (!midiapp::WriteFileBytes(path, pack.data(), pack.size()).Succeeded()) { return false; }
        converted = converting;
        return true;
    }

    static SequenceReadResult ReadStoredSequence(_In_ std::vector<uint8_t> bytes, _Out_ Sequence& sequence, _In_ SequenceLimits const& limits, _In_ bool recovered)
    {
        sequence = {};
        if (bytes.size() > midiapp::MaximumContentPackBytes) { return { SequenceReadStatus::TooLarge }; }
        midiapp::ContentPackVerifyOptions options{};
        options.RecoverSequenceEdits = true;
        auto pack = midiapp::OpenContentPack(bytes, midiapp::ContentPackKind::MidiSequence, options);
        if (!pack.Succeeded())
        {
            if (pack.Problem == midiapp::ContentPackProblem::NewerFormat) { return { SequenceReadStatus::NewerFormat }; }
            if (pack.Problem == midiapp::ContentPackProblem::WrongKind) { return { SequenceReadStatus::WrongPackKind }; }
            if (!recovered && (pack.Problem == midiapp::ContentPackProblem::Compressed || pack.Problem == midiapp::ContentPackProblem::Damaged))
            {
                midiapp::ZipReader reader;
                SequenceReadResult result{ RecoveryDirectory(bytes, reader) };
                if (result.Status == SequenceReadStatus::NeedsPackRecovery)
                {
                    result.RecoveryBytes = std::make_shared<std::vector<uint8_t> const>(std::move(bytes));
                }
                return result;
            }
            return { SequenceReadStatus::DamagedPack };
        }
        auto const primary = pack.FindFile(Primary);
        if (pack.Manifest.Primary != Primary || !primary) { return { SequenceReadStatus::DamagedPack }; }
        // A primary file is JSON, never another pack.
        if (midiapp::StartsWithZipSignature(primary->Bytes)) { return { SequenceReadStatus::DamagedPack }; }
        Sequence song{};
        auto result = ReadSequenceBytes(primary->Bytes, song, limits);
        if (!result.Succeeded()) { return result; }
        std::set<std::wstring> used;
        if (!LoadSources(song.Tracks, pack, used, recovered)) { return { SequenceReadStatus::DamagedPack }; }
        result.JsonChangedOutside = std::ranges::find(pack.ChangedFiles, Primary) != pack.ChangedFiles.end();
        sequence = std::move(song);
        return result;
    }

    _Use_decl_annotations_
    SequenceReadResult ReadSequencePack(std::span<uint8_t const> bytes, Sequence& sequence, SequenceLimits const& limits)
    {
        if (bytes.size() > midiapp::MaximumContentPackBytes) { sequence = {}; return { SequenceReadStatus::TooLarge }; }
        return ReadStoredSequence({ bytes.begin(), bytes.end() }, sequence, limits, false);
    }

    _Use_decl_annotations_
    SequenceReadResult RecoverSequencePack(SequenceReadResult const& candidate, Sequence& sequence, SequenceLimits const& limits)
    {
        sequence = {};
        if (candidate.Status != SequenceReadStatus::NeedsPackRecovery || !candidate.RecoveryBytes) { return { SequenceReadStatus::DamagedPack }; }
        midiapp::ZipReader reader;
        auto status = RecoveryDirectory(*candidate.RecoveryBytes, reader);
        if (status != SequenceReadStatus::NeedsPackRecovery) { return { status }; }
        std::vector<midiapp::ZipEntry> entries;
        for (auto const& item : reader.Items())
        {
            midiapp::ZipEntry entry{ item.Name, {} };
            if (reader.Extract(item, item.Size, entry.Bytes) != midiapp::ZipStatus::Read) { return { SequenceReadStatus::DamagedPack }; }
            if (!item.Name.ends_with(L'/')) { entries.push_back(std::move(entry)); }
        }
        // Preserve the original manifest (don't generate one from the files being checked).
        auto stored = midiapp::BuildStoredZip(entries);
        entries.clear();
        return ReadStoredSequence(std::move(stored), sequence, limits, true);
    }
}
