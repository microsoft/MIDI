// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "OutputRouter.h"
#include "PanicMessages.h"
#include "StringResources.h"

namespace glass
{
    namespace
    {
        constexpr wchar_t SessionName[] = L"Windows MIDI Glass";

        constexpr uint32_t MaximumWordsPerUmp = 4;

        constexpr uint8_t GroupCount = 16;

        std::wstring LowerCopy(_In_ std::wstring value) noexcept
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });

            return value;
        }
    }

    // One per open endpoint. Registered as the raw received callback before the connection is
    // opened, so nothing can arrive before there is somewhere to put it.
    struct OutputRouter::ReceiveHub : winrt::implements<ReceiveHub, IMidiEndpointConnectionMessagesReceivedCallback>
    {
        OutputRouter* Owner{ nullptr };
        std::wstring EndpointDeviceId{};
        std::atomic<bool> Running{ false };

        STDMETHOD(MessagesReceived)(
            GUID sessionId,
            GUID connectionId,
            UINT64 timestamp,
            UINT32 wordCount,
            UINT32 const* messages) override
        {
            UNREFERENCED_PARAMETER(sessionId);
            UNREFERENCED_PARAMETER(connectionId);

            if (Owner != nullptr && messages != nullptr && wordCount > 0 &&
                Running.load(std::memory_order_relaxed))
            {
                Owner->OnMessagesReceived(EndpointDeviceId, timestamp, wordCount, messages);
            }

            return S_OK;
        }
    };

    OutputRouter& OutputRouter::Current() noexcept
    {
        // Deliberately never destroyed. Closing a layout hands its connections back on a
        // background thread, and that thread can still be running while the process is tearing
        // its statics down; a destroyed router touched from there would be a crash on exit.
        static auto* const instance = new OutputRouter{};

        return *instance;
    }

    _Use_decl_annotations_
    void OutputRouter::OnMessagesReceived(
        std::wstring const& endpointDeviceId,
        uint64_t timestamp,
        uint32_t wordCount,
        uint32_t const* words) noexcept
    {
        std::shared_ptr<std::vector<FeedbackHandler> const> handlers{};

        {
            std::shared_lock guard{ m_handlerLock };
            handlers = m_publishedHandlers;
        }

        if (handlers == nullptr)
        {
            return;
        }

        for (auto const& handler : *handlers)
        {
            try
            {
                handler(endpointDeviceId, timestamp, wordCount, words);
            }
            catch (...)
            {
            }
        }
    }

    void OutputRouter::PublishHandlersLocked() noexcept
    {
        try
        {
            auto published = std::make_shared<std::vector<FeedbackHandler>>();
            published->reserve(m_handlers.size());

            for (auto const& [ownerId, handler] : m_handlers)
            {
                UNREFERENCED_PARAMETER(ownerId);

                if (handler)
                {
                    published->push_back(handler);
                }
            }

            std::unique_lock guard{ m_handlerLock };
            m_publishedHandlers = std::move(published);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to publish the feedback handlers.")
    }

    _Use_decl_annotations_
    void OutputRouter::CloseEntry(midi2::MidiSession const& session, Entry& entry) noexcept
    {
        if (entry.Hub != nullptr)
        {
            entry.Hub->Running.store(false);
            entry.Hub->Owner = nullptr;
        }

        if (entry.Raw != nullptr)
        {
            LOG_IF_FAILED(entry.Raw->RemoveMessagesReceivedCallback());
        }

        try
        {
            if (entry.Connection != nullptr && session != nullptr)
            {
                session.DisconnectEndpointConnection(entry.Connection.ConnectionId());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to disconnect an endpoint connection.")

        entry.Hub = nullptr;
        entry.Raw = nullptr;
        entry.Connection = nullptr;
    }

    _Use_decl_annotations_
    bool OutputRouter::OpenEntry(midi2::MidiSession const& session, Entry& entry) noexcept
    {
        try
        {
            try
            {
                entry.Connection = session.CreateEndpointConnection(winrt::hstring{ entry.EndpointDeviceId });
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to create an endpoint connection.")

            if (entry.Connection == nullptr)
            {
                // An endpoint that went away between resolving and here is not an error. Its
                // controls stay quiet until it comes back.
                return false;
            }

            entry.Raw = entry.Connection.try_as<IMidiEndpointConnectionRaw>();

            if (entry.Raw == nullptr)
            {
                MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"This SDK has no raw send path for the endpoint.", entry.EndpointDeviceId.c_str());
                CloseEntry(session, entry);
                return false;
            }

            entry.MaximumWords = entry.Raw->GetSupportedMaxMidiWordsPerTransmission();

            if (entry.MaximumWords < MaximumWordsPerUmp)
            {
                CloseEntry(session, entry);
                return false;
            }

            auto hub = winrt::make_self<ReceiveHub>();
            hub->Owner = this;
            hub->EndpointDeviceId = entry.EndpointDeviceId;

            // The callback has to be in place before Open, or feedback that arrives during the
            // open is lost and the connection has to be torn down to add one.
            if (SUCCEEDED(entry.Raw->SetMessagesReceivedCallback(hub.get())))
            {
                entry.Hub = hub;
            }

            bool opened{ false };

            try
            {
                opened = entry.Connection.Open();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open an endpoint connection.")

            if (!opened)
            {
                CloseEntry(session, entry);
                return false;
            }

            if (entry.Hub != nullptr)
            {
                entry.Hub->Running.store(true);
            }

            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open an endpoint connection.")

        CloseEntry(session, entry);
        return false;
    }

    bool OutputRouter::Rebuild() noexcept
    {
        std::scoped_lock rebuildGuard{ m_rebuildLock };

        try
        {
            std::vector<Entry> closing{};
            std::map<std::wstring, uint16_t> opening{};
            midi2::MidiSession session{ nullptr };
            bool closeSession{ false };

            {
                std::scoped_lock guard{ m_lock };

                // What every owner between them wants, and the groups they drive there.
                std::map<std::wstring, uint16_t> wanted{};

                for (auto const& [ownerId, requests] : m_owners)
                {
                    UNREFERENCED_PARAMETER(ownerId);

                    for (auto const& request : requests)
                    {
                        if (request.EndpointDeviceId.empty())
                        {
                            continue;
                        }

                        wanted[LowerCopy(request.EndpointDeviceId)] |= request.GroupMask;
                    }
                }

                for (auto it = m_connections.begin(); it != m_connections.end();)
                {
                    if (wanted.find(it->first) == wanted.end())
                    {
                        closing.push_back(std::move(it->second));
                        it = m_connections.erase(it);
                    }
                    else
                    {
                        it->second.GroupMask = wanted[it->first];
                        ++it;
                    }
                }

                for (auto const& [id, groupMask] : wanted)
                {
                    if (m_connections.find(id) == m_connections.end())
                    {
                        opening.emplace(id, groupMask);
                    }
                }

                session = m_session;

                // Nothing left to drive, so the session goes too rather than holding the service
                // open for an app with no layout running.
                if (wanted.empty())
                {
                    m_session = nullptr;
                    closeSession = true;
                }
            }

            // Close what nothing wants any more, before opening anything, so a machine with one
            // single-client device can hand it from one layout to the next.
            for (auto& entry : closing)
            {
                CloseEntry(session, entry);
            }

            if (closeSession)
            {
                try
                {
                    if (session != nullptr)
                    {
                        session.Close();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to close the MIDI session.")

                return true;
            }

            if (opening.empty())
            {
                return true;
            }

            if (session == nullptr)
            {
                if (!midi2::MidiApi::EnsureServiceAvailable())
                {
                    MIDIAPP_LOG_INFO(L"The MIDI service is not available, so nothing can be sent.");
                    return false;
                }

                session = midi2::MidiSession::Create(SessionName);

                if (session == nullptr)
                {
                    MIDIAPP_LOG_INFO(L"A MIDI session could not be created.");
                    return false;
                }

                std::scoped_lock guard{ m_lock };
                m_session = session;
            }

            std::vector<Entry> opened{};

            for (auto const& [id, groupMask] : opening)
            {
                Entry entry{};
                entry.EndpointDeviceId = id;
                entry.GroupMask = groupMask;

                if (OpenEntry(session, entry))
                {
                    opened.push_back(std::move(entry));
                }
            }

            {
                std::scoped_lock guard{ m_lock };

                for (auto& entry : opened)
                {
                    auto id = entry.EndpointDeviceId;
                    m_connections.emplace(std::move(id), std::move(entry));
                }
            }

            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the open endpoint connections.")

        return false;
    }

    _Use_decl_annotations_
    bool OutputRouter::Open(
        std::wstring const& ownerId,
        std::vector<OutputRequest> const& requests,
        FeedbackHandler handler,
        std::vector<winrt::com_ptr<IMidiEndpointConnectionRaw>>& table) noexcept
    {
        try
        {
            table.clear();
            table.resize(requests.size());

            {
                std::scoped_lock guard{ m_lock };

                m_owners[ownerId] = requests;
                m_handlers[ownerId] = std::move(handler);

                PublishHandlersLocked();
            }

            auto const rebuilt = Rebuild();

            std::scoped_lock guard{ m_lock };

            for (size_t i = 0; i < requests.size(); ++i)
            {
                if (requests[i].EndpointDeviceId.empty())
                {
                    continue;
                }

                auto const it = m_connections.find(LowerCopy(requests[i].EndpointDeviceId));

                if (it != m_connections.end())
                {
                    table[i] = it->second.Raw;
                }
            }

            return rebuilt;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the outputs for a layout.")

        return false;
    }

    _Use_decl_annotations_
    void OutputRouter::Close(std::wstring const& ownerId) noexcept
    {
        {
            std::scoped_lock guard{ m_lock };

            m_owners.erase(ownerId);
            m_handlers.erase(ownerId);

            PublishHandlersLocked();
        }

        Rebuild();
    }

    void OutputRouter::Panic() noexcept
    {
        struct PanicTarget
        {
            winrt::com_ptr<IMidiEndpointConnectionRaw> Raw{ nullptr };
            uint32_t MaximumWords{ 0 };
            uint16_t GroupMask{ 0 };
        };

        std::vector<PanicTarget> targets{};

        try
        {
            std::scoped_lock guard{ m_lock };

            for (auto const& [id, entry] : m_connections)
            {
                UNREFERENCED_PARAMETER(id);

                if (entry.Raw != nullptr && entry.GroupMask != 0 && entry.MaximumWords > 0)
                {
                    targets.push_back(PanicTarget{ entry.Raw, entry.MaximumWords, entry.GroupMask });
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the connections to send a panic to.")

        std::array<uint32_t, PanicWordsPerChannel * PanicChannelCount> words{};

        for (auto const& target : targets)
        {
            for (uint8_t group = 0; group < GroupCount; group++)
            {
                if ((target.GroupMask & (1u << group)) == 0)
                {
                    continue;
                }

                auto const written = BuildPanicWordsForGroup(group, words);

                // Timestamp zero means send it now. A panic that waited its turn behind
                // scheduled messages would not be a panic.
                for (uint32_t position = 0; position < written;)
                {
                    auto const chunk = std::min(target.MaximumWords, written - position);

                    LOG_IF_FAILED(target.Raw->SendMidiMessagesRaw(0, chunk, words.data() + position));

                    position += chunk;
                }
            }
        }
    }

    _Use_decl_annotations_
    uint32_t OutputRouter::MaximumWordsPerSend(
        winrt::com_ptr<IMidiEndpointConnectionRaw> const& connection) const noexcept
    {
        if (connection == nullptr)
        {
            return 0;
        }

        std::scoped_lock guard{ m_lock };

        for (auto const& [id, entry] : m_connections)
        {
            UNREFERENCED_PARAMETER(id);

            if (entry.Raw == connection)
            {
                return entry.MaximumWords;
            }
        }

        return 0;
    }

    void OutputRouter::Shutdown() noexcept
    {
        {
            std::scoped_lock guard{ m_lock };

            m_owners.clear();
            m_handlers.clear();

            PublishHandlersLocked();
        }

        Rebuild();
    }
}
