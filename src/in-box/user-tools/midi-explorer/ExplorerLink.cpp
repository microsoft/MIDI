// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ExplorerLink.h"

namespace midiexplorer
{
    _Use_decl_annotations_
    void ExplorerLink::Inbox::Add(std::shared_ptr<Inbox> const& inbox, midi2::MidiMessageReceivedEventArgs const& args) noexcept
    {
        try
        {
            ReceivedUmp message{};
            message.WordCount = args.FillWords(message.Words[0], message.Words[1], message.Words[2], message.Words[3]);
            message.Timestamp = args.Timestamp();

            {
                std::scoped_lock lock{ inbox->Lock };

                if (inbox->Queue.size() >= MaximumQueued)
                {
                    return;
                }

                inbox->Queue.push_back(message);
            }

            // one hop to the UI thread per batch, however many arrive before it runs
            if (!inbox->DrainQueued.exchange(true) && inbox->Dispatcher != nullptr)
            {
                inbox->Dispatcher.TryEnqueue([inbox]()
                {
                    inbox->DrainQueued = false;

                    if (inbox->Received)
                    {
                        inbox->Received();
                    }
                });
            }
        }
        catch (...)
        {
        }
    }

    ExplorerLink::ExplorerLink() noexcept
    {
        // Explorer answers subscription messages itself, when its setting says to, and says
        // nothing when it doesn't. Windows mustn't answer for it either way.
        m_presence.ReceivableMaximumSystemExclusiveSize(ExplorerReceivableSysExSize);
        m_presence.AnswerSubscriptionsManually(true);
    }

    _Use_decl_annotations_
    void ExplorerLink::OnMuidReplaced(MuidReplacedHandler handler) noexcept
    {
        try
        {
            m_muidReplaced = std::move(handler);

            if (m_inbox)
            {
                m_inbox->MuidReplaced = m_muidReplaced;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to watch for a new MUID.")
    }

    _Use_decl_annotations_
    bool ExplorerLink::Open(
        midi2::MidiSession const& session,
        winrt::hstring const& endpointDeviceId,
        uint8_t groupIndex,
        winrt::Microsoft::UI::Dispatching::DispatcherQueue const& dispatcher,
        ReceivedHandler received) noexcept
    {
        try
        {
            if (m_connection != nullptr && m_endpointDeviceId == endpointDeviceId)
            {
                Group(groupIndex);
                return true;
            }

            Close();

            if (session == nullptr || endpointDeviceId.empty())
            {
                return false;
            }

            auto connection = session.CreateEndpointConnection(endpointDeviceId);

            if (connection == nullptr)
            {
                return false;
            }

            auto inbox = std::make_shared<Inbox>();
            inbox->Dispatcher = dispatcher;
            inbox->Received = std::move(received);
            inbox->MuidReplaced = m_muidReplaced;

            m_receivedToken = connection.MessageReceived([inbox](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
            {
                Inbox::Add(inbox, args);
            });

            if (!connection.Open())
            {
                connection.MessageReceived(m_receivedToken);
                session.DisconnectEndpointConnection(connection.ConnectionId());
                return false;
            }

            m_session = session;
            m_connection = connection;
            m_inbox = std::move(inbox);
            m_endpointDeviceId = endpointDeviceId;

            m_group = groupIndex;

            // the inbox rather than the link, because a handler already running outlives Close
            m_presence.OnMuidInvalidated([weakInbox = std::weak_ptr<Inbox>{ m_inbox }](uint32_t invalidated, uint32_t, bool isLocal)
            {
                auto const inbox = weakInbox.lock();

                if (!isLocal || inbox == nullptr || inbox->Dispatcher == nullptr)
                {
                    return;
                }

                inbox->Dispatcher.TryEnqueue([inbox, invalidated]()
                {
                    if (inbox->MuidReplaced)
                    {
                        inbox->MuidReplaced(invalidated);
                    }
                });
            });

            m_presence.Open(m_connection, groupIndex, nullptr);

            MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"Opened the device.", endpointDeviceId.c_str());
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the device.")

        return false;
    }

    void ExplorerLink::Close() noexcept
    {
        try
        {
            m_presence.Close();

            if (m_connection != nullptr)
            {
                m_connection.MessageReceived(m_receivedToken);

                if (m_session != nullptr)
                {
                    m_session.DisconnectEndpointConnection(m_connection.ConnectionId());
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the device.")

        if (m_inbox)
        {
            // a hop already queued must not call back into a window that has moved on
            m_inbox->Received = nullptr;
            m_inbox->MuidReplaced = nullptr;
        }

        m_connection = nullptr;
        m_session = nullptr;
        m_endpointDeviceId = {};
        m_receivedToken = {};
    }

    _Use_decl_annotations_
    void ExplorerLink::Group(uint8_t groupIndex) noexcept
    {
        m_group = groupIndex;
        m_presence.Group(groupIndex);
    }

    bool ExplorerLink::RenewMuid() noexcept
    {
        try
        {
            if (m_connection == nullptr)
            {
                return false;
            }

            // Open keeps the session for the same connection, so it's closed first; closing it is
            // what withdraws the old MUID
            auto const before = Muid();
            m_presence.Close();
            m_presence.Open(m_connection, m_group, nullptr);

            auto const after = Muid();
            return after != 0 && after != before;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to take a new MUID.")

        return false;
    }

    bool ExplorerLink::IsOpen() const noexcept
    {
        return m_connection != nullptr;
    }

    uint32_t ExplorerLink::Muid() const noexcept
    {
        try
        {
            if (auto const session = m_presence.Session(); session != nullptr)
            {
                return session.SourceMuid().AsCombined28BitValue();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read this app's MUID.")

        return 0;
    }

    _Use_decl_annotations_
    bool ExplorerLink::SendWords(std::span<uint32_t const> words) noexcept
    {
        try
        {
            if (m_connection == nullptr || words.empty())
            {
                return false;
            }

            std::vector<uint32_t> copy{ words.begin(), words.end() };

            auto const result = m_connection.SendMultipleMessagesWordList(
                midi2::MidiClock::TimestampConstantSendImmediately(), copy);

            return midi2::MidiEndpointConnection::SendMessageSucceeded(result);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send to the device.")

        return false;
    }

    std::vector<ReceivedUmp> ExplorerLink::TakeReceived() noexcept
    {
        std::vector<ReceivedUmp> taken{};

        try
        {
            if (m_inbox)
            {
                std::scoped_lock lock{ m_inbox->Lock };
                taken.swap(m_inbox->Queue);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read what the device sent.")

        return taken;
    }
}
