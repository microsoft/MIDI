// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// "Capture MIDI state now": everything a developer needs from a PC where MIDI has just frozen,
// collected in one go, with no setup beforehand. Unlike the repro log, there's nothing to start
// first; it records the state the PC is in at that moment.
//
// The order matters. The MIDI service is dumped first, before anything else talks to it, so the
// dump shows it exactly as it was stuck. mididiag and midiksinfo go last, with time limits,
// because they talk to the service and to drivers that may not answer.
//
// Needs administrator rights for the dumps. Everything here blocks; run it on a background
// thread.

#include <functional>
#include <string>
#include <vector>

namespace miditroubleshooter::emergency
{
    enum class Step
    {
        ServiceDump,
        AppDumps,
        Services,
        EventLog,
        MidiDiag,
        MidiKsInfo,
        Done
    };

    using ProgressHandler = std::function<void(Step const step)>;

    struct CaptureResult
    {
        // the folder with every file in it, in the temp folder; empty when it couldn't be made
        std::wstring Folder{};

        bool ServiceDumped{ false };
        std::wstring ServiceDumpError{};

        uint32_t AppsFound{ 0 };
        uint32_t AppsToDump{ 0 };
        uint32_t AppsDumped{ 0 };
    };

    struct CaptureContext
    {
        std::wstring ToolVersion{};
        std::wstring WindowsVersion{};
        bool Elevated{ false };
    };

    // Collects everything into a new folder in the temp folder. Never throws. The progress
    // handler is called on the calling thread before each step.
    CaptureResult Capture(_In_ CaptureContext const& context, _In_ ProgressHandler const& progress) noexcept;

    // Puts every file in the folder into one zip. False when the zip couldn't be written, for
    // example because a dump is larger than a zip without zip64 can hold.
    bool ZipFolder(_In_ std::wstring const& folder, _In_ std::wstring const& zipPath) noexcept;

    // The dumps can hold private information, so the folder never stays behind once its files
    // are saved somewhere the customer chose.
    void DeleteFolder(_In_ std::wstring const& folder) noexcept;

    // "midi-state-20261202-133000.zip"
    std::wstring SuggestedFileName();
}
