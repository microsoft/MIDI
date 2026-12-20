// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiProfileChangeRequestedEventArgs.g.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileChangeRequestedEventArgs : MidiProfileChangeRequestedEventArgsT<MidiProfileChangeRequestedEventArgs>
    {
        MidiProfileChangeRequestedEventArgs() = default;

        ci::MidiProfileChangeRequest Request() const noexcept { return m_request; }

        // Starts true. Once any handler refuses the change, it stays refused. Nothing changes it
        // after the decision is made.
        bool Accept() const noexcept { return m_accept.load(); }
        void Accept(_In_ bool const value) noexcept;

        // Null once the decision is made, or when a deferral can't be created.
        foundation::Deferral GetDeferral() noexcept;

        // Not projected.
        void InternalInitialize(_In_ ci::MidiProfileChangeRequest const& request) noexcept { m_request = request; }

        // Not projected. Waits until every deferral is complete or the steady clock reaches the
        // deadline, in milliseconds. Returns true when every deferral completed in time.
        bool InternalWaitForDeferrals(_In_ uint64_t const deadlineMilliseconds) noexcept;

        // Not projected. Ends the decision and returns it. Later deferrals are refused and later
        // changes to Accept are ignored.
        bool InternalFinish() noexcept;

        // Not projected. The steady clock the deadline above is measured on.
        static uint64_t InternalNowMilliseconds() noexcept;

    private:
        // Shared with every deferral handed out, so completing one after the args are gone is safe.
        struct DecisionHold
        {
            std::mutex Lock{};
            std::condition_variable Changed{};
            uint32_t Outstanding{ 0 };
            bool Closed{ false };
        };

        ci::MidiProfileChangeRequest m_request{ nullptr };
        std::atomic<bool> m_accept{ true };
        std::shared_ptr<DecisionHold> m_hold{ std::make_shared<DecisionHold>() };
    };
}