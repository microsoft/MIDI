// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiOutput.h"
#include "MidiEndpointHelpers.h"
#include "MidiServiceAvailability.h"
#include "StringResources.h"

namespace res = ::midimultitool::resources;

namespace midimultitool
{
    namespace
    {
        // The service can take a moment to start, so this runs off the UI thread.
        winrt::fire_and_forget CheckServiceAsync(
            std::weak_ptr<MidiOutput> weak,
            winrt::Microsoft::UI::Dispatching::DispatcherQueue queue,
            std::function<void(MidiOutput&, midiapp::MidiServiceAvailability)> done)
        {
            try
            {
                co_await winrt::resume_background();

                auto const availability = midiapp::CheckMidiServiceAvailability();

                queue.TryEnqueue([weak, availability, done]()
                    {
                        try
                        {
                            if (auto output = weak.lock())
                            {
                                done(*output, availability);
                            }
                        }
                        CATCH_LOG()
                    });
            }
            CATCH_LOG()
        }
    }

    _Use_decl_annotations_
    MidiOutput::MidiOutput(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue) :
        m_queue(queue)
    {
    }

    MidiOutput::~MidiOutput()
    {
        Close();
    }

    void MidiOutput::Start() noexcept
    {
        try
        {
            if (m_state != State::NotStarted)
            {
                return;
            }

            m_state = State::Starting;
            Notify();

            CheckServiceAsync(weak_from_this(), m_queue,
                [](MidiOutput& output, midiapp::MidiServiceAvailability availability)
                {
                    switch (availability)
                    {
                    case midiapp::MidiServiceAvailability::Available:
                        output.StartWatching();
                        break;
                    case midiapp::MidiServiceAvailability::LegacyApiMode:
                        output.m_state = State::LegacyApiMode;
                        output.Notify();
                        break;
                    default:
                        output.m_state = State::ServiceUnavailable;
                        output.Notify();
                        break;
                    }
                });
        }
        CATCH_LOG()
    }

    void MidiOutput::StartWatching() noexcept
    {
        try
        {
            m_watcher = midi2enum::MidiEndpointDeviceWatcher::Create(
                midi2enum::MidiEndpointDeviceInformationFilters::AllStandardEndpoints);

            if (m_watcher == nullptr)
            {
                m_state = State::ServiceUnavailable;
                Notify();
                return;
            }

            // the watcher calls from its own thread; the list is only touched on the UI thread
            auto const refresh = [weak = weak_from_this(), queue = m_queue]()
                {
                    queue.TryEnqueue([weak]()
                        {
                            if (auto output = weak.lock())
                            {
                                output->RefreshEndpoints();
                            }
                        });
                };

            m_added = m_watcher.Added([refresh](auto&&, auto&&) { refresh(); });
            m_removed = m_watcher.Removed([refresh](auto&&, auto&&) { refresh(); });
            m_updated = m_watcher.Updated([refresh](auto&&, auto&&) { refresh(); });
            m_watcher.Start();

            m_state = State::Ready;
            RefreshEndpoints();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            m_state = State::ServiceUnavailable;
            Notify();
        }
    }

