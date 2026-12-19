// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The sequencer's own MIDI endpoint, for remote control (design section 16): a virtual device
// made with Windows MIDI Services. Other apps and devices send to it, and the sequencer sends what's
// playing back on it, so a surface such as a MIDI Glass layout can light up.

#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "UmpBatch.h"

namespace midisequencer
{
    class RemoteEndpoint
    {
    public:
        // Called on the service's thread. It must not block.
        using Handler = std::function<void(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount)>;

        explicit RemoteEndpoint(_In_ midi2::MidiSession const& session);
        ~RemoteEndpoint();

        RemoteEndpoint(RemoteEndpoint const&) = delete;
        RemoteEndpoint& operator=(RemoteEndpoint const&) = delete;

        // Makes the endpoint. The names show in other apps and in MIDI Settings. Blocks on the
        // service, so never on the UI thread. False when Windows MIDI Services can't make it.
        // connected is called, on the service's thread, when an app starts using the endpoint.
        bool Open(
            _In_ std::wstring const& name,
            _In_ std::wstring const& description,
            _In_ std::wstring const& blockName,
            _In_ Handler handler,
            _In_ std::function<void()> connected);

        void Close() noexcept;

        // False when the SDK on this PC can't say when an app starts using the endpoint.
        bool KnowsWhenAppsConnect() const noexcept;

        // Sends now. The words are one or more whole messages, and they go in as few calls to the
        // service as fit. Messages are dropped while the endpoint isn't open.
        void Send(_In_reads_(wordCount) uint32_t const* words, _In_ uint32_t wordCount) noexcept;

    private:
        // Sends through the SDK's COM extension. Receiving stays on WinRT, because the virtual
        // device is a message processing plugin, and the COM extension's receive callback can't be
        // used on a connection that has one.
        struct RawSink final : IUmpSink
        {
            winrt::com_ptr<IMidiEndpointConnectionRaw> Raw{};

            bool SendWords(_In_ uint64_t timestamp, _In_ uint32_t wordCount,
                _In_reads_(wordCount) uint32_t const* words) noexcept override;
        };

        void Deliver(_In_ midi2::MidiMessageReceivedEventArgs const& args) noexcept;

        midi2::MidiSession m_session{ nullptr };

        mutable std::mutex m_lock{};
        midi2virtual::MidiVirtualDevice m_device{ nullptr };
        midi2::MidiEndpointConnection m_connection{ nullptr };
        winrt::event_token m_token{};
        winrt::event_token m_inUseToken{};
        Handler m_handler{};
        std::function<void()> m_connected{};

        // This copy of the app's claim on its product instance id (ClaimRemoteEndpointSlot), held
        // while the endpoint is open and let go after the endpoint is gone.
        wil::unique_handle m_slot{};

        // Never held with m_lock. Held across each raw send, so Close can't disconnect mid-call.
        std::mutex m_sendLock{};
        RawSink m_sink{};
        std::unique_ptr<UmpBatcher> m_batch{};
    };
}
