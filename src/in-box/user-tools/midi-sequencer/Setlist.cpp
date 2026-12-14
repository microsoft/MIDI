// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "Setlist.h"
#include "RecentSequences.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace json = winrt::Windows::Data::Json;

// windows.h makes GetObject a macro for GetObjectW, which hides IJsonValue::GetObject.
#ifdef GetObject
#undef GetObject
#endif

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t KeyVersion[] = L"setlistVersion";
        constexpr wchar_t KeyName[] = L"name";
        constexpr wchar_t KeySwitchAtSongEnd[] = L"switchAtSongEnd";
        constexpr wchar_t KeySongs[] = L"songs";
        constexpr wchar_t KeyPath[] = L"path";
        constexpr wchar_t KeyTranspose[] = L"transpose";
        constexpr wchar_t KeyTempo[] = L"tempo";

        constexpr wchar_t SequenceExtension[] = L".midisequence";

        // Keys this version doesn't know are kept, up to this much text each.
        constexpr size_t MaximumUnknownEntryText = 4096;
        constexpr size_t MaximumUnknownRootText = 16384;

        bool IsLetter(wchar_t c) noexcept
        {
            return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
        }

        // C:\ and the like.
        bool HasDriveRoot(std::wstring_view path) noexcept
        {
            return path.size() >= 3 && IsLetter(path[0]) && path[1] == L':' && path[2] == L'\\';
        }

        // \\server\share. Device paths are turned away before this is asked.
        bool IsUnc(std::wstring_view path) noexcept
        {
            return path.size() > 2 && path[0] == L'\\' && path[1] == L'\\' && path[2] != L'\\';
        }

        bool EqualsIgnoringCase(std::wstring_view left, std::wstring_view right) noexcept
        {
            return left.size() == right.size() && (left.empty() ||
                ::CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL);
        }

        // Checks a full path the way ResolveSetlistPath says.
        bool IsUsableFullPath(std::wstring_view path) noexcept
        {
            if (path.empty() || path.size() > MaximumSetlistPathLength)
            {
                return false;
            }

            auto const drive = HasDriveRoot(path);

            if (!drive && !IsUnc(path))
            {
                return false;
            }

            // A colon anywhere but after the drive letter names a stream or a device.
            for (size_t i = 0; i < path.size(); ++i)
            {
                if (path[i] == L':' && !(drive && i == 1))
                {
                    return false;
                }
            }

            auto const slash = path.find_last_of(L'\\');
            auto const name = slash == std::wstring_view::npos ? path : path.substr(slash + 1);
            constexpr std::wstring_view extension{ SequenceExtension };

            return name.size() > extension.size() && EqualsIgnoringCase(name.substr(name.size() - extension.size()), extension);
        }

        std::wstring Normalized(std::wstring_view text)
        {
            std::wstring path{ text };
            std::replace(path.begin(), path.end(), L'/', L'\\');
            return path;
        }

        std::wstring FolderWithSlash(std::wstring_view folder)
        {
            auto text = Normalized(folder);

            if (!text.empty())
            {
                text = std::filesystem::path{ text }.lexically_normal().wstring();

                if (text.back() != L'\\')
                {
                    text += L'\\';
                }
            }

            return text;
        }

        // Keys of an object that aren't known, as JSON text, or nothing when there are none or too many.
        std::wstring UnknownKeys(json::JsonObject const& object, std::initializer_list<wchar_t const*> known, size_t maximum)
        {
            json::JsonObject unknown{};

            for (auto const& pair : object)
            {
                auto const key = pair.Key();

                if (std::none_of(known.begin(), known.end(), [&key](wchar_t const* name) { return key == name; }))
                {
                    unknown.SetNamedValue(key, pair.Value());
                }
            }

            if (unknown.Size() == 0)
            {
                return {};
            }

            std::wstring text{ unknown.Stringify() };
            return text.size() <= maximum ? text : std::wstring{};
        }

        // Puts kept keys back, never over one this version writes.
        void AddUnknownKeys(json::JsonObject const& object, std::wstring const& text)
        {
            json::JsonObject unknown{ nullptr };

            if (text.empty() || !json::JsonObject::TryParse(text, unknown) || unknown == nullptr)
            {
                return;
            }

            for (auto const& pair : unknown)
            {
                if (!object.HasKey(pair.Key()))
                {
                    object.SetNamedValue(pair.Key(), pair.Value());
                }
            }
        }

        std::optional<double> NumberOf(json::JsonObject const& object, wchar_t const* key)
        {
            if (!object.HasKey(key))
            {
                return std::nullopt;
            }

            auto const value = object.Lookup(key);

            if (value.ValueType() != json::JsonValueType::Number)
            {
                return std::nullopt;
            }

            auto const number = value.GetNumber();
            return std::isfinite(number) ? std::optional<double>{ number } : std::nullopt;
        }
    }

    _Use_decl_annotations_
    std::optional<std::wstring> ResolveSetlistPath(std::wstring_view text, std::wstring_view setlistFolder) noexcept
    {
        try
        {
            if (text.empty() || text.size() > MaximumSetlistPathLength)
            {
                return std::nullopt;
            }

            for (auto const c : text)
            {
                if (c < 32 || c == L'<' || c == L'>' || c == L'"' || c == L'|' || c == L'?' || c == L'*')
                {
                    return std::nullopt;
                }
            }

            auto const path = Normalized(text);

            // \\?\ and \\.\ reach devices and skip the checks Windows makes on a path.
            if (path.starts_with(L"\\\\?\\") || path.starts_with(L"\\\\.\\") || path.starts_with(L"\\??\\"))
            {
                return std::nullopt;
            }

            std::wstring full{};

            if (HasDriveRoot(path) || IsUnc(path))
            {
                full = std::filesystem::path{ path }.lexically_normal().wstring();
            }
            else
            {
                // \Music\Song.midisequence is on whichever drive is current, and C:Song on that
                // drive's current folder: neither means one file.
                if (path.front() == L'\\' || path.find(L':') != std::wstring::npos)
                {
                    return std::nullopt;
                }

                auto const folder = FolderWithSlash(setlistFolder);

                if (folder.empty() || !(HasDriveRoot(folder) || IsUnc(folder)))
                {
                    return std::nullopt;
                }

                full = (std::filesystem::path{ folder } / std::filesystem::path{ path }).lexically_normal().wstring();
            }

            if (!IsUsableFullPath(full))
            {
                return std::nullopt;
            }

            return full;
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    std::wstring SetlistPathForFile(std::wstring_view path, std::wstring_view setlistFolder)
    {
        auto const full = Normalized(path);
        auto const folder = FolderWithSlash(setlistFolder);

        if (folder.empty() || full.size() <= folder.size() || !EqualsIgnoringCase(std::wstring_view{ full }.substr(0, folder.size()), folder))
        {
            return full;
        }

        return full.substr(folder.size());
    }

    _Use_decl_annotations_
    SetlistReadResult ReadSetlistJson(std::wstring const& text, std::wstring_view setlistFolder, Setlist& setlist) noexcept
    {
        setlist = Setlist{};
        SetlistReadResult result{};

        try
        {
            if (text.size() > MaximumSetlistFileBytes)
            {
                result.Status = SetlistReadStatus::TooLarge;
                return result;
            }

            json::JsonObject root{ nullptr };

            if (text.empty() || !json::JsonObject::TryParse(text, root) || root == nullptr)
            {
                result.Status = SetlistReadStatus::NotJson;
                return result;
            }

            auto const version = NumberOf(root, KeyVersion);

            if (!version.has_value() || !root.HasKey(KeySongs) || root.Lookup(KeySongs).ValueType() != json::JsonValueType::Array)
            {
                result.Status = SetlistReadStatus::NotASetlist;
                return result;
            }

            result.FromNewerVersion = *version > static_cast<double>(CurrentSetlistVersion);

            if (root.HasKey(KeyName) && root.Lookup(KeyName).ValueType() == json::JsonValueType::String)
            {
                setlist.Name = std::wstring{ root.Lookup(KeyName).GetString() };

                if (setlist.Name.size() > MaximumSetlistNameLength)
                {
                    setlist.Name.resize(MaximumSetlistNameLength);
                }
            }

            setlist.SwitchAtSongEnd = root.HasKey(KeySwitchAtSongEnd) &&
                root.Lookup(KeySwitchAtSongEnd).ValueType() == json::JsonValueType::Boolean &&
                root.Lookup(KeySwitchAtSongEnd).GetBoolean();

            setlist.Unknown = UnknownKeys(root, { KeyVersion, KeyName, KeySwitchAtSongEnd, KeySongs }, MaximumUnknownRootText);

            for (auto const& value : root.Lookup(KeySongs).GetArray())
            {
                if (setlist.Entries.size() >= MaximumSetlistEntries || value.ValueType() != json::JsonValueType::Object)
                {
                    ++result.SkippedEntries;
                    continue;
                }

                auto const song = value.GetObject();

                if (!song.HasKey(KeyPath) || song.Lookup(KeyPath).ValueType() != json::JsonValueType::String)
                {
                    ++result.SkippedEntries;
                    continue;
                }

                auto const path = ResolveSetlistPath(std::wstring_view{ song.Lookup(KeyPath).GetString() }, setlistFolder);

                if (!path.has_value())
                {
                    ++result.SkippedEntries;
                    continue;
                }

                SetlistEntry entry{};
                entry.Path = *path;

                if (auto const transpose = NumberOf(song, KeyTranspose); transpose.has_value())
                {
                    entry.Transpose = static_cast<int32_t>(std::clamp(std::round(*transpose), -static_cast<double>(MaximumSetlistTranspose), static_cast<double>(MaximumSetlistTranspose)));
                }

                if (auto const tempo = NumberOf(song, KeyTempo); tempo.has_value() && *tempo > 0)
                {
                    entry.BeatsPerMinute = std::clamp(*tempo, MinimumBeatsPerMinute, MaximumBeatsPerMinute);
                }

                entry.Unknown = UnknownKeys(song, { KeyPath, KeyTranspose, KeyTempo }, MaximumUnknownEntryText);
                setlist.Entries.push_back(std::move(entry));
            }
        }
        catch (...)
        {
            setlist = Setlist{};
            result = SetlistReadResult{};
            result.Status = SetlistReadStatus::NotJson;
        }

        return result;
    }

    _Use_decl_annotations_
    std::wstring WriteSetlistJson(Setlist const& setlist, std::wstring_view setlistFolder)
    {
        json::JsonObject root{};
        root.SetNamedValue(KeyVersion, json::JsonValue::CreateNumberValue(CurrentSetlistVersion));

        if (!setlist.Name.empty())
        {
            root.SetNamedValue(KeyName, json::JsonValue::CreateStringValue(setlist.Name.substr(0, MaximumSetlistNameLength)));
        }

        if (setlist.SwitchAtSongEnd)
        {
            root.SetNamedValue(KeySwitchAtSongEnd, json::JsonValue::CreateBooleanValue(true));
        }

        json::JsonArray songs{};

        for (auto const& entry : setlist.Entries)
        {
            if (songs.Size() >= MaximumSetlistEntries || !IsUsableFullPath(Normalized(entry.Path)))
            {
                continue;
            }

            json::JsonObject song{};
            song.SetNamedValue(KeyPath, json::JsonValue::CreateStringValue(SetlistPathForFile(entry.Path, setlistFolder)));

            if (entry.Transpose != 0)
            {
                song.SetNamedValue(KeyTranspose, json::JsonValue::CreateNumberValue(std::clamp(entry.Transpose, -MaximumSetlistTranspose, MaximumSetlistTranspose)));
            }

            if (entry.BeatsPerMinute > 0)
            {
                song.SetNamedValue(KeyTempo, json::JsonValue::CreateNumberValue(std::clamp(entry.BeatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute)));
            }

            AddUnknownKeys(song, entry.Unknown);
            songs.Append(song);
        }

        root.SetNamedValue(KeySongs, songs);
        AddUnknownKeys(root, setlist.Unknown);

        return std::wstring{ root.Stringify() };
    }

    _Use_decl_annotations_
    std::optional<size_t> SetlistPositionOf(Setlist const& setlist, std::wstring_view path, std::optional<size_t> hint) noexcept
    {
        if (path.empty())
        {
            return std::nullopt;
        }

        if (hint.has_value() && *hint < setlist.Entries.size() && SameSequencePath(setlist.Entries[*hint].Path, path))
        {
            return hint;
        }

        for (size_t i = 0; i < setlist.Entries.size(); ++i)
        {
            if (SameSequencePath(setlist.Entries[i].Path, path))
            {
                return i;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::optional<size_t> SetlistStep(Setlist const& setlist, std::optional<size_t> from, bool forward) noexcept
    {
        auto const count = setlist.Entries.size();

        if (count == 0)
        {
            return std::nullopt;
        }

        if (!from.has_value() || *from >= count)
        {
            return forward ? std::optional<size_t>{ 0 } : std::nullopt;
        }

        if (forward)
        {
            return *from + 1 < count ? std::optional<size_t>{ *from + 1 } : std::nullopt;
        }

        return *from > 0 ? std::optional<size_t>{ *from - 1 } : std::nullopt;
    }

    _Use_decl_annotations_
    double SetlistTempoFactor(Sequence const& sequence, double beatsPerMinute) noexcept
    {
        try
        {
            if (!(beatsPerMinute > 0))
            {
                return 1.0;
            }

            auto const target = std::clamp(beatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute);
            auto const start = sequence.Tempo.empty() ? 120.0 : TempoMap{ sequence.Tempo }.BeatsPerMinuteAtTick(0);

            return start > 0 ? target / start : 1.0;
        }
        catch (...)
        {
            return 1.0;
        }
    }

    _Use_decl_annotations_
    void ApplySetlistTempo(Sequence& sequence, double beatsPerMinute)
    {
        if (!(beatsPerMinute > 0))
        {
            return;
        }

        if (sequence.Tempo.empty())
        {
            sequence.Tempo.push_back(TempoPoint{ 0, std::clamp(beatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute), false });
            return;
        }

        auto const factor = SetlistTempoFactor(sequence, beatsPerMinute);

        if (factor == 1.0)
        {
            return;
        }

        for (auto& point : sequence.Tempo)
        {
            point.BeatsPerMinute = std::clamp(point.BeatsPerMinute * factor, MinimumBeatsPerMinute, MaximumBeatsPerMinute);
        }
    }
}
