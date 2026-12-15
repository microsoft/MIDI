// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

// Before any C++/WinRT header, so try_as works with the classic COM interfaces.
#include <unknwn.h>

#include "SessionEngineOutput.h"
#include "StudioSetup.h"
#include "UmpBatch.h"
#include "UmpMessageFacts.h"
#include "WindowsMidiServicesAppSdkComExtensions.h"

#include <algorithm>
#include <stdexcept>

namespace midi2 = winrt::Windows::Devices::Midi2;

namespace midisequencer
{
    // One open endpoint, and the messages waiting for it.
    struct SessionEngineOutput::Destination final : IUmpSink
    {
        midi2::MidiEndpointConnection Connection{ nullptr };

        // Null when the connection doesn't offer the COM extension. Then Batch is null too.
        winrt::com_ptr<IMidiEndpointConnectionRaw> Raw{};

        std::wstring DeviceId{};

        // Guards what follows and every call to the service, so the endpoint's messages leave in
        // the order they came and none leaves after it's closed. Nothing else is locked inside it.
        std::mutex Lock{};
        bool Closed{ false };
        std::unique_ptr<UmpBatcher> Batch{};

        bool SendWords(_In_ uint64_t timestamp, _In_ uint32_t wordCount,
            _In_reads_(wordCount) uint32_t const* words) noexcept override
        {
            return Raw != nullptr && SUCCEEDED(Raw->SendMidiMessagesRaw(timestamp, wordCount, words));
        }
    };

    namespace
    {
        // The SDK takes 684 words in a call today. Anything far beyond that is a mistake, and
        // would only waste memory.
        constexpr uint32_t LargestCallWords{ 4096 };

        // Does something to a batch, and adds the calls it made and the messages it dropped to the
        // totals. The destination's lock is held.
        template <typename Action>
        void Batched(_Inout_ UmpBatcher& batch, _Inout_ std::atomic<uint64_t>& calls,
            _Inout_ std::atomic<uint64_t>& dropped, _In_ Action&& action) noexcept
        {
            auto const callsBefore = batch.Calls();
            auto const droppedBefore = batch.Dropped();

            action(batch);

            calls += batch.Calls() - callsBefore;
            dropped += batch.Dropped() - droppedBefore;
        }

        // What ends a sound: a note off, a MIDI 1.0 note on at velocity 0, or all sound off, reset
        // all controllers or all notes off.
        bool EndsSound(_In_ uint32_t word0) noexcept
        {
            auto const type = (word0 >> 28) & 0xF;

            if (type != 0x2 && type != 0x4)
            {
                return false;
            }

            auto const status = (word0 >> 20) & 0xF;
            auto const index = (word0 >> 8) & 0x7F;

            return status == 0x8 || (type == 0x2 && status == 0x9 && (word0 & 0x7F) == 0) ||
                (status == 0xB && (index == 120 || index == 121 || index == 123));
        }
    }

    _Use_decl_annotations_
    SessionEngineOutput::SessionEngineOutput(midi2::MidiSession const& session, SendPath path) :
        m_session(session),
        m_path(path)
    {
    }

    SessionEngineOutput::~SessionEngineOutput()
    {
        CloseAll();
    }

    _Use_decl_annotations_
    void SessionEngineOutput::SetResolver(std::function<std::wstring(EndpointRef const&)> resolver)
    {
        std::scoped_lock guard{ m_lock };
        m_resolver = std::move(resolver);
    }

    _Use_decl_annotations_
    std::wstring SessionEngineOutput::Resolve(EndpointRef const& endpoint) const
    {
        return m_resolver ? m_resolver(endpoint) : endpoint.Id;
    }

