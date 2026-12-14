// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

namespace midiconsole
{
    // Revoking an event handler does not wait for a call already in progress. A handler that
    // captures locals by reference calls Enter first and returns if it gets false, and the owner
    // calls StopAndDrain after revoking, before any of those locals go out of scope.
    class ReceiveHandlerDrain
    {
    public:
        class Scope
        {
        public:
            explicit Scope(_In_ ReceiveHandlerDrain& owner) noexcept : m_owner{ owner }
            {
                m_owner.m_inProgress.fetch_add(1);
            }

            ~Scope() noexcept
            {
                m_owner.m_inProgress.fetch_sub(1);
            }

            Scope(Scope const&) = delete;
            Scope& operator=(Scope const&) = delete;

            bool ShouldRun() const noexcept
            {
                return !m_owner.m_stopping.load();
            }

        private:
            ReceiveHandlerDrain& m_owner;
        };

        Scope Enter() noexcept
        {
            return Scope{ *this };
        }

        void StopAndDrain() noexcept
        {
            m_stopping.store(true);

            while (m_inProgress.load() != 0)
            {
                std::this_thread::yield();
            }
        }

    private:
        std::atomic<bool> m_stopping{ false };
        std::atomic<uint32_t> m_inProgress{ 0 };
    };
}
