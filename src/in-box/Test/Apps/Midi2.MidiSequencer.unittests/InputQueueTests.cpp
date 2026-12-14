// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "InputQueueTests.h"

#include "InputQueue.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    std::shared_ptr<std::wstring const> const Keys{ std::make_shared<std::wstring const>(L"Keys") };

    // A MIDI 2.0 note on, with the message's number in the note.
    bool PushNote(_Inout_ InputQueue& queue, _In_ uint64_t timestamp, _In_ uint32_t number)
    {
        uint32_t const words[2]{ 0x40900000 | ((number & 0x7F) << 8), 0xC0000000 };
        return queue.Push(Keys, timestamp, words, 2);
    }

    struct Received
    {
        std::wstring Endpoint{};
        uint64_t Timestamp{ 0 };
        uint32_t Word0{ 0 };
        uint8_t Count{ 0 };
    };

    // What the pump hands over, for a test to wait on.
    class Collector final
    {
    public:
        InputQueue::Sink Sink(_In_ bool throwOnTheFirst = false)
        {
            return [this, throwOnTheFirst](std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t count)
            {
                std::scoped_lock guard{ m_lock };

                if (throwOnTheFirst && !m_threw)
                {
                    m_threw = true;
                    throw std::runtime_error("A sink that fails.");
                }

                m_received.push_back(Received{ endpointId, timestamp, words[0], count });
                m_changed.notify_all();
            };
        }

        bool WaitFor(_In_ size_t count)
        {
            std::unique_lock guard{ m_lock };
            return m_changed.wait_for(guard, std::chrono::seconds{ 5 }, [&] { return m_received.size() >= count; });
        }

        std::vector<Received> All()
        {
            std::scoped_lock guard{ m_lock };
            return m_received;
        }

    private:
        std::mutex m_lock{};
        std::condition_variable m_changed{};
        std::vector<Received> m_received{};
        bool m_threw{ false };
    };
}

void InputQueueTests::MessagesComeOffInTheOrderTheyWentOn()
{
    InputQueue queue{ 16 };
    VERIFY_ARE_EQUAL(size_t{ 16 }, queue.Capacity());

    uint32_t const clock[1]{ 0x10F80000 };
    uint32_t const note[2]{ 0x40903C00, 0xC0000000 };
    uint32_t const flex[4]{ 0xD0100000, 1, 2, 3 };

    for (uint64_t i = 0; i < 9; ++i)
    {
        switch (i % 3)
        {
        case 0: VERIFY_IS_TRUE(queue.Push(Keys, i, clock, 1)); break;
        case 1: VERIFY_IS_TRUE(queue.Push(Keys, i, note, 2)); break;
        default: VERIFY_IS_TRUE(queue.Push(Keys, i, flex, 4)); break;
        }
    }

    InputMessage message{};

    for (uint64_t i = 0; i < 9; ++i)
    {
        VERIFY_IS_TRUE(queue.TryPop(message));
        VERIFY_ARE_EQUAL(i, message.Timestamp);

        // The endpoint id is shared, not copied.
        VERIFY_IS_TRUE(Keys.get() == message.EndpointId.get());

        switch (i % 3)
        {
        case 0:
            VERIFY_ARE_EQUAL(uint8_t{ 1 }, message.WordCount);
            VERIFY_ARE_EQUAL(clock[0], message.Words[0]);
            break;

        case 1:
            VERIFY_ARE_EQUAL(uint8_t{ 2 }, message.WordCount);
            VERIFY_ARE_EQUAL(note[0], message.Words[0]);
            VERIFY_ARE_EQUAL(note[1], message.Words[1]);
            break;

        default:
            VERIFY_ARE_EQUAL(uint8_t{ 4 }, message.WordCount);
            VERIFY_ARE_EQUAL(flex[0], message.Words[0]);
            VERIFY_ARE_EQUAL(flex[3], message.Words[3]);
            break;
        }
    }

    VERIFY_IS_FALSE(queue.TryPop(message));
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, queue.DroppedCount());
}

void InputQueueTests::AFullQueueWaitsThenDrops()
{
    constexpr std::chrono::milliseconds wait{ 200 };
    InputQueue queue{ 4, wait };

    for (uint32_t i = 0; i < 4; ++i)
    {
        VERIFY_IS_TRUE(PushNote(queue, i, i));
    }

    // Nothing takes messages off, so the push waits its time and then gives up.
    auto start = std::chrono::steady_clock::now();
    VERIFY_IS_FALSE(PushNote(queue, 4, 4));
    VERIFY_IS_TRUE(std::chrono::steady_clock::now() - start >= wait);
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, queue.DroppedCount());

    // It's had its chance, so the next one drops without waiting.
    start = std::chrono::steady_clock::now();
    VERIFY_IS_FALSE(PushNote(queue, 5, 5));
    VERIFY_IS_TRUE(std::chrono::steady_clock::now() - start < wait);
    VERIFY_ARE_EQUAL(uint64_t{ 2 }, queue.DroppedCount());

    // Once there's room, pushes work again, and what was kept is still in order.
    InputMessage message{};
    VERIFY_IS_TRUE(queue.TryPop(message));
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, message.Timestamp);
    VERIFY_IS_TRUE(PushNote(queue, 6, 6));

    for (uint64_t const expected : { 1ull, 2ull, 3ull, 6ull })
    {
        VERIFY_IS_TRUE(queue.TryPop(message));
        VERIFY_ARE_EQUAL(expected, message.Timestamp);
    }

    VERIFY_ARE_EQUAL(uint64_t{ 2 }, queue.DroppedCount());
}

