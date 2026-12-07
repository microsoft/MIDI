// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiSoundModuleTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiSoundModuleTelemetryProvider,
        "Microsoft.Windows.Midi2.SoundModule",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.SoundModule").Guid
        // {6aa4a412-960c-5542-93f5-9875357f8f52}
        (0x6aa4a412, 0x960c, 0x5542, 0x93, 0xf5, 0x98, 0x75, 0x35, 0x7f, 0x8f, 0x52))
};

#define MIDIAPP_TELEMETRY_PROVIDER      MidiSoundModuleTelemetryProvider
#define MIDIAPP_TELEMETRY_EVENT_PREFIX  "MidiSoundModule"

#include "MidiAppTelemetry.h"
