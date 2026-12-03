// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Finds installed third-party MIDI driver packages that are known to cause problems with
// Windows MIDI Services.
//
// mididiag and the MIDI Troubleshooting and Repair app both compile this file, so they report
// the same packages. Like mididiag_system_checks, it uses only Win32 and the C++ standard
// library: no WinRT, no WIL and no resources. It only reads, and doesn't need to run elevated.

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mididiag::checks
{
    enum class FlaggedDriverFamily : uint8_t
    {
        // Akai Professional, M-Audio (and Midiman, its old name), Numark, Alesis, RANE and
        // Denon DJ packages dated before 2026, when inMusic released new drivers, and very old
        // Avid packages, which came from the same code. Those older drivers are the most common
        // third-party cause of a MIDI service or app that stops responding when a device is
        // unplugged or closed. Moog and Native Instruments are inMusic brands now, but their
        // drivers come from elsewhere, so they aren't included.
        OldInMusic = 0,

        // ESI's optional "MIDI Port" driver (ESIMidiport.sys) for its USB MIDI interfaces and
        // keyboards, any version. ESI offers it so more than one app can use a device at once,
        // which Windows MIDI Services does with the in-box class driver. ESI's audio interface
        // drivers aren't included.
        EsiMidiPort
    };

    struct FlaggedDriverPackage
    {
        FlaggedDriverFamily Family{ FlaggedDriverFamily::OldInMusic };

        // oemNN.inf as published in %windir%\INF, which is what pnputil takes
        std::wstring PublishedName{};

        // full path of that INF
        std::wstring InfPath{};

        // the INF's Provider, with any %token% resolved
        std::wstring Provider{};

        std::wstring ClassName{};

        // the INF's DriverVer, "mm/dd/yyyy,version"
        std::wstring DriverVer{};

        // stable and machine-readable: "akai", "m_audio", "numark", "alesis", "rane",
        // "denon_dj", "inmusic", "avid" or "esi"
        std::wstring Brand{};

        // the year from DriverVer. 0 when it can't be read.
        uint32_t DriverYear{ 0 };

        // a driver known to stop Windows with a blue screen
        bool KnownToCrash{ false };
    };

    // "inmusic" or "esi_midiport"
    std::wstring_view FamilyName(_In_ FlaggedDriverFamily const family) noexcept;

    // Blocking: reads every oem*.inf in %windir%\INF. Never throws.
    std::vector<FlaggedDriverPackage> FindFlaggedDriverPackages() noexcept;
}
