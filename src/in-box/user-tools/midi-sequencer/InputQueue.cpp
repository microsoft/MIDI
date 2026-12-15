// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "InputQueue.h"

namespace midisequencer
{
    namespace
    {
        void RunPump(_In_ InputQueue& queue, _In_ InputQueue::Sink const& sink) noexcept
        {
            InputMessage message{};

            for (;;)
            {
                auto const seen = queue.Signal();

                while (!queue.StopRequested() && queue.TryPop(message))
                {
                    try
                    {
                        sink(*message.EndpointId, message.Timestamp, message.Words.data(), message.WordCount);
                    }
                    catch (...)
                    {
                        // One bad message mustn't stop the input.
                    }

                    message.EndpointId.reset();
                }

                if (queue.StopRequested())
                {
                    return;
                }

                queue.WaitForSignal(seen);
            }
        }
    }

    _Use_decl_annotations_
    InputQueue::InputQueue(size_t capacity, std::chrono::milliseconds fullWait) :
        m_ring(capacity),
        m_fullWait(fullWait)
    {
    }

    _Use_decl_annotations_
    bool InputQueue::Push(std::shared_ptr<std::wstring const> const& endpointId, uint64_t timestamp,
        uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (endpointId == nullptr || words == nullptr || wordCount == 0 || wordCount > 4)
        {
            m_dropped.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        InputMessage message{};
        message.EndpointId = endpointId;
        message.Timestamp = timestamp;
        message.WordCount = wordCount;

        for (uint8_t i = 0; i < wordCount; ++i)
        {
            message.Words[i] = words[i];
        }

        if (m_ring.TryPush(message))
        {
            m_stalled.store(false, std::memory_order_relaxed);
            Wake();
            return true;
        }

        // Full. Give the pump a moment, unless it's already had one and hasn't caught up.
        if (!m_stalled.load(std::memory_order_relaxed))
        {
            auto const until = std::chrono::steady_clock::now() + m_fullWait;

            while (!StopRequested() && std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });

                if (m_ring.TryPush(message))
                {
                    Wake();
                    return true;
                }
            }

            m_stalled.store(true, std::memory_order_relaxed);
        }

        m_dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    _Use_decl_annotations_
    bool InputQueue::TryPop(InputMessage& message) noexcept
    {
        return m_ring.TryPop(message);
    }

    void InputQueue::RequestStop() noexcept
    {
        m_stop.store(true, std::memory_order_release);
        m_signal.fetch_add(1, std::memory_order_release);
        m_signal.notify_all();
    }

    void InputQueue::Wake() noexcept
    {
        m_signal.fetch_add(1, std::memory_order_release);
        m_signal.notify_one();
    }

    _Use_decl_annotations_
    InputPump::InputPump(std::shared_ptr<InputQueue> queue) :
        m_queue(std::move(queue))
    {
    }

    InputPump::~InputPump()
    {
        Stop();
    }

    _Use_decl_annotations_
    void InputPump::Start(InputQueue::Sink sink)
    {
        std::scoped_lock guard{ m_lock };

        if (m_queue == nullptr || !sink || m_thread.joinable() || m_queue->StopRequested())
        {
            return;
        }

        // The thread keeps its own share of the queue and its own copy of the sink, so it can
        // finish safely even when it outlives the pump.
        m_thread = std::thread([queue = m_queue, sink = std::move(sink)]() noexcept
        {
            RunPump(*queue, sink);
        });
    }

    void InputPump::Stop() noexcept
    {
        std::thread thread{};

        {
            std::scoped_lock guard{ m_lock };

            if (m_queue != nullptr)
            {
                m_queue->RequestStop();
            }

            thread = std::move(m_thread);
        }

        if (!thread.joinable())
        {
            return;
        }

        try
        {
            // The pump's own thread can get here when the sink lets go of the last owner.
            if (thread.get_id() == std::this_thread::get_id())
            {
                thread.detach();
            }
            else
            {
                thread.join();
            }
        }
        catch (...)
        {
        }
    }
}