void InputQueueTests::AFullQueueTakesAMessageWhenRoomOpens()
{
    InputQueue queue{ 2, std::chrono::seconds{ 5 } };
    VERIFY_IS_TRUE(PushNote(queue, 0, 0));
    VERIFY_IS_TRUE(PushNote(queue, 1, 1));

    std::thread reader([&queue]()
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
        InputMessage message{};
        queue.TryPop(message);
    });

    auto const pushed = PushNote(queue, 2, 2);
    reader.join();

    VERIFY_IS_TRUE(pushed);
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, queue.DroppedCount());
}

void InputQueueTests::MalformedMessagesAreDropped()
{
    InputQueue queue{ 16 };
    uint32_t const words[5]{ 0x40903C00, 0xC0000000, 0, 0, 0 };

    VERIFY_IS_FALSE(queue.Push(nullptr, 1, words, 2));
    VERIFY_IS_FALSE(queue.Push(Keys, 1, nullptr, 2));
    VERIFY_IS_FALSE(queue.Push(Keys, 1, words, 0));
    VERIFY_IS_FALSE(queue.Push(Keys, 1, words, 5));

    InputMessage message{};
    VERIFY_IS_FALSE(queue.TryPop(message));
    VERIFY_ARE_EQUAL(uint64_t{ 4 }, queue.DroppedCount());
}

void InputQueueTests::ManyThreadsCanPushAtOnce()
{
    constexpr uint32_t threads{ 4 };
    constexpr uint32_t each{ 500 };
    InputQueue queue{ 4096 };

    std::vector<std::thread> pushers{};

    for (uint32_t t = 0; t < threads; ++t)
    {
        pushers.emplace_back([&queue, t]()
        {
            for (uint32_t i = 0; i < each; ++i)
            {
                uint32_t const word{ (t << 16) | i };
                queue.Push(Keys, i, &word, 1);
            }
        });
    }

    for (auto& pusher : pushers)
    {
        pusher.join();
    }

    // Each thread's messages come off in the order that thread pushed them.
    std::vector<int64_t> last(threads, -1);
    InputMessage message{};
    uint32_t count{ 0 };

    while (queue.TryPop(message))
    {
        auto const thread = message.Words[0] >> 16;
        auto const index = static_cast<int64_t>(message.Words[0] & 0xFFFF);

        VERIFY_IS_TRUE(thread < threads);
        VERIFY_IS_TRUE(index > last[thread]);
        last[thread] = index;
        ++count;
    }

    VERIFY_ARE_EQUAL(threads * each, count);
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, queue.DroppedCount());
}

void InputQueueTests::ThePumpDeliversInOrderAndStops()
{
    auto const queue = std::make_shared<InputQueue>();
    Collector collector{};
    InputPump pump{ queue };

    pump.Start(collector.Sink());

    for (uint32_t i = 0; i < 100; ++i)
    {
        VERIFY_IS_TRUE(PushNote(*queue, i, i));
    }

    VERIFY_IS_TRUE(collector.WaitFor(100));

    auto const received = collector.All();
    VERIFY_ARE_EQUAL(size_t{ 100 }, received.size());

    for (uint32_t i = 0; i < 100; ++i)
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"Keys" }, received[i].Endpoint);
        VERIFY_ARE_EQUAL(uint64_t{ i }, received[i].Timestamp);
        VERIFY_ARE_EQUAL(0x40900000u | (i << 8), received[i].Word0);
        VERIFY_ARE_EQUAL(uint8_t{ 2 }, received[i].Count);
    }

    pump.Stop();
    VERIFY_IS_TRUE(queue->StopRequested());

    // Pushes still work after a stop, but nothing hands them over, and the pump doesn't start
    // again.
    VERIFY_IS_TRUE(PushNote(*queue, 100, 100));
    pump.Start(collector.Sink());
    std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
    VERIFY_ARE_EQUAL(size_t{ 100 }, collector.All().size());
}

void InputQueueTests::ASinkThatThrowsDoesntStopThePump()
{
    auto const queue = std::make_shared<InputQueue>();
    Collector collector{};
    InputPump pump{ queue };

    pump.Start(collector.Sink(true));

    VERIFY_IS_TRUE(PushNote(*queue, 1, 1));
    VERIFY_IS_TRUE(PushNote(*queue, 2, 2));
    VERIFY_IS_TRUE(PushNote(*queue, 3, 3));

    VERIFY_IS_TRUE(collector.WaitFor(2));
    pump.Stop();

    auto const received = collector.All();
    VERIFY_ARE_EQUAL(size_t{ 2 }, received.size());
    VERIFY_ARE_EQUAL(uint64_t{ 2 }, received[0].Timestamp);
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, received[1].Timestamp);
}