    _Use_decl_annotations_
    void SessionEngineOutput::Prepare(std::vector<EndpointRef> const& endpoints)
    {
        DestinationMap keep{};
        std::vector<std::pair<Key, std::wstring>> open{};

        {
            std::scoped_lock guard{ m_lock };

            for (auto const& endpoint : endpoints)
            {
                std::pair<std::wstring_view, std::wstring_view> const key{ endpoint.Name, endpoint.Id };

                if (keep.contains(key))
                {
                    continue;
                }

                if (m_destinations != nullptr)
                {
                    if (auto const found = m_destinations->find(key); found != m_destinations->end())
                    {
                        keep.emplace(found->first, found->second);
                        continue;
                    }
                }

                if (std::none_of(open.begin(), open.end(), [&](auto const& opening)
                    {
                        return opening.first.first == endpoint.Name && opening.first.second == endpoint.Id;
                    }))
                {
                    open.emplace_back(Key{ endpoint.Name, endpoint.Id }, Resolve(endpoint));
                }
            }
        }

        // Opening happens without the lock, so Send carries on meanwhile.
        for (auto& [key, deviceId] : open)
        {
            if (deviceId.empty() || m_session == nullptr)
            {
                continue;
            }

            try
            {
                if (auto destination = OpenDestination(deviceId); destination != nullptr)
                {
                    keep.emplace(std::move(key), std::move(destination));
                }
            }
            catch (...)
            {
                // A device that can't be opened stays silent, like one that's unplugged.
            }
        }

        auto next = std::make_shared<DestinationMap const>(std::move(keep));
        DestinationMap closing{};

        {
            std::scoped_lock guard{ m_lock };

            if (m_destinations != nullptr)
            {
                for (auto const& [key, destination] : *m_destinations)
                {
                    if (!next->contains(key))
                    {
                        closing.emplace(key, destination);
                    }
                }
            }

            m_destinations = std::move(next);
        }

        CloseDestinations(closing);
    }

    _Use_decl_annotations_
    std::shared_ptr<SessionEngineOutput::Destination> SessionEngineOutput::OpenDestination(std::wstring const& deviceId)
    {
        auto const connection = m_session.CreateEndpointConnection(deviceId);

        if (connection == nullptr)
        {
            return nullptr;
        }

        auto destination = std::make_shared<Destination>();
        destination->Connection = connection;

        // The raw send needs the message sizes, because it doesn't check them itself. Without the
        // COM extension or the sizes, this connection sends through WinRT, one message per call.
        if (m_path == SendPath::BatchedRaw && midiapp::UmpMessageFacts::Initialize())
        {
            if (auto raw = connection.try_as<IMidiEndpointConnectionRaw>(); raw != nullptr)
            {
                auto const maxWords = raw->GetSupportedMaxMidiWordsPerTransmission();

                if (maxWords >= UmpBatcher::LargestMessageWords)
                {
                    destination->Batch = std::make_unique<UmpBatcher>(*destination, (std::min)(maxWords, LargestCallWords));
                    destination->Raw = std::move(raw);
                }
            }
        }

        auto opened = false;

        try
        {
            opened = connection.Open();
        }
        catch (...)
        {
        }

        if (!opened)
        {
            destination->Raw = nullptr;

            try
            {
                m_session.DisconnectEndpointConnection(connection.ConnectionId());
            }
            catch (...)
            {
            }

            return nullptr;
        }

        destination->DeviceId = connection.ConnectedEndpointDeviceId();
        return destination;
    }

    _Use_decl_annotations_
    void SessionEngineOutput::CloseDestinations(DestinationMap const& closing) noexcept
    {
        for (auto const& [key, destination] : closing)
        {
            midi2::MidiEndpointConnection connection{ nullptr };

            try
            {
                std::scoped_lock guard{ destination->Lock };

                // What's still waiting goes before the connection does.
                if (destination->Batch != nullptr && !destination->Closed)
                {
                    Batched(*destination->Batch, m_sendCalls, m_dropped, [](UmpBatcher& batch) { batch.Flush(); });
                }

                // Every COM reference goes before the connection is disconnected.
                destination->Closed = true;
                destination->Raw = nullptr;
                connection = std::exchange(destination->Connection, nullptr);
            }
            catch (...)
            {
            }

            if (connection == nullptr || m_session == nullptr)
            {
                continue;
            }

            try
            {
                m_session.DisconnectEndpointConnection(connection.ConnectionId());
            }
            catch (...)
            {
            }
        }
    }

    void SessionEngineOutput::CloseAll() noexcept
    {
        std::shared_ptr<DestinationMap const> closing{};

        try
        {
            std::scoped_lock guard{ m_lock };
            closing = std::exchange(m_destinations, nullptr);
        }
        catch (...)
        {
        }

        if (closing != nullptr)
        {
            CloseDestinations(*closing);
        }
    }

    _Use_decl_annotations_
    void SessionEngineOutput::SetGroupsOff(std::map<std::pair<std::wstring, std::wstring>, uint16_t> groupsOff)
    {
        std::map<Key, uint16_t, KeyLess> sorted(groupsOff.begin(), groupsOff.end());

        std::scoped_lock guard{ m_lock };
        m_groupsOff = std::move(sorted);
    }

