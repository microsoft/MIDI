// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace miditroubleshooter
{
    struct ClientModule
    {
        std::wstring Path{};
        std::wstring Version{};
    };

    struct ClientProcess
    {
        DWORD ProcessId{ 0 };
        std::wstring ImageName{};

        // Only the modules that matter to MIDI: the WinRT MIDI APIs, WinMM, wdmaud2 and the
        // Windows MIDI Services client libraries.
        std::vector<ClientModule> MidiModules{};

        // False when the module list could not be read, for example across architectures
        bool ModulesRead{ false };
    };

    // The command-line and GUI apps that the Windows MIDI Services installers ship. Keep in step
    // with $InBoxClientProcessNames in CollectMidiLogs\tttraceall.psm1.
    std::vector<std::wstring> const& InBoxClientProcessNames() noexcept;

    // Every running process whose image name is one of the in-box apps, except this one: the
    // app driving the capture is not the client being diagnosed, and attaching a recorder to
    // the process that is waiting on that recorder is asking for trouble.
    std::vector<ClientProcess> FindRunningInBoxClients() noexcept;

    // Plain text for the capture package, one block per process with its MIDI modules.
    std::wstring DescribeClientProcesses(_In_ std::vector<ClientProcess> const& processes) noexcept;

    // Every running process that has a MIDI API or driver loaded: the WinRT MIDI APIs, the
    // Windows MIDI Services client libraries or wdmaud2, the WinMM MIDI driver. WinMM alone
    // doesn't count. WinMM loads wdmaud2 for every program that plays sound, though, so use
    // LoadsMidiLibrary to tell the MIDI apps apart. Not this app, and not the MIDI service
    // itself. Sees more with administrator rights.
    std::vector<ClientProcess> FindProcessesUsingMidi() noexcept;

    // Plain text for the emergency capture: the same as DescribeClientProcesses, with a title
    // that says what was searched for.
    std::wstring DescribeProcessesUsingMidi(_In_ std::vector<ClientProcess> const& processes) noexcept;

    // The process has a MIDI library loaded, such as the WinRT MIDI APIs, the Windows MIDI
    // Services client libraries or a device maker's MIDI library. False when it has only what
    // WinMM loads for every program that plays sound, which includes wdmaud2 and midimap.
    bool LoadsMidiLibrary(_In_ ClientProcess const& process) noexcept;
}
