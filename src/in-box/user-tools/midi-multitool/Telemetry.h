// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

class MidiMultitoolTelemetryProvider : public wil::TraceLoggingProvider
{
    IMPLEMENT_TRACELOGGING_CLASS_WITH_MICROSOFT_TELEMETRY(
        MidiMultitoolTelemetryProvider,
        "Microsoft.Windows.Midi2.Multitool",
        //  PS> [System.Diagnostics.Tracing.EventSource]::new("Microsoft.Windows.Midi2.Multitool").Guid
        // {8af18d40-0d46-58c0-cddc-f448e207ef89}
        (0x8af18d40, 0x0d46, 0x58c0, 0xcd, 0xdc, 0xf4, 0x48, 0xe2, 0x07, 0xef, 0x89))
};

#define MIDI_MULTITOOL_TRACE_EVENT_ERROR                  "MidiMultitool.Error"
#define MIDI_MULTITOOL_TRACE_EVENT_WARNING                "MidiMultitool.Warning"
#define MIDI_MULTITOOL_TRACE_EVENT_INFO                   "MidiMultitool.Info"

#define MIDI_MULTITOOL_TRACE_LOCATION_FIELD               "location"
#define MIDI_MULTITOOL_TRACE_MESSAGE_FIELD                "message"
#define MIDI_MULTITOOL_TRACE_HRESULT_FIELD                "hresult"
#define MIDI_MULTITOOL_TRACE_ERROR_FIELD                  "error"
#define MIDI_MULTITOOL_TRACE_ENDPOINT_DEVICE_ID_FIELD     "endpoint id"

#define MIDI_MULTITOOL_LOG_INFO(messageText)                                                       \
    TraceLoggingWrite(                                                                           \
        MidiMultitoolTelemetryProvider::Provider(),                                               \
        MIDI_MULTITOOL_TRACE_EVENT_INFO,                                                           \
        TraceLoggingString(__FUNCTION__, MIDI_MULTITOOL_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                  \
        TraceLoggingWideString((messageText), MIDI_MULTITOOL_TRACE_MESSAGE_FIELD)                  \
    )

#define MIDI_MULTITOOL_LOG_INFO_WITH_ENDPOINT(messageText, endpointId)                             \
    TraceLoggingWrite(                                                                           \
        MidiMultitoolTelemetryProvider::Provider(),                                               \
        MIDI_MULTITOOL_TRACE_EVENT_INFO,                                                           \
        TraceLoggingString(__FUNCTION__, MIDI_MULTITOOL_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                  \
        TraceLoggingWideString((messageText), MIDI_MULTITOOL_TRACE_MESSAGE_FIELD),                 \
        TraceLoggingWideString((endpointId), MIDI_MULTITOOL_TRACE_ENDPOINT_DEVICE_ID_FIELD)        \
    )

#define MIDI_MULTITOOL_LOG_HRESULT_EXCEPTION(ex, messageText)                                      \
    LOG_IF_FAILED(static_cast<HRESULT>((ex).code()));                                            \
    TraceLoggingWrite(                                                                           \
        MidiMultitoolTelemetryProvider::Provider(),                                               \
        MIDI_MULTITOOL_TRACE_EVENT_ERROR,                                                          \
        TraceLoggingString(__FUNCTION__, MIDI_MULTITOOL_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),                                                 \
        TraceLoggingWideString((messageText), MIDI_MULTITOOL_TRACE_MESSAGE_FIELD),                 \
        TraceLoggingHResult(static_cast<HRESULT>((ex).code()), MIDI_MULTITOOL_TRACE_HRESULT_FIELD),\
        TraceLoggingWideString((ex).message().c_str(), MIDI_MULTITOOL_TRACE_ERROR_FIELD)           \
    )

#define MIDI_MULTITOOL_LOG_GENERAL_EXCEPTION(messageText)                                          \
    LOG_IF_FAILED(E_FAIL);                                                                       \
    TraceLoggingWrite(                                                                           \
        MidiMultitoolTelemetryProvider::Provider(),                                               \
        MIDI_MULTITOOL_TRACE_EVENT_ERROR,                                                          \
        TraceLoggingString(__FUNCTION__, MIDI_MULTITOOL_TRACE_LOCATION_FIELD),                     \
        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),                                                 \
        TraceLoggingWideString((messageText), MIDI_MULTITOOL_TRACE_MESSAGE_FIELD)                  \
    )

// Every public entry point that can be reached from XAML or from a MIDI callback is wrapped
// so that an escaping exception can never terminate the process.
#define MIDI_MULTITOOL_CATCH_AND_LOG(messageText)                                                  \
    catch (winrt::hresult_error const& ex)                                                       \
    {                                                                                            \
        MIDI_MULTITOOL_LOG_HRESULT_EXCEPTION(ex, messageText);                                     \
    }                                                                                            \
    catch (...)                                                                                  \
    {                                                                                            \
        MIDI_MULTITOOL_LOG_GENERAL_EXCEPTION(messageText);                                         \
    }
