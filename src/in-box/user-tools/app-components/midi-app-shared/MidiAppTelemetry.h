// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The trace macros every tool uses. Each tool writes to its own provider, so its Telemetry.h
// declares the provider class and defines these two before including this file:
//
//   MIDIAPP_TELEMETRY_PROVIDER      the provider class, e.g. MidiClockTelemetryProvider
//   MIDIAPP_TELEMETRY_EVENT_PREFIX  a string literal that starts each event name, e.g. "MidiClock"
//
// Event names have to be string literals, which is why the prefix is a macro and not a value.
// Shared code compiled with a tool's pch.h can use these macros too, and its events go to that
// tool's provider.

#ifndef MIDIAPP_TELEMETRY_PROVIDER
#error Define MIDIAPP_TELEMETRY_PROVIDER before including MidiAppTelemetry.h
#endif

#ifndef MIDIAPP_TELEMETRY_EVENT_PREFIX
#error Define MIDIAPP_TELEMETRY_EVENT_PREFIX before including MidiAppTelemetry.h
#endif

#define MIDIAPP_TRACE_EVENT_ERROR                   MIDIAPP_TELEMETRY_EVENT_PREFIX ".Error"
#define MIDIAPP_TRACE_EVENT_WARNING                 MIDIAPP_TELEMETRY_EVENT_PREFIX ".Warning"
#define MIDIAPP_TRACE_EVENT_INFO                    MIDIAPP_TELEMETRY_EVENT_PREFIX ".Info"

#define MIDIAPP_TRACE_LOCATION_FIELD                "location"
#define MIDIAPP_TRACE_MESSAGE_FIELD                 "message"
#define MIDIAPP_TRACE_HRESULT_FIELD                 "hresult"
#define MIDIAPP_TRACE_ERROR_FIELD                   "error"
#define MIDIAPP_TRACE_ENDPOINT_DEVICE_ID_FIELD      "endpoint id"
#define MIDIAPP_TRACE_DETAIL_FIELD                  "detail"

#define MIDIAPP_LOG_INFO(messageText)                                                               \
    TraceLoggingWrite(                                                                              \
        MIDIAPP_TELEMETRY_PROVIDER::Provider(),                                                     \
        MIDIAPP_TRACE_EVENT_INFO,                                                                   \
        TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),                             \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                     \
        TraceLoggingWideString((messageText), MIDIAPP_TRACE_MESSAGE_FIELD)                          \
    )

#define MIDIAPP_LOG_INFO_WITH_ENDPOINT(messageText, endpointId)                                     \
    TraceLoggingWrite(                                                                              \
        MIDIAPP_TELEMETRY_PROVIDER::Provider(),                                                     \
        MIDIAPP_TRACE_EVENT_INFO,                                                                   \
        TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),                             \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                     \
        TraceLoggingWideString((messageText), MIDIAPP_TRACE_MESSAGE_FIELD),                         \
        TraceLoggingWideString((endpointId), MIDIAPP_TRACE_ENDPOINT_DEVICE_ID_FIELD)                \
    )

#define MIDIAPP_LOG_INFO_WITH_DETAIL(messageText, detailText)                                       \
    TraceLoggingWrite(                                                                              \
        MIDIAPP_TELEMETRY_PROVIDER::Provider(),                                                     \
        MIDIAPP_TRACE_EVENT_INFO,                                                                   \
        TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),                             \
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),                                                     \
        TraceLoggingWideString((messageText), MIDIAPP_TRACE_MESSAGE_FIELD),                         \
        TraceLoggingWideString((detailText), MIDIAPP_TRACE_DETAIL_FIELD)                            \
    )

#define MIDIAPP_LOG_WARNING(messageText)                                                            \
    TraceLoggingWrite(                                                                              \
        MIDIAPP_TELEMETRY_PROVIDER::Provider(),                                                     \
        MIDIAPP_TRACE_EVENT_WARNING,                                                                \
        TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),                             \
        TraceLoggingLevel(WINEVENT_LEVEL_WARNING),                                                  \
        TraceLoggingWideString((messageText), MIDIAPP_TRACE_MESSAGE_FIELD)                          \
    )

#define MIDIAPP_LOG_HRESULT_EXCEPTION(ex, messageText)                                              \
    do                                                                                              \
    {                                                                                               \
        LOG_IF_FAILED(static_cast<HRESULT>((ex).code()));                                           \
        TraceLoggingWrite(                                                                          \
            MIDIAPP_TELEMETRY_PROVIDER::Provider(),                                                 \
            MIDIAPP_TRACE_EVENT_ERROR,                                                              \
            TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),                         \
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),                                                \
            TraceLoggingWideString((messageText), MIDIAPP_TRACE_MESSAGE_FIELD),                     \
            TraceLoggingHResult(static_cast<HRESULT>((ex).code()), MIDIAPP_TRACE_HRESULT_FIELD),    \
            TraceLoggingWideString((ex).message().c_str(), MIDIAPP_TRACE_ERROR_FIELD));             \
    } while (0)

#define MIDIAPP_LOG_GENERAL_EXCEPTION(messageText)                                                  \
    do                                                                                              \
    {                                                                                               \
        LOG_IF_FAILED(E_FAIL);                                                                      \
        TraceLoggingWrite(                                                                          \
            MIDIAPP_TELEMETRY_PROVIDER::Provider(),                                                 \
            MIDIAPP_TRACE_EVENT_ERROR,                                                              \
            TraceLoggingString(__FUNCTION__, MIDIAPP_TRACE_LOCATION_FIELD),                         \
            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),                                                \
            TraceLoggingWideString((messageText), MIDIAPP_TRACE_MESSAGE_FIELD));                    \
    } while (0)

// Every entry point reachable from XAML, a timer, a device watcher or a service callback thread
// is wrapped in this, so an escaping exception can never end the process.
#define MIDIAPP_CATCH_AND_LOG(messageText)                                                          \
    catch (winrt::hresult_error const& ex)                                                          \
    {                                                                                               \
        MIDIAPP_LOG_HRESULT_EXCEPTION(ex, messageText);                                             \
    }                                                                                               \
    catch (...)                                                                                     \
    {                                                                                               \
        MIDIAPP_LOG_GENERAL_EXCEPTION(messageText);                                                 \
    }
