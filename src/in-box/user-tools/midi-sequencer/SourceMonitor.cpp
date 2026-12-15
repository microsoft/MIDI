// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "SourceMonitor.h"
#include "SourcePackets.h"
#include "StudioSetup.h"

namespace midisequencer
{
    // Runs on the service's thread, which holds a lock that Disconnect waits for. So it only copies
    // the messages into the queue and returns: no allocation, no lock and no call into the app.
    struct SourceMonitor::Receiver : winrt::implements<Receiver, IMidiEndpointConnectionMessagesReceivedCallback>
    {
        Receiver(_In_ std::shared_ptr<InputQueue> queue, _In_ std::shared_ptr<std::wstring const> id) :
            Queue(std::move(queue)), Id(std::move(id)) {}

        STDMETHOD(MessagesReceived)(_In_ GUID, _In_ GUID, _In_ UINT64 timestamp,
            _In_ UINT32 wordCount, _In_reads_(wordCount) UINT32 const* words) noexcept override
        {
            try
            {
                if (!words && wordCount) { return E_POINTER; }
                if (!VisitSourcePackets({ words, wordCount }, [&](auto const* packet, uint8_t count)
                {
                    Queue->Push(Id, timestamp, packet, count);
                })) { return E_INVALIDARG; }
                return S_OK;
            }
            CATCH_RETURN()
        }

    private:
        std::shared_ptr<InputQueue> Queue;
        std::shared_ptr<std::wstring const> Id;
    };

    _Use_decl_annotations_
    SourceMonitor::SourceMonitor(midi2::MidiSession const& session) :
        m_session(session)
    {
    }

    SourceMonitor::~SourceMonitor()
    {
        CloseAll();
    }

    _Use_decl_annotations_
    void SourceMonitor::SetHandler(Handler handler)
    {
        std::scoped_lock guard{ m_handlerLock };
        m_handler = handler ? std::make_shared<Handler const>(std::move(handler)) : nullptr;
    }

    _Use_decl_annotations_
    void SourceMonitor::SetGroupsOff(std::map<std::wstring, uint16_t> groupsOff)
    {
        std::scoped_lock guard{ m_handlerLock };
        m_groupsOff = std::move(groupsOff);
    }

    _Use_decl_annotations_
    void SourceMonitor::Deliver(std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t count)
    {
        std::shared_ptr<Handler const> handler;
        {
            std::scoped_lock guard{ m_handlerLock };
            handler = m_handler;
        }
        if (handler) { (*handler)(endpointId, timestamp, words, count); }
    }

    _Use_decl_annotations_
    bool SourceMonitor::GroupIsOff(std::wstring const& endpointId, uint32_t firstWord)
    {
        std::scoped_lock guard{ m_handlerLock };
        auto const found = m_groupsOff.find(endpointId);
        if (found == m_groupsOff.end()) { return false; }
        auto const group = MessageGroup(firstWord);
        return group >= 0 && (found->second & (1u << group)) != 0;
    }

    _Use_decl_annotations_
    void SourceMonitor::Prepare(std::vector<std::wstring> const& endpointIds)
    {
        std::vector<std::wstring> opening{};
        std::vector<Source> closing{};

        {
            std::scoped_lock guard{ m_lock };

            if (m_closed) { return; }
            for (auto it = m_sources.begin(); it != m_sources.end();)
            {
                if (std::find(endpointIds.begin(), endpointIds.end(), it->first) == endpointIds.end())
                {
                    closing.push_back(it->second);
                    it = m_sources.erase(it);
                }
                else
                {
                    ++it;
                }
            }

            for (auto const& id : endpointIds)
            {
                if (!id.empty() && !m_sources.contains(id) && std::find(opening.begin(), opening.end(), id) == opening.end())
                {
                    opening.push_back(id);
                }
            }
        }

        for (auto& source : closing)
        {
            Disconnect(source);
        }

        if (!opening.empty() && m_session != nullptr)
        {
            // Hands what arrives to the app. It holds the monitor weakly, so it never keeps it alive.
            m_pump.Start([weak = weak_from_this()](std::wstring const& endpointId, uint64_t timestamp, uint32_t const* words, uint8_t count)
            {
                if (auto monitor = weak.lock())
                {
                    monitor->Deliver(endpointId, timestamp, words, count);
                }
            });
        }

        for (auto const& id : opening)
        {
            if (m_session == nullptr)
            {
                break;
            }

            try
            {
                auto connection = m_session.CreateEndpointConnection(winrt::hstring{ id });

                if (connection == nullptr)
                {
                    continue;
                }

                Source source{};
                source.Connection = connection;
                auto cleanup = wil::scope_exit([&] { Disconnect(source); });
                auto const sharedId = std::make_shared<std::wstring const>(id);
                auto const raw = connection.try_as<IMidiEndpointConnectionRaw>();

                // The callback has to be set before the connection opens. If it can't be, WinRT
                // receives instead, so the source still records.
                if (raw && midiapp::UmpMessageFacts::Initialize())
                {
                    // The connection borrows the callback until RemoveMessagesReceivedCallback.
                    source.Callback = winrt::make<Receiver>(m_queue, sharedId);

                    if (auto const hr = raw->SetMessagesReceivedCallback(source.Callback.get()); SUCCEEDED(hr))
                    {
                        source.Raw = raw;
                    }
                    else
                    {
                        LOG_HR(hr);
                        source.Callback = nullptr;
                    }
                }

                if (!source.Raw)
                {
                    source.Token = connection.MessageReceived([queue = m_queue, sharedId](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
                    {
                        try
                        {
                            uint32_t words[4]{};
                            auto count = args.FillWords(words[0], words[1], words[2], words[3]);
                            if (count && count <= 4) { queue->Push(sharedId, args.Timestamp(), words, count); }
                        }
                        CATCH_LOG()
                    });
                }

                if (!connection.Open())
                {
                    continue;
                }

                std::scoped_lock guard{ m_lock };
                if (!m_closed && m_sources.emplace(id, source).second) { cleanup.release(); }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    void SourceMonitor::Disconnect(Source& source) noexcept
    {
        try
        {
            // Once this returns, no callback is running and none will start.
            if (source.Raw) { LOG_IF_FAILED(source.Raw->RemoveMessagesReceivedCallback()); }
            if (source.Token) { source.Connection.MessageReceived(source.Token); }
            if (source.Connection) { m_session.DisconnectEndpointConnection(source.Connection.ConnectionId()); }
        }
        CATCH_LOG()

        // The connection lets go of the callback when it closes, so the callback goes last.
        source.Raw = nullptr;
        source.Callback = nullptr;
        source.Connection = nullptr;
        source.Token = {};
    }

    void SourceMonitor::CloseAll() noexcept
    {
        std::map<std::wstring, Source> closing{};

        try
        {
            std::scoped_lock guard{ m_lock };
            m_closed = true;
            closing.swap(m_sources);
        }
        CATCH_LOG()

        for (auto& [id, source] : closing)
        {
            Disconnect(source);
        }

        // After the sources, so nothing pushes to the queue once the pump has gone.
        m_pump.Stop();
    }
}
