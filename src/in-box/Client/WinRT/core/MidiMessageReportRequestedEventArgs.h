// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiMessageReportRequestedEventArgs.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

#include "MidiCiReport.h"

#include <condition_variable>
#include <memory>
#include <mutex>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiMessageReportRequestedEventArgs : MidiMessageReportRequestedEventArgsT<MidiMessageReportRequestedEventArgs>
    {
        MidiMessageReportRequestedEventArgs() = default;

        ci::MidiCapabilityInquiryMessage Request() const noexcept { return NewMessage(m_request); }
        midi2::MidiGroup InquiryGroup() const noexcept { return NewGroup(m_inquiryGroupIndex); }
        uint8_t FunctionBlockNumber() const noexcept { return m_functionBlockNumber; }
        foundation::Collections::IVectorView<ci::MidiMessageReportGroup> ReportGroups() const noexcept;
        uint32_t MaximumMessageCount() const noexcept { return m_maximumMessageCount; }

        // Takes one complete set of state messages for the report. Returns false when the messages
        // can't be taken.
        bool TrySetMessages(
            _In_ foundation::Collections::IIterable<midi2::IMidiUniversalPacket> const& messages) noexcept;

        // Ends the request without a report. Returns false when the request can no longer be ended.
        bool Abort() noexcept;

        // Null once the decision is made, or when a deferral can't be created.
        foundation::Deferral GetDeferral() noexcept;

        // Not projected. MidiMessageReportGroup has no setters and copies on read, so the groups can
        // be shared.
        void InternalInitialize(
            _In_ ci::MidiCapabilityInquiryMessage const& request,
            _In_ midi2::MidiGroup const& inquiryGroup,
            _In_ uint8_t const functionBlockNumber,
            _In_ std::vector<ci::MidiMessageReportGroup> const& reportGroups,
            _In_ uint32_t const maximumMessageCount)
        {
            m_request = MessageBytesOf(request);
            m_inquiryGroupIndex = GroupIndexOf(inquiryGroup);
            m_functionBlockNumber = functionBlockNumber;
            m_reportGroups = reportGroups;
            m_maximumMessageCount = maximumMessageCount;
        }

        // Not projected. What the submitted messages are checked against.
        void InternalSetScope(
            _In_ ::WindowsMidiServicesCapabilityInquiry::ReportScope const& scope,
            _In_ uint8_t const dataControl) noexcept
        {
            m_scope = scope;
            m_dataControl = dataControl;
        }

        // Not projected. Holds the decision open while handlers run, as if they held a deferral.
        void InternalBeginDispatch() noexcept;

        // Not projected. Releases the hold InternalBeginDispatch took. threw is true when a handler failed.
        void InternalEndDispatch(_In_ bool const threw) noexcept;

        // Not projected. Waits until nothing holds the decision open, or until the steady clock
        // reaches the given time in milliseconds. Returns true when nothing holds it open.
        bool InternalWaitUntil(_In_ uint64_t const untilMilliseconds) noexcept;

        struct Outcome
        {
            bool Aborted{ false };
            bool OverLimit{ false };
            bool Invalid{ false };
            bool HandlerFailed{ false };
            bool Submitted{ false };

            // A handler or deferral still held the decision open when it ended.
            bool Unsettled{ false };

            // The accepted messages, packed, and the word count of each.
            std::vector<uint32_t> Words{};
            std::vector<uint8_t> WordCounts{};
        };

        // Not projected. Ends the decision and returns it. Later submissions, aborts and deferrals
        // are refused.
        Outcome InternalFinish() noexcept;

    private:
        // Shared with every deferral handed out, so completing one after the args are gone is safe.
        struct DecisionHold
        {
            std::mutex Lock{};
            std::condition_variable Changed{};
            uint32_t Outstanding{ 0 };
            bool Closed{ false };

            // The one submission was claimed, whether or not it was accepted.
            bool Reserved{ false };

            bool Aborted{ false };
            bool OverLimit{ false };
            bool Invalid{ false };
            bool HandlerFailed{ false };
            bool Submitted{ false };

            std::vector<uint32_t> Words{};
            std::vector<uint8_t> WordCounts{};
        };

        static void ReleaseHold(_In_ std::shared_ptr<DecisionHold> const& hold) noexcept;

        std::optional<std::vector<uint8_t>> m_request{};
        std::optional<uint8_t> m_inquiryGroupIndex{};
        uint8_t m_functionBlockNumber{ 0 };
        std::vector<ci::MidiMessageReportGroup> m_reportGroups{};
        uint32_t m_maximumMessageCount{ 0 };

        ::WindowsMidiServicesCapabilityInquiry::ReportScope m_scope{};
        uint8_t m_dataControl{ 0 };

        std::shared_ptr<DecisionHold> m_hold{ std::make_shared<DecisionHold>() };
    };
}
