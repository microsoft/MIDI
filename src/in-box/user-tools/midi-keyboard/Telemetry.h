// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiKeyboardTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiKeyboardTelemetryProvider,
        "Microsoft.Windows.Midi2.VirtualKeyboard",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.VirtualKeyboard").Guid
        // {4d757852-a6e6-5490-86d9-4ac9794015e1}
        (0x4d757852, 0xa6e6, 0x5490, 0x86, 0xd9, 0x4a, 0xc9, 0x79, 0x40, 0x15, 0xe1))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiKeyboardTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiKeyboard"

#include "MidiAppTelemetry.h"
