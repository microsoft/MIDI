// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.CapabilityInquiry.h>

namespace midiapp
{
    // This app's MIDI-CI presence on one connection.
    //
    // It owns exactly one session, and the session owns the identifier this app is known by. That
    // is the whole point of this class: an identifier belongs to a device for as long as it is
    // there, so it cannot be created and thrown away every time the app wants to ask a question.
    // Everything that asks questions borrows the session from here.
    //
    // It also answers Discovery. An app that only ever asks is invisible to anything that looks,
    // and the specification requires a reply even from a device with nothing to offer.
    class MidiCiPresence
    {
    public:
        // The app's model number in MidiDefs.h, which is how a device knows which Windows app
        // asked. Each app has its own, so no two claim the same one.
        explicit MidiCiPresence(_In_ uint16_t modelNumber) noexcept : m_modelNumber(modelNumber) {}
        ~MidiCiPresence() noexcept { Close(); }

        MidiCiPresence(MidiCiPresence const&) = delete;
        MidiCiPresence& operator=(MidiCiPresence const&) = delete;

        // Raised when a device that was not here before replies to this app's Discovery and offers
        // property exchange, which is the signal that anything previously asked and not answered
        // is worth asking again. A device that only announces itself with a Discovery of its own
        // is answered but not acted on. Runs on a background thread.
        using ResponderAppearedHandler = std::function<void()>;

        // Safe to call more than once; an existing session is closed first. Does nothing useful
        // without a connection, which is the case when the app has no destination.
        void Open(
            _In_ winrt::Windows::Devices::Midi2::MidiEndpointConnection const& connection,
            _In_ uint8_t group,
            _In_ ResponderAppearedHandler responderAppeared) noexcept;

        // Withdraws the identifier and stops answering. Safe to call when never opened.
        void Close() noexcept;

        // The session to ask questions with, or null when there is no connection. Borrowers must
        // not close it.
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession
            Session() const noexcept;

        // The connection the session talks over, for a message the session has no call for, such
        // as Profile Details Inquiry. Null when there is no connection. Borrowers must not close it.
        winrt::Windows::Devices::Midi2::MidiEndpointConnection Connection() const noexcept;

        // Which group capability inquiry goes out on. Changing it does not disturb the identifier.
        void Group(_In_ uint8_t group) noexcept;

        // Records who was already here, so that answers to a query this app made itself are not
        // mistaken for a device arriving.
        void RememberResponders(
            _In_ winrt::Windows::Foundation::Collections::IVectorView<
                winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryResponder> const& responders) noexcept;

        // Set around a query of this app's own. Devices answering it are still recorded, but they
        // are not reported as arriving, because they are only answering what was just asked.
        void SuppressAppeared(_In_ bool value) noexcept;

        // Raised when Windows withdraws an identifier: this app's own (isLocal, with the one that
        // replaced it), or a device's. Anything asked of the old identifier has already finished
        // as canceled. Needs a version of Windows that reports it; otherwise it never runs. Runs
        // on a background thread, and kept across Open and Close.
        using MuidInvalidatedHandler = std::function<void(_In_ uint32_t invalidated, _In_ uint32_t replacement, _In_ bool isLocal)>;
        void OnMuidInvalidated(_In_ MuidInvalidatedHandler handler) noexcept;

        // The largest SysEx message this app says it accepts, in Discovery and in its reply to
        // one. 0 keeps the session's own. Applies from the next Open.
        void ReceivableMaximumSystemExclusiveSize(_In_ uint32_t bytes) noexcept;

        // For an app that answers subscription messages itself, so Windows doesn't answer them as
        // well. Only works on a version of Windows that can hand them over. Applies from the next
        // Open.
        void AnswerSubscriptionsManually(_In_ bool value) noexcept;

        // True when the session answers Discovery itself, and false when this class does. Never
        // both.
        bool AnswersDiscoveryAutomatically() const noexcept { return m_automaticDiscoveryReply; }

    private:
        // What the session's handlers reach. Shared with them, because revoking a handler doesn't
        // wait for one that is already running.
        struct Watch
        {
            std::mutex Lock{};
            std::set<uint32_t> KnownResponders{};
            ResponderAppearedHandler Appeared{};
            MuidInvalidatedHandler Invalidated{};
            std::atomic<bool> SuppressAppeared{ false };
        };

        // The session's own Discovery reply, when Windows has one. Turns off any automatic
        // refresh too, because the app owns that. False leaves Discovery to AnswerDiscovery.
        bool UseSessionOptions(
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession const& session) noexcept;

        void AnswerDiscovery() noexcept;
        void WatchForNewResponders() noexcept;
        void WatchForInvalidatedMuids() noexcept;

        mutable std::mutex m_lock{};

        winrt::Windows::Devices::Midi2::MidiEndpointConnection m_connection{ nullptr };
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession m_session{ nullptr };

        winrt::event_token m_discoveryToken{};
        winrt::event_token m_responderFoundToken{};
        winrt::event_token m_muidInvalidatedToken{};

        // KnownResponders holds the identifiers already seen on this session. Anything outside it
        // is a device that was not there before.
        std::shared_ptr<Watch> m_watch{ std::make_shared<Watch>() };

        uint32_t m_receivableMaximumSystemExclusiveSize{ 0 };
        bool m_answerSubscriptionsManually{ false };
        std::atomic<bool> m_automaticDiscoveryReply{ false };

        uint16_t m_modelNumber{ 0 };
    };
}
