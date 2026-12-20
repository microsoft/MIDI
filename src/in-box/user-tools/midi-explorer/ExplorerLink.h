// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// MIDI Explorer's one connection to the device it's pointed at. Both pages send through it, the
// Messages page's Replies and the MIDI-CI page's conversation hear everything that comes back on
// it, and it owns this app's MIDI-CI identifier (MUID) for as long as the device is chosen.
//
// Received messages are copied on the service's thread and handed to the UI thread in batches,
// so nothing here blocks the service and nothing on the UI touches the callback thread.

#include "MidiCiAppPresence.h"

namespace midiexplorer
{
    // The largest SysEx message this app accepts. The same number goes in the Discovery it sends,
    // in its reply to someone else's, and in every message it builds that states it.
    inline constexpr uint32_t ExplorerReceivableSysExSize{ 4096 };

    struct ReceivedUmp
    {
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };
        uint64_t Timestamp{ 0 };
    };

    class ExplorerLink
    {
    public:
        ExplorerLink() noexcept;
        ~ExplorerLink() noexcept { Close(); }

        ExplorerLink(ExplorerLink const&) = delete;
        ExplorerLink& operator=(ExplorerLink const&) = delete;

        // Called on the UI thread whenever received messages are waiting in TakeReceived.
        using ReceivedHandler = std::function<void()>;

        // Called on the UI thread when Windows gave this app a new MUID on its own, with the old
        // one. Not called for RenewMuid, which the caller already knows about.
        using MuidReplacedHandler = std::function<void(uint32_t oldMuid)>;
        void OnMuidReplaced(_In_ MuidReplacedHandler handler) noexcept;

        // Opens the device, or keeps the open one when it's the same device. False when it can't be
        // opened; the reason is in the trace.
        bool Open(
            _In_ midi2::MidiSession const& session,
            _In_ winrt::hstring const& endpointDeviceId,
            _In_ uint8_t groupIndex,
            _In_ winrt::Microsoft::UI::Dispatching::DispatcherQueue const& dispatcher,
            _In_ ReceivedHandler received) noexcept;

        // Withdraws the MUID and closes the connection. Safe when nothing is open.
        void Close() noexcept;

        // Which group MIDI-CI uses; the MUID stays the same.
        void Group(_In_ uint8_t groupIndex) noexcept;

        bool IsOpen() const noexcept;
        winrt::hstring const& EndpointDeviceId() const noexcept { return m_endpointDeviceId; }

        // This app's MIDI-CI identifier on the open device, or 0 when nothing is open.
        uint32_t Muid() const noexcept;

        // Withdraws the MUID, which tells every device it has gone, and takes a new one. False
        // when nothing is open.
        bool RenewMuid() noexcept;

        // Sends UMP words exactly as given, packets back to back.
        bool SendWords(_In_ std::span<uint32_t const> words) noexcept;

        // Everything received since the last call, oldest first. UI thread.
        std::vector<ReceivedUmp> TakeReceived() noexcept;

    private:
        // What the receive callback touches. Revoking the event doesn't wait for a callback that is
        // already running, so the callback holds this rather than the link.
        struct Inbox
        {
            std::mutex Lock{};
            std::vector<ReceivedUmp> Queue{};
            std::atomic<bool> DrainQueued{ false };
            winrt::Microsoft::UI::Dispatching::DispatcherQueue Dispatcher{ nullptr };
            ReceivedHandler Received{};

            // read and cleared on the UI thread only
            MuidReplacedHandler MuidReplaced{};

            static void Add(_In_ std::shared_ptr<Inbox> const& inbox, _In_ midi2::MidiMessageReceivedEventArgs const& args) noexcept;
        };

        midi2::MidiSession m_session{ nullptr };
        midi2::MidiEndpointConnection m_connection{ nullptr };
        winrt::event_token m_receivedToken{};
        winrt::hstring m_endpointDeviceId{};
        std::shared_ptr<Inbox> m_inbox{};
        uint8_t m_group{ 0 };
        MuidReplacedHandler m_muidReplaced{};

        midiapp::MidiCiPresence m_presence{ MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_EXPLORER };

        // a device that floods the group can't use up the memory; the newest are dropped
        static constexpr size_t MaximumQueued{ 65536 };
    };
}
