// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiPropertySetRequestedEventArgs.g.h"

#include "MidiCiTransaction.h"

#include <condition_variable>
#include <memory>
#include <mutex>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiPropertySetRequestedEventArgs : MidiPropertySetRequestedEventArgsT<MidiPropertySetRequestedEventArgs>
    {
        MidiPropertySetRequestedEventArgs() = default;

        // MidiPropertySetRequest has no setters and copies on read, so the stored request can be shared.
        ci::MidiPropertySetRequest Request() const noexcept { return m_request; }

        // Records the handler's answer to the request. Returns false when no answer can be recorded.
        bool TrySetResponse(
            _In_ int32_t const status,
            _In_ winrt::hstring const& statusMessage,
            _In_ bool const applyToResource) noexcept;

        // Null once the decision is made, or when a deferral can't be created.
        foundation::Deferral GetDeferral() noexcept;

        // Not projected.
        void InternalInitialize(_In_ ci::MidiPropertySetRequest const& request) noexcept { m_request = request; }

        // Not projected. Whether the responder holds data a 200 with applyToResource could replace.
        void InternalSetCanApply(_In_ bool const canApply) noexcept;

        // Not projected. Largest System Exclusive message the initiator can receive, in bytes.
        void InternalSetReplyLimit(_In_ uint32_t const replyLimit) noexcept;

        // Not projected. Holds the decision open while handlers run, as if they held a deferral.
        void InternalBeginDispatch() noexcept;

        // Not projected. Releases the hold InternalBeginDispatch took. threw is true when a handler failed.
        void InternalEndDispatch(_In_ bool const threw) noexcept;

        // Not projected. Waits until nothing holds the decision open, or until the steady clock
        // reaches the given time in milliseconds. Returns true when nothing holds it open.
        bool InternalWaitUntil(_In_ uint64_t const untilMilliseconds) noexcept;

        // Not projected. True when nothing holds the decision open.
        bool InternalIsSettled() noexcept;

        struct Outcome
        {
            ::WindowsMidiServicesCapabilityInquiry::PropertySetDecision Decision{};
            winrt::hstring Message{};

            // A handler or deferral still held the decision open when it ended.
            bool Unsettled{ false };
        };

        // Not projected. Ends the decision and returns it. Later answers and deferrals are refused.
        Outcome InternalFinish() noexcept;

    private:
        // Shared with every deferral handed out, so completing one after the args are gone is safe.
        struct DecisionHold
        {
            std::mutex Lock{};
            std::condition_variable Changed{};
            uint32_t Outstanding{ 0 };
            ::WindowsMidiServicesCapabilityInquiry::PropertySetDecision Decision{};
            winrt::hstring Message{};
            bool CanApply{ false };
            uint32_t ReplyLimit{ 512 };
        };

        static void ReleaseHold(_In_ std::shared_ptr<DecisionHold> const& hold) noexcept;

        ci::MidiPropertySetRequest m_request{ nullptr };
        std::shared_ptr<DecisionHold> m_hold{ std::make_shared<DecisionHold>() };
    };
}