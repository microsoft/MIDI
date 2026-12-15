// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Where MIDI that arrives from the service waits for Sequencer. The service's receive callback has
// to return fast, so it copies each message into this queue and returns. A thread of Sequencer's
// own, the input pump, takes the messages off in the order they came and hands them to the app.
//
// Pushing and taking off need no lock and no allocation: the room is allocated when the queue is
// made. When the queue is full, a push waits a little for room, then drops the message and counts
// it. After that, pushes drop at once until there's room again, so a reader that's stuck can't hold
// up the service.
//
// No WinRT, no connection and no pch, so the unit tests can drive it.

#include <sal.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>

namespace midisequencer
{
    // A bounded queue that many threads can push to and take from at once, without a lock. Room
    // is allocated once, when it's made. This is Dmitry Vyukov's bounded queue.
    template <typename T>
    class BoundedQueue final
    {
        static_assert(std::is_nothrow_move_assignable_v<T> && std::is_nothrow_default_constructible_v<T>);

    public:
        // The capacity is rounded up to a power of 2, and is at least 2.
        explicit BoundedQueue(_In_ size_t capacity) :
            m_capacity(RoundUp(capacity)),
            m_mask(m_capacity - 1),
            m_cells(std::make_unique<Cell[]>(m_capacity))
        {
            for (size_t i = 0; i < m_capacity; ++i)
            {
                m_cells[i].Sequence.store(i, std::memory_order_relaxed);
            }
        }

        BoundedQueue(BoundedQueue const&) = delete;
        BoundedQueue& operator=(BoundedQueue const&) = delete;

        size_t Capacity() const noexcept { return m_capacity; }

        // Moves the value in. False, leaving the value alone, when the queue is full.
        bool TryPush(_Inout_ T& value) noexcept
        {
            auto position = m_pushAt.load(std::memory_order_relaxed);
            Cell* cell{ nullptr };

            for (;;)
            {
                cell = &m_cells[position & m_mask];
                auto const sequence = cell->Sequence.load(std::memory_order_acquire);
                auto const difference = static_cast<intptr_t>(sequence) - static_cast<intptr_t>(position);

                if (difference == 0)
                {
                    if (m_pushAt.compare_exchange_weak(position, position + 1, std::memory_order_relaxed))
                    {
                        break;
                    }
                }
                else if (difference < 0)
                {
                    return false;
                }
                else
                {
                    position = m_pushAt.load(std::memory_order_relaxed);
                }
            }

            cell->Value = std::move(value);
            cell->Sequence.store(position + 1, std::memory_order_release);
            return true;
        }

        // Moves the oldest value out. False when the queue is empty.
        bool TryPop(_Out_ T& value) noexcept
        {
            auto position = m_popAt.load(std::memory_order_relaxed);
            Cell* cell{ nullptr };

            for (;;)
            {
                cell = &m_cells[position & m_mask];
                auto const sequence = cell->Sequence.load(std::memory_order_acquire);
                auto const difference = static_cast<intptr_t>(sequence) - static_cast<intptr_t>(position + 1);

                if (difference == 0)
                {
                    if (m_popAt.compare_exchange_weak(position, position + 1, std::memory_order_relaxed))
                    {
                        break;
                    }
                }
                else if (difference < 0)
                {
                    return false;
                }
                else
                {
                    position = m_popAt.load(std::memory_order_relaxed);
                }
            }

            value = std::move(cell->Value);
            cell->Sequence.store(position + m_capacity, std::memory_order_release);
            return true;
        }

    private:
        struct Cell
        {
            std::atomic<size_t> Sequence{ 0 };
            T Value{};
        };

        static size_t RoundUp(_In_ size_t capacity) noexcept
        {
            size_t rounded{ 2 };

            while (rounded < capacity && rounded < (static_cast<size_t>(1) << 30))
            {
                rounded <<= 1;
            }

            return rounded;
        }

        size_t const m_capacity;
        size_t const m_mask;
        std::unique_ptr<Cell[]> m_cells;
        std::atomic<size_t> m_pushAt{ 0 };
        std::atomic<size_t> m_popAt{ 0 };
    };

    // One message as it arrived. The endpoint id is shared, so copying it allocates nothing.
    struct InputMessage
    {
        std::shared_ptr<std::wstring const> EndpointId{};
        uint64_t Timestamp{ 0 };
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };
    };

    class InputQueue final
    {
    public:
        using Sink = std::function<void(
            _In_ std::wstring const& endpointId,
            _In_ uint64_t timestamp,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount)>;

        static constexpr size_t DefaultCapacity{ 8192 };
        static constexpr std::chrono::milliseconds DefaultFullWait{ 20 };

        explicit InputQueue(
            _In_ size_t capacity = DefaultCapacity,
            _In_ std::chrono::milliseconds fullWait = DefaultFullWait);

        InputQueue(InputQueue const&) = delete;
        InputQueue& operator=(InputQueue const&) = delete;

        // Any thread. Copies one whole message of 1 to 4 words. False when it was dropped.
        bool Push(
            _In_ std::shared_ptr<std::wstring const> const& endpointId,
            _In_ uint64_t timestamp,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount) noexcept;

        // Takes the oldest message off. The input pump calls this; so can a test.
        bool TryPop(_Out_ InputMessage& message) noexcept;

        // Messages dropped because they were malformed or the queue was full.
        uint64_t DroppedCount() const noexcept { return m_dropped.load(std::memory_order_relaxed); }

        size_t Capacity() const noexcept { return m_ring.Capacity(); }

        // For the pump: a number that changes after every push, and a way to sleep until it does.
        uint32_t Signal() const noexcept { return m_signal.load(std::memory_order_acquire); }
        void WaitForSignal(_In_ uint32_t seen) const noexcept { m_signal.wait(seen, std::memory_order_acquire); }

        // Wakes the pump for good. After this, pushes still work, but nothing takes messages off.
        void RequestStop() noexcept;
        bool StopRequested() const noexcept { return m_stop.load(std::memory_order_acquire); }

    private:
        void Wake() noexcept;

        BoundedQueue<InputMessage> m_ring;
        std::chrono::milliseconds const m_fullWait;

        std::atomic<uint32_t> m_signal{ 0 };
        std::atomic<bool> m_stop{ false };
        std::atomic<bool> m_stalled{ false };
        std::atomic<uint64_t> m_dropped{ 0 };
    };

    // The thread that hands queued messages to the app, one at a time, in the order they came. The
    // sink runs on this thread and must never call into the UI.
    class InputPump final
    {
    public:
        explicit InputPump(_In_ std::shared_ptr<InputQueue> queue);
        ~InputPump();

        InputPump(InputPump const&) = delete;
        InputPump& operator=(InputPump const&) = delete;

        // Starts the thread. Does nothing when it's running or has been stopped.
        void Start(_In_ InputQueue::Sink sink);

        // Stops the thread and waits for it, unless this is that thread. Messages still in the
        // queue aren't delivered. A stopped pump doesn't start again.
        void Stop() noexcept;

    private:
        std::shared_ptr<InputQueue> m_queue;
        std::mutex m_lock{};
        std::thread m_thread{};
    };
}