    void MidiOutput::RefreshEndpoints() noexcept
    {
        try
        {
            if (m_watcher == nullptr)
            {
                return;
            }

            m_endpoints.clear();

            for (auto const& device : midiapp::SortedEndpoints(m_watcher))
            {
                m_endpoints.push_back({ device.EndpointDeviceId(), device.Name() });
            }

            Notify();
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    std::shared_ptr<std::function<void()>> MidiOutput::Listen(std::function<void()> const& changed)
    {
        auto token = std::make_shared<std::function<void()>>(changed);
        m_listeners.push_back(token);
        return token;
    }

    void MidiOutput::Notify() noexcept
    {
        try
        {
            m_listeners.erase(std::remove_if(m_listeners.begin(), m_listeners.end(),
                [](auto const& listener) { return listener.expired(); }), m_listeners.end());

            // a copy, so a listener that adds or drops one doesn't disturb the loop
            auto const listeners = m_listeners;

            for (auto const& weak : listeners)
            {
                if (auto listener = weak.lock(); listener && *listener)
                {
                    (*listener)();
                }
            }
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    std::optional<std::wstring> MidiOutput::Send(
        std::wstring const& endpointId,
        std::vector<uint32_t> const& now,
        std::vector<uint32_t> const& later,
        uint32_t holdMilliseconds) noexcept
    {
        try
        {
            return SendSchedule(endpointId, { { 0u, now }, { holdMilliseconds, later } });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return L"PlayErrorSendFailed";
        }
    }

    _Use_decl_annotations_
    std::optional<std::wstring> MidiOutput::SendSchedule(
        std::wstring const& endpointId,
        std::vector<std::pair<uint32_t, std::vector<uint32_t>>> const& schedule) noexcept
    {
        try
        {
            if (endpointId.empty())
            {
                return L"PlayErrorNoDevice";
            }

            if (m_connection != nullptr && !midiapp::EndpointIdsMatch(winrt::hstring{ m_connectionEndpointId }, winrt::hstring{ endpointId }))
            {
                m_session.DisconnectEndpointConnection(m_connection.ConnectionId());
                m_connection = nullptr;
                m_connectionEndpointId.clear();
            }

            if (!EnsureSession())
            {
                return L"PlayErrorNoSession";
            }

            if (m_connection == nullptr)
            {
                auto connection = m_session.CreateEndpointConnection(endpointId);

                if (connection == nullptr || !connection.Open())
                {
                    if (connection != nullptr)
                    {
                        m_session.DisconnectEndpointConnection(connection.ConnectionId());
                    }

                    return L"PlayErrorOpenFailed";
                }

                m_connection = connection;
                m_connectionEndpointId = endpointId;
            }

            // one start time for the whole schedule, so the gaps between are exact
            auto const start = midi2::MidiClock::Now();

            for (auto const& [at, words] : schedule)
            {
                if (words.empty())
                {
                    continue;
                }

                auto const when = at == 0
                    ? midi2::MidiClock::TimestampConstantSendImmediately()
                    : midi2::MidiClock::OffsetTimestampByMilliseconds(start, at);

                auto const result = m_connection.SendMultipleMessagesWordList(when, words);

                if (!midi2::MidiEndpointConnection::SendMessageSucceeded(result))
                {
                    return L"PlayErrorSendFailed";
                }
            }

            return std::nullopt;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return L"PlayErrorSendFailed";
        }
    }

    bool MidiOutput::EnsureSession() noexcept
    {
        try
        {
            if (m_session == nullptr)
            {
                m_session = midi2::MidiSession::Create(res::GetString(L"AppTitle"));
            }

            return m_session != nullptr;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiOutput::ListenTo(std::wstring const& endpointId) noexcept
    {
        try
        {
            if (midiapp::EndpointIdsMatch(winrt::hstring{ endpointId }, winrt::hstring{ m_inputEndpointId }) && (m_input != nullptr || endpointId.empty()))
            {
                return;
            }

            StopListening();

            if (endpointId.empty() || !EnsureSession())
            {
                return;
            }

            auto connection = m_session.CreateEndpointConnection(endpointId);

            if (connection == nullptr)
            {
                return;
            }

            auto const frequency = static_cast<double>(midi2::MidiClock::TimestampFrequency());

            // the service calls from its own thread: read the word there, and hand it to the UI
            // thread without waiting
            m_inputToken = connection.MessageReceived(
                [weak = weak_from_this(), queue = m_queue, frequency](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
                {
                    try
                    {
                        auto const message = ::midicalc::ReadInputMessage(args.PeekFirstWord());

                        if (!message)
                        {
                            return;
                        }

                        auto const seconds = frequency > 0.0 ? static_cast<double>(args.Timestamp()) / frequency : 0.0;

                        queue.TryEnqueue([weak, value = *message, seconds]()
                            {
                                if (auto output = weak.lock())
                                {
                                    output->Deliver(value, seconds);
                                }
                            });
                    }
                    CATCH_LOG()
                });

            if (!connection.Open())
            {
                connection.MessageReceived(m_inputToken);
                m_session.DisconnectEndpointConnection(connection.ConnectionId());
                return;
            }

            m_input = connection;
            m_inputEndpointId = endpointId;
        }
        CATCH_LOG()
    }

    void MidiOutput::StopListening() noexcept
    {
        try
        {
            if (m_input != nullptr)
            {
                m_input.MessageReceived(m_inputToken);

                if (m_session != nullptr)
                {
                    m_session.DisconnectEndpointConnection(m_input.ConnectionId());
                }

                m_input = nullptr;
            }

            m_inputEndpointId.clear();
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    std::shared_ptr<MidiOutput::InputHandler> MidiOutput::ListenForInput(InputHandler const& handler)
    {
        auto token = std::make_shared<InputHandler>(handler);
        m_inputHandlers.push_back(token);
        return token;
    }

    _Use_decl_annotations_
    void MidiOutput::Deliver(::midicalc::InputMessage const& message, double seconds) noexcept
    {
        try
        {
            m_inputHandlers.erase(std::remove_if(m_inputHandlers.begin(), m_inputHandlers.end(),
                [](auto const& handler) { return handler.expired(); }), m_inputHandlers.end());

            auto const handlers = m_inputHandlers;

            for (auto const& weak : handlers)
            {
                if (auto handler = weak.lock(); handler && *handler)
                {
                    (*handler)(message, seconds);
                }
            }
        }
        CATCH_LOG()
    }

    void MidiOutput::Close() noexcept
    {
        try
        {
            StopListening();

            if (m_watcher != nullptr)
            {
                m_watcher.Added(m_added);
                m_watcher.Removed(m_removed);
                m_watcher.Updated(m_updated);
                m_watcher.Stop();
                m_watcher = nullptr;
            }

            if (m_session != nullptr)
            {
                if (m_connection != nullptr)
                {
                    m_session.DisconnectEndpointConnection(m_connection.ConnectionId());
                    m_connection = nullptr;
                }

                m_session.Close();
                m_session = nullptr;
            }
        }
        CATCH_LOG()
    }
}
