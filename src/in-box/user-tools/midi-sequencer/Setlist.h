// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A setlist (design section 79): sequence files in the order they're played, each with the
// transpose it starts with and a tempo of its own if it has one, kept in a .midisetlist file. A
// setlist file comes from anywhere, so everything read from one is checked and capped. No XAML
// here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr wchar_t SetlistFileExtension[] = L".midisetlist";

    // The file version this app writes. A newer one is read for what this version knows.
    inline constexpr uint32_t CurrentSetlistVersion = 1;

    // Far more than any night's set, and still small.
    inline constexpr size_t MaximumSetlistEntries = 500;
    inline constexpr uint64_t MaximumSetlistFileBytes = 1024ull * 1024;
    inline constexpr size_t MaximumSetlistPathLength = 1024;
    inline constexpr size_t MaximumSetlistNameLength = 200;

    // Four octaves either way, in semitones, as a transpose key would set it.
    inline constexpr int32_t MaximumSetlistTranspose = 48;

    struct SetlistEntry
    {
        // Always a full path in memory. The file keeps it relative to the setlist's folder when
        // the sequence is in that folder or under it, so a setlist moves with its songs.
        std::wstring Path{};

        // The live transpose amount the song starts with, and goes back to at each Stop.
        int32_t Transpose{ 0 };

        // A tempo of its own for the song's start, in beats per minute; 0 is the song's own.
        double BeatsPerMinute{ 0 };

        // Keys this version doesn't know, kept as JSON text and written back.
        std::wstring Unknown{};

        bool operator==(SetlistEntry const&) const = default;
    };

    struct Setlist
    {
        std::wstring Name{};
        std::vector<SetlistEntry> Entries{};

        // Next or Previous pressed while playing waits for the end of the song, not for Stop.
        bool SwitchAtSongEnd{ false };

        std::wstring Unknown{};

        bool operator==(Setlist const&) const = default;
    };

    enum class SetlistReadStatus : uint8_t
    {
        Ok,
        TooLarge,
        NotJson,
        NotASetlist,
    };

    struct SetlistReadResult
    {
        SetlistReadStatus Status{ SetlistReadStatus::Ok };

        // Songs left out: not a sequence file, a path that can't be used, or past the cap.
        size_t SkippedEntries{ 0 };

        bool FromNewerVersion{ false };

        bool Succeeded() const noexcept { return Status == SetlistReadStatus::Ok; }
    };

    // The full path a setlist's song refers to, or nothing when it can't be used: empty, too
    // long, control or wildcard characters, a device path (\\?\ or \\.\), a stream after a colon,
    // a path rooted on no drive, or a file that isn't a .midisequence. A relative path is taken
    // from the setlist's folder; an empty folder allows only full paths.
    std::optional<std::wstring> ResolveSetlistPath(_In_ std::wstring_view text, _In_ std::wstring_view setlistFolder) noexcept;

    // What the file keeps for a song: relative to the setlist's folder when it's in it or under
    // it, otherwise the full path.
    std::wstring SetlistPathForFile(_In_ std::wstring_view path, _In_ std::wstring_view setlistFolder);

    // Reads a setlist. Songs that can't be used are skipped and counted.
    SetlistReadResult ReadSetlistJson(_In_ std::wstring const& text, _In_ std::wstring_view setlistFolder, _Out_ Setlist& setlist) noexcept;
    std::wstring WriteSetlistJson(_In_ Setlist const& setlist, _In_ std::wstring_view setlistFolder);

    // Where the sequence at path is in the setlist. The hint is the place it was loaded from,
    // which wins when the same song is in the list twice.
    std::optional<size_t> SetlistPositionOf(_In_ Setlist const& setlist, _In_ std::wstring_view path, _In_ std::optional<size_t> hint) noexcept;

    // The place Next or Previous goes from a place, or from no place (Next goes to the first
    // song). Nothing past either end: a setlist doesn't go round.
    std::optional<size_t> SetlistStep(_In_ Setlist const& setlist, _In_ std::optional<size_t> from, _In_ bool forward) noexcept;

    // The song's tempo map scaled so it starts at the setlist's tempo. Ramps and changes keep
    // their shape, each kept in the tempo range. Nothing changes for 0.
    void ApplySetlistTempo(_Inout_ Sequence& sequence, _In_ double beatsPerMinute);

    // How much a setlist tempo scales the song's own: 1 for none.
    double SetlistTempoFactor(_In_ Sequence const& sequence, _In_ double beatsPerMinute) noexcept;
}