    _Use_decl_annotations_
    void SessionEngineOutput::Send(EndpointRef const& endpoint, uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept
    {
        SendCore(endpoint, nullptr, timestamp, words, wordCount);
    }

    _Use_decl_annotations_
    void SessionEngineOutput::SendToResolvedEndpoint(EndpointRef const& endpoint, std::wstring const& expectedDeviceId,
        uint64_t timestamp, uint32_t const* words, uint8_t wordCount)
    {
        if (expectedDeviceId.empty()) { throw std::invalid_argument("A resolved output is required."); }
        SendCore(endpoint, &expectedDeviceId, timestamp, words, wordCount);
        Flush();
    }

    void SessionEngineOutput::Flush() noexcept
    {
        if (!m_pending.exchange(false))
        {
            return;
        }

        try
        {
            std::shared_ptr<DestinationMap const> destinations{};

            {
                std::scoped_lock guard{ m_lock };
                destinations = m_destinations;
            }

            if (destinations == nullptr)
            {
                return;
            }

            for (auto const& [key, destination] : *destinations)
            {
                std::scoped_lock destinationGuard{ destination->Lock };

                if (destination->Batch != nullptr && !destination->Closed && destination->Batch->HasPending())
                {
                    Batched(*destination->Batch, m_sendCalls, m_dropped, [](UmpBatcher& batch) { batch.Flush(); });
                }
            }
        }
        catch (...)
        {
            // Only a lock can throw here. What's waiting goes with the next flush.
            m_pending.store(true);
        }
    }

    _Use_decl_annotations_
    void SessionEngineOutput::SendCore(EndpointRef const& endpoint, std::wstring const* expectedDeviceId,
        uint64_t timestamp, uint32_t const* words, uint8_t wordCount) noexcept
    {
        try
        {
            if (words == nullptr || wordCount == 0 || wordCount > UmpBatcher::LargestMessageWords)
            {
                ++m_dropped;
                return;
            }

            std::shared_ptr<Destination> destination{};
            uint16_t groupsOff{ 0 };

            {
                std::pair<std::wstring_view, std::wstring_view> const key{ endpoint.Name, endpoint.Id };

                std::scoped_lock guard{ m_lock };

                if (m_destinations != nullptr)
                {
                    if (auto const found = m_destinations->find(key); found != m_destinations->end())
                    {
                        destination = found->second;
                    }
                }

                if (!m_groupsOff.empty())
                {
                    auto off = m_groupsOff.find(key);

                    if (off != m_groupsOff.end())
                    {
                        groupsOff = off->second;
                    }
                }
            }

            if (groupsOff != 0)
            {
                auto const group = MessageGroup(words[0]);

                // What ends a sound still gets through, so a note playing as its group is turned off
                // doesn't hang.
                if (group >= 0 && (groupsOff & (1u << group)) != 0 && !EndsSound(words[0]))
                {
                    return;
                }
            }

            if (destination == nullptr || (expectedDeviceId != nullptr &&
                ::CompareStringOrdinal(destination->DeviceId.c_str(), -1, expectedDeviceId->c_str(), -1, TRUE) != CSTR_EQUAL))
            {
                ++m_dropped;
                return;
            }

            std::scoped_lock guard{ destination->Lock };

            if (destination->Closed)
            {
                ++m_dropped;
                return;
            }

            if (destination->Batch != nullptr)
            {
                // The raw send doesn't check a message's size, so it's checked here. WinRT turned
                // down a message of the wrong size, and so does this.
                if (midiapp::UmpMessageFacts::WordCount(words[0]) != wordCount)
                {
                    ++m_dropped;
                    return;
                }

                Batched(*destination->Batch, m_sendCalls, m_dropped,
                    [&](UmpBatcher& batch) { batch.Add(timestamp, words, wordCount); });

                if (destination->Batch->HasPending())
                {
                    m_pending.store(true);
                }

                return;
            }

            midi2::MidiSendMessageResults result{};

            switch (wordCount)
            {
            case 1: result = destination->Connection.SendSingleMessageWords(timestamp, words[0]); break;
            case 2: result = destination->Connection.SendSingleMessageWords(timestamp, words[0], words[1]); break;
            case 3: result = destination->Connection.SendSingleMessageWords(timestamp, words[0], words[1], words[2]); break;
            default: result = destination->Connection.SendSingleMessageWords(timestamp, words[0], words[1], words[2], words[3]); break;
            }

            ++m_sendCalls;

            if (!midi2::MidiEndpointConnection::SendMessageSucceeded(result))
            {
                ++m_dropped;
            }
        }
        catch (...)
        {
            ++m_dropped;
        }
    }
}
