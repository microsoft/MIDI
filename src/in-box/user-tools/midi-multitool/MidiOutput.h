// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Where Play sends: the list of MIDI endpoints, and one open connection to the endpoint the
// customer chose. Also what the Multitool listens to, for notes and MIDI Clock. Nothing here
// touches the MIDI service until the customer opens a device list, presses Play or chooses a
// device to listen to, so a Multitool used only for arithmetic never starts it.

#include "CalcMessages.h"

namespace midimultitool
{
    class MidiOutput : public std::enable_shared_from_this<MidiOutput>
    {
    public:
        struct Endpoint
        {
            winrt::hstring Id{};
            winrt::hstring Name{};
        };

        enum class State
        {
            NotStarted,
            Starting,
            Ready,
            ServiceUnavailable,
            LegacyApiMode,
        };

        explicit MidiOutput(_In_ winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue);
        ~MidiOutput();

        MidiOutput(MidiOutput const&) = delete;
        MidiOutput& operator=(MidiOutput const&) = delete;

        // Checks the service on a background thread, then watches the endpoints. Calling it again
        // does nothing. Every listener hears when the state or the list changes, on the UI thread.
        void Start() noexcept;

        State CurrentState() const noexcept { return m_state; }
        std::vector<Endpoint> const& Endpoints() const noexcept { return m_endpoints; }

        // Listeners are kept until the returned token is dropped.
        std::shared_ptr<std::function<void()>> Listen(_In_ std::function<void()> const& changed);

        // Sends now right away, and later holdMilliseconds after, by timestamp, so notes end
        // without a timer here. Nothing on success; otherwise the resource key of what went wrong.
        std::optional<std::wstring> Send(
            _In_ std::wstring const& endpointId,
            _In_ std::vector<uint32_t> const& now,
            _In_ std::vector<uint32_t> const& later,
            _In_ uint32_t holdMilliseconds) noexcept;

        // Sends each set of words that many milliseconds from now, by timestamp.
        std::optional<std::wstring> SendSchedule(
            _In_ std::wstring const& endpointId,
            _In_ std::vector<std::pair<uint32_t, std::vector<uint32_t>>> const& schedule) noexcept;

        // Closes the connection and stops watching, before the window goes.
        void Close() noexcept;

        // ---- listening ----

        // Listens to this endpoint, or stops when it's empty. Notes and MIDI Clock come to every
        // input listener on the UI thread, with when they arrived in seconds.
        void ListenTo(_In_ std::wstring const& endpointId) noexcept;
        std::wstring const& ListeningTo() const noexcept { return m_inputEndpointId; }

        using InputHandler = std::function<void(::midicalc::InputMessage const& message, double seconds)>;
        std::shared_ptr<InputHandler> ListenForInput(_In_ InputHandler const& handler);

    private:
        void RefreshEndpoints() noexcept;
        void Notify() noexcept;
        void StartWatching() noexcept;

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_queue{ nullptr };
        State m_state{ State::NotStarted };
        std::vector<Endpoint> m_endpoints{};
        std::vector<std::weak_ptr<std::function<void()>>> m_listeners{};

        midi2enum::MidiEndpointDeviceWatcher m_watcher{ nullptr };
        winrt::event_token m_added{};
        winrt::event_token m_removed{};
        winrt::event_token m_updated{};

        midi2::MidiSession m_session{ nullptr };
        midi2::MidiEndpointConnection m_connection{ nullptr };
        std::wstring m_connectionEndpointId{};

        midi2::MidiEndpointConnection m_input{ nullptr };
        winrt::event_token m_inputToken{};
        std::wstring m_inputEndpointId{};
        std::vector<std::weak_ptr<InputHandler>> m_inputHandlers{};

        bool EnsureSession() noexcept;
        void StopListening() noexcept;
        void Deliver(_In_ ::midicalc::InputMessage const& message, _In_ double seconds) noexcept;
    };
}
