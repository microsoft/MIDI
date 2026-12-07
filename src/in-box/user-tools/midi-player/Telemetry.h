// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiPlayerTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiPlayerTelemetryProvider,
        "Microsoft.Windows.Midi2.Player",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Player").Guid
        // {d73d6253-7040-57b5-91da-fff865d35aed}
        (0xd73d6253, 0x7040, 0x57b5, 0x91, 0xda, 0xff, 0xf8, 0x65, 0xd3, 0x5a, 0xed))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiPlayerTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiPlayer"

#include "MidiAppTelemetry.h"
