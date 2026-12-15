// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The connections a sequence records from. Each source endpoint is opened once and shared by
// every track that records from it.
//
// The service's receive callback only copies each message into a queue (InputQueue.h) and returns.
// Sequencer's input thread takes the messages off in the order they came and hands them to the
// handler, which must be quick and thread safe: echo is sent from there so it isn't held up. The
// handler must never call into the UI.

#include <sal.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "InputQueue.h"

namespace midisequencer
{
    class SourceMonitor : public std::enable_shared_from_this<SourceMonitor>
    {
    public:
        using Handler = std::function<void(std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t wordCount)>;

        explicit SourceMonitor(_In_ midi2::MidiSession const& session);
        ~SourceMonitor();

        void SetHandler(_In_ Handler handler);

        // The groups of each source the sequencer doesn't record from, one bit each, keyed by the
        // ids given to Prepare. Applied after the input script and before any listeners.
        void SetGroupsOff(_In_ std::map<std::wstring, uint16_t> groupsOff);
        bool GroupIsOff(_In_ std::wstring const& endpointId, _In_ uint32_t firstWord);

        // Opens what's in the list and isn't open, and closes what's open and isn't in it. Blocks
        // on the service: never call it on the UI thread.
        void Prepare(_In_ std::vector<std::wstring> const& endpointIds);

        // Closes every source and stops the input thread. Nothing opens after this.
        void CloseAll() noexcept;

    private:
        struct Receiver;

        struct Source
        {
            midi2::MidiEndpointConnection Connection{ nullptr };
            winrt::com_ptr<IMidiEndpointConnectionRaw> Raw;
            winrt::com_ptr<IMidiEndpointConnectionMessagesReceivedCallback> Callback;
            winrt::event_token Token{};
        };

        void Deliver(_In_ std::wstring const& endpointId, _In_ uint64_t timestamp, _In_reads_(count) uint32_t const* words, _In_ uint8_t count);
        void Disconnect(_Inout_ Source& source) noexcept;

        midi2::MidiSession m_session{ nullptr };

        std::mutex m_handlerLock{};
        std::shared_ptr<Handler const> m_handler{};
        std::map<std::wstring, uint16_t> m_groupsOff{};

        std::mutex m_lock{};
        std::map<std::wstring, Source> m_sources{};
        bool m_closed{ false };

        // Before the pump, which takes messages off it.
        std::shared_ptr<InputQueue> m_queue{ std::make_shared<InputQueue>() };
        InputPump m_pump{ m_queue };
    };
}
