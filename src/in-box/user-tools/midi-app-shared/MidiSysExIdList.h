// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Manufacturer names for SysEx IDs, from the MIDI Association's table of assigned numbers. The
// tools ship a copy (MidiSysExIds.json, written by build\update-midi-sysex-ids.ps1) and MIDI
// Explorer can refresh its own when the person using it asks.
//
// Plain C++ apart from Windows.Data.Json, no pch, so the unit tests compile it as it ships.

#include <sal.h>

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace midiapp
{
    struct SysExIdEntry
    {
        // "41", or "00 00 41" for a three byte ID
        std::wstring Id{};
        std::wstring Name{};
    };

    // Reads the table rows from the MIDI Association's page. Keep in step with
    // build\update-midi-sysex-ids.ps1, which reads the same page. False when the page doesn't
    // look like the table any more (too few rows), so a broken download never replaces a list.
    bool ParseSysExIdTable(_In_ std::wstring_view html, _Out_ std::vector<SysExIdEntry>& entries) noexcept;

    // The file format both write.
    std::wstring SysExIdListToJson(
        _In_ std::vector<SysExIdEntry> const& entries,
        _In_ std::wstring_view source,
        _In_ std::wstring_view retrieved);

    class MidiSysExIdList
    {
    public:
        // Reads a list in the file format. False when it can't be read; the list is unchanged.
        bool Load(_In_ std::wstring_view json) noexcept;

        // The name for the manufacturer bytes a message carries. MIDI-CI always sends three bytes:
        // a one byte ID is in the first byte with two zeros after it. Empty when the list doesn't
        // have it.
        std::wstring NameFor(_In_ std::span<uint8_t const> manufacturer) const noexcept;

        // The list's date, as yyyy-mm-dd, which is how a refreshed list is told from the built-in one.
        std::wstring const& Retrieved() const noexcept { return m_retrieved; }
        size_t Count() const noexcept { return m_names.size(); }

    private:
        std::map<std::wstring, std::wstring, std::less<>> m_names{};
        std::wstring m_retrieved{};
    };
}
