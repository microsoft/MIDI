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

        // Sends each set of words that many milliseconds after start, a MIDI clock timestamp, by
        // timestamp, so notes end without a timer here. With no start, the first set goes at once
        // and the rest are timed from now. The service calls run on the thread pool, one request
        // after another in the order they were made. Completes on the calling thread with an empty
        // string on success, or the resource key of what went wrong. Call it on the UI thread.
        winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> SendScheduleAsync(
            _In_ std::wstring endpointId,
            _In_ std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule,
            _In_ uint64_t start = 0);

        // Closes the connection and stops watching, before the window goes.
        void Close() noexcept;

        // ---- listening ----

        // Listens to this endpoint, or stops when it's empty. Notes and MIDI Clock come to every
        // input listener on the UI thread, with when they arrived in seconds. The connection
        // opens on the thread pool.
        void ListenTo(_In_ std::wstring const& endpointId) noexcept;
        std::wstring const& ListeningTo() const noexcept { return m_inputEndpointId; }

        using InputHandler = std::function<void(::midicalc::InputMessage const& message, double seconds)>;
        std::shared_ptr<InputHandler> ListenForInput(_In_ InputHandler const& handler);

    private:
        // The session and connections. Only the service work queued by QueueServiceWork touches
        // them, one item at a time, on the thread pool. Held by a shared_ptr so queued work
        // never depends on this object still being alive.
        struct ServiceState
        {
            std::wstring SessionName{};

            midi2::MidiSession Session{ nullptr };
            midi2::MidiEndpointConnection Connection{ nullptr };
            std::wstring ConnectionEndpointId{};

            midi2::MidiEndpointConnection Input{ nullptr };
            winrt::event_token InputToken{};
        };

        void RefreshEndpoints() noexcept;
        void Notify() noexcept;
        void StartWatching() noexcept;

        // Runs the work on the thread pool after everything queued before it, and completes on
        // the calling thread. Call it on the UI thread.
        winrt::Windows::Foundation::IAsyncAction QueueServiceWork(_In_ std::function<void(ServiceState&)> work);

        winrt::fire_and_forget ListenToAsync(_In_ std::wstring endpointId, _In_ uint64_t generation);

        // Service work. Each runs inside QueueServiceWork, never on the UI thread.
        static bool EnsureSession(_Inout_ ServiceState& service) noexcept;
        static void StopListening(_Inout_ ServiceState& service) noexcept;
        static void CloseService(_Inout_ ServiceState& service) noexcept;
        static std::wstring SendNow(
            _Inout_ ServiceState& service,
            _In_ std::wstring const& endpointId,
            _In_ std::vector<std::pair<uint32_t, std::vector<uint32_t>>> const& schedule,
            _In_ uint64_t start) noexcept;

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_queue{ nullptr };
        State m_state{ State::NotStarted };
        std::vector<Endpoint> m_endpoints{};
        std::vector<std::weak_ptr<std::function<void()>>> m_listeners{};

        midi2enum::MidiEndpointDeviceWatcher m_watcher{ nullptr };
        winrt::event_token m_added{};
        winrt::event_token m_removed{};
        winrt::event_token m_updated{};

        std::shared_ptr<ServiceState> m_service{ std::make_shared<ServiceState>() };

        // Set when the work queued last has finished. The next work waits on it, so everything
        // runs in order. Only the caller awaits what QueueServiceWork returns: an IAsyncAction
        // takes one Completed handler, and a second await fails with "A delegate was assigned
        // when not allowed", so the work behind it never runs.
        std::shared_ptr<wil::unique_event> m_serviceWorkDone{};

        // UI thread only. The id is set once the connection has opened.
        std::wstring m_inputEndpointId{};
        bool m_inputOpen{ false };
        uint64_t m_listenGeneration{ 0 };

        std::vector<std::weak_ptr<InputHandler>> m_inputHandlers{};

        void Deliver(_In_ ::midicalc::InputMessage const& message, _In_ double seconds) noexcept;
    };
}
