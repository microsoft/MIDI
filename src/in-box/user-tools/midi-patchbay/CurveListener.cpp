// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CurveListener.h"
#include "BackgroundWork.h"
#include "StringResources.h"

namespace midipatchbay
{
    namespace
    {
        constexpr uint32_t TypeMidi1 = 0x2;
        constexpr uint32_t TypeMidi2 = 0x4;

        constexpr uint32_t StatusPolyPressure = 0xA;
        constexpr uint32_t StatusControlChange = 0xB;
        constexpr uint32_t StatusNoteOn = 0x9;
        constexpr uint32_t StatusChannelPressure = 0xD;

        // The window sees at most this many messages in one hand-over, which is more than anyone
        // draws. The rest of a flood is dropped, not queued.
        constexpr size_t MaximumPending = 512;

        // The most one message holds, from its first bit to its last.
        constexpr uint32_t Midi1Maximum = 127;
        constexpr uint32_t Midi2VelocityMaximum = 0xFFFF;
        constexpr uint32_t Midi2ValueMaximum = 0xFFFFFFFFu;
    }

    _Use_decl_annotations_
    bool ReadCurveMessage(uint32_t const* words, uint8_t wordCount, CurveMessage& message) noexcept
    {
        message = CurveMessage{};

        if (words == nullptr || wordCount == 0)
        {
            return false;
        }

        auto const type = words[0] >> 28;
        auto const status = (words[0] >> 20) & 0x0F;
        auto const isMidi1 = type == TypeMidi1;

        if (!isMidi1 && !(type == TypeMidi2 && wordCount >= 2))
        {
            return false;
        }

        switch (status)
        {
        case StatusNoteOn:
            message.Kind = CurveReshape::Velocity;
            message.Number = static_cast<uint8_t>((words[0] >> 8) & 0x7F);

            if (isMidi1)
            {
                message.Raw = words[0] & 0x7F;
                message.Maximum = Midi1Maximum;

                // A MIDI 1.0 note on with no velocity is a note off.
                return message.Raw != 0;
            }

            message.Raw = words[1] >> 16;
            message.Maximum = Midi2VelocityMaximum;
            return true;

        case StatusControlChange:
            message.Kind = CurveReshape::ControlChange;
            message.Number = static_cast<uint8_t>((words[0] >> 8) & 0x7F);

            if (isMidi1)
            {
                message.Raw = words[0] & 0x7F;
                message.Maximum = Midi1Maximum;
            }
            else
            {
                message.Raw = words[1];
                message.Maximum = Midi2ValueMaximum;
            }

            return true;

        case StatusChannelPressure:
        case StatusPolyPressure:
            message.Kind = CurveReshape::Pressure;
            message.Number = 0;

            if (isMidi1)
            {
                message.Raw = status == StatusChannelPressure ? ((words[0] >> 8) & 0x7F) : (words[0] & 0x7F);
                message.Maximum = Midi1Maximum;
            }
            else
            {
                message.Raw = words[1];
                message.Maximum = Midi2ValueMaximum;
            }

            return true;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<CurveListener> CurveListener::Create(
        winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
        Handler handler)
    {
        std::shared_ptr<CurveListener> listener{ new CurveListener() };

        listener->m_queue = queue;
        listener->m_handler = std::move(handler);

        return listener;
    }

    CurveListener::~CurveListener()
    {
        Stop();
    }

    _Use_decl_annotations_
    winrt::fire_and_forget CurveListener::StartAsync(std::vector<std::wstring> sources, std::function<void(uint32_t)> done)
    {
        auto const self = shared_from_this();

        try
        {
            Stop();

            auto const generation = m_generation;
            auto const shared = m_shared;
            auto const queue = m_queue;

            midi2::MidiSession session{ nullptr };
            uint32_t listening{ 0 };

            // Opening a connection waits on the service, so it never happens on the window's thread.
            co_await RunOnBackgroundAsync([&session, &listening, sources, shared, queue, weak = std::weak_ptr<CurveListener>{ self }]()
                {
                    session = midi2::MidiSession::Create(resources::GetString(L"LearnSessionName"));

                    if (session == nullptr)
                    {
                        MIDIAPP_LOG_WARNING(L"The response curve couldn't create a MIDI session.");
                        return;
                    }

                    for (auto const& endpointDeviceId : sources)
                    {
                        // One source that can't be opened doesn't stop the others.
                        try
                        {
                            auto connection = session.CreateEndpointConnection(winrt::hstring{ endpointDeviceId });

                            if (connection == nullptr)
                            {
                                MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"The response curve couldn't create a connection.", endpointDeviceId.c_str());
                                continue;
                            }

                            connection.MessageReceived([shared, queue, weak](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
                                {
                                    // The service's thread must never see an exception.
                                    try
                                    {
                                        uint32_t words[4]{};
                                        auto const count = args.FillWords(words[0], words[1], words[2], words[3]);

                                        CurveMessage message{};

                                        if (count == 0 || count > 4 || !ReadCurveMessage(words, static_cast<uint8_t>(count), message))
                                        {
                                            return;
                                        }

                                        bool schedule{ false };

                                        {
                                            std::scoped_lock guard{ shared->Lock };

                                            if (shared->Closed)
                                            {
                                                return;
                                            }

                                            if (shared->Pending.size() < MaximumPending)
                                            {
                                                shared->Pending.push_back(message);
                                            }

                                            schedule = !shared->Scheduled;
                                            shared->Scheduled = true;
                                        }

                                        if (schedule && queue != nullptr)
                                        {
                                            queue.TryEnqueue([shared, weak]()
                                                {
                                                    std::vector<CurveMessage> batch{};

                                                    {
                                                        std::scoped_lock guard{ shared->Lock };

                                                        batch.swap(shared->Pending);
                                                        shared->Scheduled = false;

                                                        if (shared->Closed)
                                                        {
                                                            return;
                                                        }
                                                    }

                                                    if (auto const listener = weak.lock(); listener && listener->m_handler && !batch.empty())
                                                    {
                                                        listener->m_handler(batch);
                                                    }
                                                });
                                        }
                                    }
                                    catch (...)
                                    {
                                    }
                                });

                            if (!connection.Open())
                            {
                                MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"The response curve couldn't open a connection.", endpointDeviceId.c_str());
                                session.DisconnectEndpointConnection(connection.ConnectionId());
                                continue;
                            }

                            listening++;
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to listen to a source for the response curve.")
                    }
                });

            // Stopped, or the window went away, while the connections were opening. Or nothing could
            // be opened, so nothing would ever arrive.
            if (generation != m_generation || listening == 0)
            {
                if (session != nullptr)
                {
                    RunOnBackgroundAsync([session]()
                        {
                            try
                            {
                                session.Close();
                            }
                            catch (...)
                            {
                            }
                        });
                }

                if (generation == m_generation && done)
                {
                    done(0);
                }

                co_return;
            }

            m_session = session;

            if (done)
            {
                done(listening);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start listening for the response curve.")
    }

    void CurveListener::Stop() noexcept
    {
        try
        {
            m_generation++;

            {
                std::scoped_lock guard{ m_shared->Lock };

                m_shared->Closed = true;
                m_shared->Pending.clear();
            }

            // A fresh hand-over for the next start, so a late message from this one can't reach it.
            m_shared = std::make_shared<Shared>();

            auto session = m_session;
            m_session = nullptr;

            // Closing waits on the service, so it never happens on the window's thread.
            if (session != nullptr)
            {
                RunOnBackgroundAsync([session]()
                    {
                        try
                        {
                            session.Close();
                        }
                        catch (...)
                        {
                        }
                    });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop listening for the response curve.")
    }
}
