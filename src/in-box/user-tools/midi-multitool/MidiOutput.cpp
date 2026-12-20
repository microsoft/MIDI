// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiOutput.h"
#include "MidiAppBackgroundWork.h"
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
        // read here, on the UI thread, for the session the thread pool opens later
        m_service->SessionName = res::GetString(L"AppTitle");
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
    winrt::Windows::Foundation::IAsyncAction MidiOutput::QueueServiceWork(std::function<void(ServiceState&)> work)
    {
        auto const previous = m_serviceWorkDone;
        auto const done = std::make_shared<wil::unique_event>(wil::EventOptions::ManualReset);
        m_serviceWorkDone = done;

        return [](
            std::shared_ptr<wil::unique_event> previous,
            std::shared_ptr<wil::unique_event> done,
            std::shared_ptr<ServiceState> service,
            std::function<void(ServiceState&)> work) -> winrt::Windows::Foundation::IAsyncAction
            {
                // However this ends, the work after it goes ahead.
                auto const finished = wil::scope_exit([&done]() noexcept { done->SetEvent(); });

                if (previous != nullptr)
                {
                    co_await winrt::resume_on_signal(previous->get());
                }

                // never fails: RunOnBackgroundAsync logs what its work throws
                co_await midiapp::RunOnBackgroundAsync([&service, &work]()
                    {
                        work(*service);
                    });
            }(previous, done, m_service, std::move(work));
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> MidiOutput::SendScheduleAsync(
        std::wstring endpointId,
        std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule,
        uint64_t start)
    {
        if (endpointId.empty())
        {
            co_return winrt::hstring{ L"PlayErrorNoDevice" };
        }

        auto const problem = std::make_shared<std::wstring>(L"PlayErrorSendFailed");

        co_await QueueServiceWork([endpointId, schedule = std::move(schedule), start, problem](ServiceState& service)
            {
                *problem = SendNow(service, endpointId, schedule, start);
            });

        co_return winrt::hstring{ *problem };
    }

    _Use_decl_annotations_
    std::wstring MidiOutput::SendNow(
        ServiceState& service,
        std::wstring const& endpointId,
        std::vector<std::pair<uint32_t, std::vector<uint32_t>>> const& schedule,
        uint64_t start) noexcept
    {
        try
        {
            if (service.Connection != nullptr && !midiapp::EndpointIdsMatch(winrt::hstring{ service.ConnectionEndpointId }, winrt::hstring{ endpointId }))
            {
                service.Session.DisconnectEndpointConnection(service.Connection.ConnectionId());
                service.Connection = nullptr;
                service.ConnectionEndpointId.clear();
            }

            if (!EnsureSession(service))
            {
                return L"PlayErrorNoSession";
            }

            if (service.Connection == nullptr)
            {
                auto connection = service.Session.CreateEndpointConnection(endpointId);

                if (connection == nullptr || !connection.Open())
                {
                    if (connection != nullptr)
                    {
                        service.Session.DisconnectEndpointConnection(connection.ConnectionId());
                    }

                    return L"PlayErrorOpenFailed";
                }

                service.Connection = connection;
                service.ConnectionEndpointId = endpointId;
            }

            // one start time for the whole schedule, so the gaps between are exact; a start that
            // has already passed sends at once
            auto const from = start != 0 ? start : midi2::MidiClock::Now();

            for (auto const& [at, words] : schedule)
            {
                if (words.empty())
                {
                    continue;
                }

                auto const when = start == 0 && at == 0
                    ? midi2::MidiClock::TimestampConstantSendImmediately()
                    : midi2::MidiClock::OffsetTimestampByMilliseconds(from, at);

                auto const result = service.Connection.SendMultipleMessagesWordList(when, words);

                if (!midi2::MidiEndpointConnection::SendMessageSucceeded(result))
                {
                    return L"PlayErrorSendFailed";
                }
            }

            return {};
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return L"PlayErrorSendFailed";
        }
    }

    _Use_decl_annotations_
    bool MidiOutput::EnsureSession(ServiceState& service) noexcept
    {
        try
        {
            if (service.Session == nullptr)
            {
                service.Session = midi2::MidiSession::Create(service.SessionName);
            }

            return service.Session != nullptr;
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
            if (midiapp::EndpointIdsMatch(winrt::hstring{ endpointId }, winrt::hstring{ m_inputEndpointId }) && (m_inputOpen || endpointId.empty()))
            {
                return;
            }

            // a later choice replaces one still opening
            m_inputEndpointId.clear();
            m_inputOpen = false;

            ListenToAsync(endpointId, ++m_listenGeneration);
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiOutput::ListenToAsync(std::wstring endpointId, uint64_t generation)
    {
        try
        {
            auto const weak = weak_from_this();
            auto const queue = m_queue;
            auto const opened = std::make_shared<bool>(false);

            co_await QueueServiceWork([endpointId, weak, queue, opened](ServiceState& service)
                {
                    StopListening(service);

                    if (endpointId.empty() || !EnsureSession(service))
                    {
                        return;
                    }

                    auto connection = service.Session.CreateEndpointConnection(endpointId);

                    if (connection == nullptr)
                    {
                        return;
                    }

                    auto const frequency = static_cast<double>(midi2::MidiClock::TimestampFrequency());

                    // the service calls from its own thread: read the word there, and hand it to the UI
                    // thread without waiting
                    auto const token = connection.MessageReceived(
                        [weak, queue, frequency](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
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
                        connection.MessageReceived(token);
                        service.Session.DisconnectEndpointConnection(connection.ConnectionId());
                        return;
                    }

                    service.Input = connection;
                    service.InputToken = token;
                    *opened = true;
                });

            auto const output = weak.lock();

            if (output == nullptr || output->m_listenGeneration != generation)
            {
                // closed, or a later ListenTo is already queued and stops this connection first
                co_return;
            }

            if (*opened)
            {
                output->m_inputEndpointId = endpointId;
                output->m_inputOpen = true;
            }
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void MidiOutput::StopListening(ServiceState& service) noexcept
    {
        try
        {
            if (service.Input != nullptr)
            {
                service.Input.MessageReceived(service.InputToken);
                service.InputToken = {};

                if (service.Session != nullptr)
                {
                    service.Session.DisconnectEndpointConnection(service.Input.ConnectionId());
                }

                service.Input = nullptr;
            }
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

    _Use_decl_annotations_
    void MidiOutput::CloseService(ServiceState& service) noexcept
    {
        StopListening(service);

        try
        {
            if (service.Session != nullptr)
            {
                if (service.Connection != nullptr)
                {
                    service.Session.DisconnectEndpointConnection(service.Connection.ConnectionId());
                    service.Connection = nullptr;
                }

                service.Session.Close();
                service.Session = nullptr;
            }
        }
        CATCH_LOG()
    }

    void MidiOutput::Close() noexcept
    {
        try
        {
            ++m_listenGeneration;
            m_inputEndpointId.clear();
            m_inputOpen = false;

            if (m_watcher != nullptr)
            {
                m_watcher.Added(m_added);
                m_watcher.Removed(m_removed);
                m_watcher.Updated(m_updated);
                m_watcher.Stop();
                m_watcher = nullptr;
            }

            // after anything still queued, and off the UI thread like the rest
            QueueServiceWork([](ServiceState& service)
                {
                    CloseService(service);
                });
        }
        CATCH_LOG()
    }
}