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
    struct SourceMonitor::Receiver : winrt::implements<Receiver, IMidiEndpointConnectionMessagesReceivedCallback>
    {
        Receiver(_In_ std::weak_ptr<SourceMonitor> owner, _In_ std::wstring id) :
            Owner(std::move(owner)), Id(std::move(id)) {}

        STDMETHOD(MessagesReceived)(_In_ GUID, _In_ GUID, _In_ UINT64 timestamp,
            _In_ UINT32 wordCount, _In_reads_(wordCount) UINT32 const* words) noexcept override
        {
            try
            {
                if (!words && wordCount) { return E_POINTER; }
                if (auto monitor = Owner.lock())
                {
                    if (!VisitSourcePackets({ words, wordCount }, [&](auto const* packet, uint8_t count)
                    {
                        monitor->Deliver(Id, timestamp, packet, count);
                    })) { return E_INVALIDARG; }
                }
                return S_OK;
            }
            CATCH_RETURN()
        }

    private:
        std::weak_ptr<SourceMonitor> Owner;
        std::wstring Id;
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
                auto const weak = weak_from_this();
                auto const raw = connection.try_as<IMidiEndpointConnectionRaw>();
                if (raw && midiapp::UmpMessageFacts::Initialize())
                {
                    // The connection borrows the callback until RemoveMessagesReceivedCallback.
                    source.Callback = winrt::make<Receiver>(weak, id);
                    winrt::check_hresult(raw->SetMessagesReceivedCallback(source.Callback.get()));
                    source.Raw = raw;
                }
                else
                {
                    source.Token = connection.MessageReceived([weak, id](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
                    {
                        try
                        {
                            if (auto monitor = weak.lock())
                            {
                                uint32_t words[4]{};
                                auto count = args.FillWords(words[0], words[1], words[2], words[3]);
                                if (count && count <= 4) { monitor->Deliver(id, args.Timestamp(), words, count); }
                            }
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
    void SourceMonitor::Disconnect(Source const& source) noexcept
    {
        try
        {
            if (source.Raw) { LOG_IF_FAILED(source.Raw->RemoveMessagesReceivedCallback()); }
            if (source.Token) { source.Connection.MessageReceived(source.Token); }
            m_session.DisconnectEndpointConnection(source.Connection.ConnectionId());
        }
        CATCH_LOG()
    }

    void SourceMonitor::CloseAll() noexcept
    {
        std::map<std::wstring, Source> closing{};

        {
            std::scoped_lock guard{ m_lock };
            m_closed = true;
            closing.swap(m_sources);
        }

        for (auto& [id, source] : closing)
        {
            Disconnect(source);
        }
    }
}
