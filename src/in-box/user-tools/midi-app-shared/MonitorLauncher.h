// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace midiapp
{
    // True when the MIDI monitor app can be found, either installed or in a development build.
    bool IsMonitorAvailable() noexcept;

    // Opens the MIDI monitor watching one endpoint. False when the monitor could not be found
    // or would not start.
    bool LaunchMonitorForEndpoint(_In_ winrt::hstring const& endpointDeviceId) noexcept;

    // The longest text MIDI Explorer takes on its command line, once each line break is
    // written as "\n" (two characters).
    inline constexpr size_t MaximumExplorerMessagesLength = 16384;

    // True when the MIDI Explorer can be found, either installed or in a development build.
    bool IsExplorerAvailable() noexcept;

    // Opens a new MIDI Explorer with these messages in its editor, as UMP words or as MIDI 1.0
    // bytes, one per line, # for comments. Nothing is sent until the customer presses Send.
    // False when MIDI Explorer could not be found or started, or the text is too long.
    bool LaunchExplorerWithMessages(_In_ std::wstring_view messages, _In_ bool umpWords) noexcept;

    // True when Windows MIDI Multitool can be found, either installed or in a development build.
    bool IsMultitoolAvailable() noexcept;

    // Opens Windows MIDI Multitool on one of its pages, named the way its command line names
    // them, such as "umpfields". False when the Multitool could not be found or started.
    bool LaunchMultitoolPage(_In_ std::wstring_view page) noexcept;
}
