// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// One device subscription shared by everything in this app that watches the same resource.
//
// A device keeps a limited number of subscriptions, and every one it keeps sends a notice on each
// change. So the first watcher subscribes, later watchers reuse that subscription, and the last
// watcher to leave unsubscribes. A watcher that leaves while the first subscribe is still waiting
// for the device is counted as gone, and the subscribe is undone as soon as the device answers,
// so a canceled query never leaves a subscription behind.
//
// The subscription type only needs to be copyable, comparable, testable as a bool, and constructible from nullptr. The calls
// that reach the device are passed in, which keeps this free of Windows so it can be tested.

#include <sal.h>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace midiapp::ci
{
    template <typename TSubscription>
    class SubscriptionShare
    {
    public:
        // Blocks until the device answers. Returns an empty subscription when it doesn't accept.
        using SubscribeFunction = std::function<TSubscription()>;
        using IsActiveFunction = std::function<bool(TSubscription const&)>;
        using UnsubscribeFunction = std::function<void(TSubscription const&)>;

    private:
        enum class EntryState
        {
            Idle,
            Subscribing,
            Active,
        };

        struct Entry
        {
            EntryState State{ EntryState::Idle };
            size_t Watchers{ 0 };
            TSubscription Subscription{ nullptr };
            UnsubscribeFunction Unsubscribe{};

            // Counts finished subscribe attempts, so a watcher waiting on one can tell it ended.
            uint64_t Attempts{ 0 };
            bool LastAttemptFailed{ false };
        };

    public:
        class Ticket
        {
        private:
            friend class SubscriptionShare;

            std::wstring Key{};
            std::shared_ptr<Entry> Owner{};
            bool Left{ false };
        };

        // Counts a new watcher. Doesn't block and doesn't reach the device.
        std::shared_ptr<Ticket> Join(_In_ std::wstring const& key) noexcept
        {
            try
            {
                auto ticket = std::make_shared<Ticket>();

                std::lock_guard<std::mutex> guard(m_lock);

                auto& entry = m_entries[key];

                if (entry == nullptr)
                {
                    entry = std::make_shared<Entry>();
                }

                entry->Watchers++;
                ticket->Key = key;
                ticket->Owner = entry;

                return ticket;
            }
            catch (...)
            {
                return nullptr;
            }
        }

        // Returns the shared subscription, subscribing first when no one has. Blocks while the
        // device is asked, by this watcher or another. Returns an empty subscription when the
        // device didn't accept, or when this watcher left first.
        TSubscription Wait(
            _In_ std::shared_ptr<Ticket> const& ticket,
            _In_ SubscribeFunction const& subscribe,
            _In_ IsActiveFunction const& isActive,
            _In_ UnsubscribeFunction const& unsubscribe) noexcept
        {
            try
            {
                if (ticket == nullptr || subscribe == nullptr || isActive == nullptr || unsubscribe == nullptr)
                {
                    return Empty();
                }

                auto const entry = ticket->Owner;
                std::unique_lock<std::mutex> lock(m_lock);

                while (true)
                {
                    if (ticket->Left)
                    {
                        return Empty();
                    }

                    if (entry->State == EntryState::Active)
                    {
                        auto const existing = entry->Subscription;

                        // Checked outside the lock, because it reaches the subscription.
                        lock.unlock();
                        bool const stillActive = SafeIsActive(isActive, existing);
                        lock.lock();

                        if (entry->State != EntryState::Active || !(entry->Subscription == existing))
                        {
                            continue;
                        }

                        if (stillActive)
                        {
                            return existing;
                        }

                        // The device ended it. The next watcher through here asks again.
                        entry->State = EntryState::Idle;
                        entry->Subscription = Empty();
                        entry->Unsubscribe = nullptr;
                        continue;
                    }

                    if (entry->State == EntryState::Subscribing)
                    {
                        auto const attempt = entry->Attempts;

                        m_changed.wait(lock, [&]() { return ticket->Left || entry->Attempts != attempt; });

                        if (!ticket->Left && entry->Attempts != attempt && entry->LastAttemptFailed)
                        {
                            // The device just said no. Asking again straight away would wait out
                            // the same timeout a second time.
                            return Empty();
                        }

                        continue;
                    }

                    entry->State = EntryState::Subscribing;
                    lock.unlock();

                    TSubscription subscription{ nullptr };

                    try
                    {
                        subscription = subscribe();
                    }
                    catch (...)
                    {
                        subscription = Empty();
                    }

                    bool const accepted = static_cast<bool>(subscription) && SafeIsActive(isActive, subscription);

                    lock.lock();

                    entry->Attempts++;
                    entry->LastAttemptFailed = !accepted;

                    if (!accepted)
                    {
                        entry->State = EntryState::Idle;
                        RemoveIfUnwatched(ticket->Key, entry);
                        m_changed.notify_all();
                        return Empty();
                    }

                    if (entry->Watchers == 0)
                    {
                        // Everyone left while the device was being asked. Undo it now.
                        entry->State = EntryState::Idle;
                        RemoveIfUnwatched(ticket->Key, entry);
                        m_changed.notify_all();
                        lock.unlock();

                        SafeUnsubscribe(unsubscribe, subscription);
                        return Empty();
                    }

                    entry->State = EntryState::Active;
                    entry->Subscription = subscription;
                    entry->Unsubscribe = unsubscribe;
                    m_changed.notify_all();

                    // Left while asking, but others still watch: the subscription stays for them.
                    return ticket->Left ? Empty() : subscription;
                }
            }
            catch (...)
            {
                return Empty();
            }
        }

        // Safe to call more than once. The last watcher out unsubscribes, outside the lock.
        void Leave(_In_ std::shared_ptr<Ticket> const& ticket) noexcept
        {
            if (ticket == nullptr)
            {
                return;
            }

            TSubscription subscription{ nullptr };
            UnsubscribeFunction unsubscribe{};

            try
            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (ticket->Left)
                {
                    return;
                }

                ticket->Left = true;

                auto const entry = ticket->Owner;

                if (entry->Watchers > 0)
                {
                    entry->Watchers--;
                }

                if (entry->Watchers == 0)
                {
                    if (entry->State == EntryState::Active)
                    {
                        subscription = entry->Subscription;
                        unsubscribe = entry->Unsubscribe;

                        entry->State = EntryState::Idle;
                        entry->Subscription = Empty();
                        entry->Unsubscribe = nullptr;
                    }

                    // A subscribe still waiting for the device is undone by the watcher that
                    // started it, when the device answers.
                    if (entry->State != EntryState::Subscribing)
                    {
                        RemoveIfUnwatched(ticket->Key, entry);
                    }
                }

                m_changed.notify_all();
            }
            catch (...)
            {
            }

            if (unsubscribe != nullptr && static_cast<bool>(subscription))
            {
                SafeUnsubscribe(unsubscribe, subscription);
            }
        }

        // For tests: how many keys are being watched or asked for.
        size_t EntryCount() noexcept
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_entries.size();
        }

    private:
        // WinRT classes have no empty constructor, only one that takes nullptr.
        static TSubscription Empty() noexcept
        {
            return TSubscription{ nullptr };
        }

        static bool SafeIsActive(_In_ IsActiveFunction const& isActive, _In_ TSubscription const& subscription) noexcept
        {
            try
            {
                return static_cast<bool>(subscription) && isActive(subscription);
            }
            catch (...)
            {
                return false;
            }
        }

        static void SafeUnsubscribe(_In_ UnsubscribeFunction const& unsubscribe, _In_ TSubscription const& subscription) noexcept
        {
            try
            {
                unsubscribe(subscription);
            }
            catch (...)
            {
            }
        }

        // Call with the lock held.
        void RemoveIfUnwatched(_In_ std::wstring const& key, _In_ std::shared_ptr<Entry> const& entry) noexcept
        {
            auto const found = m_entries.find(key);

            if (found != m_entries.end() && found->second == entry && entry->Watchers == 0)
            {
                m_entries.erase(found);
            }
        }

        std::mutex m_lock{};
        std::condition_variable m_changed{};
        std::map<std::wstring, std::shared_ptr<Entry>> m_entries{};
    };
}
