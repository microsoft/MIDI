// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiSettingsTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiSettingsTelemetryProvider,
        "Microsoft.Windows.Midi2.Settings",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Settings").Guid
        // {a0754983-bad3-5c5f-29f3-2949ed06ae4d}
        (0xa0754983, 0xbad3, 0x5c5f, 0x29, 0xf3, 0x29, 0x49, 0xed, 0x06, 0xae, 0x4d))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiSettingsTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiSettings"

#include "MidiAppTelemetry.h"
