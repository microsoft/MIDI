// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The engine's output in the app: one Windows MIDI Services connection per endpoint, shared by
// every track that plays to it.
//
// Connections are opened by Prepare, off the engine's thread, because opening one can take tens
// of milliseconds. Send never opens anything and never blocks for long: a message for an endpoint
// that isn't open (unplugged, or not prepared yet) is counted and dropped, the same way a missing
// device stays silent until it's back.
//
// Messages go to the service through the SDK's COM extension, IMidiEndpointConnectionRaw, with no
// allocation per message. Send keeps each endpoint's messages until the timestamp changes, then
// sends the ones that share a timestamp in one call (UmpBatch.h). Flush sends what's still waiting.
// The engine flushes each time it lets go of its lock, and the app flushes after it sends now. When
// a connection doesn't offer the COM extension, its messages go one at a time through WinRT, as
// they did before.

#include <sal.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Devices.Midi2.h>

#include "PlaybackEngine.h"

namespace midisequencer
{
    class SessionEngineOutput final : public IEngineOutput
    {
    public:
        // How messages go to the service. One message per WinRT call is what Sequencer did before;
        // it's kept so the two can be measured against each other.
        enum class SendPath
        {
            BatchedRaw,
            OneMessageWinRt,
        };

        explicit SessionEngineOutput(
            _In_ winrt::Windows::Devices::Midi2::MidiSession const& session,
            _In_ SendPath path = SendPath::BatchedRaw);
        ~SessionEngineOutput();

        // Which endpoint device a name means on this PC. The app matches by name, the way MIDI
        // Glass and MIDI Patchbay do; the default uses the id saved in the sequence.
        void SetResolver(_In_ std::function<std::wstring(EndpointRef const&)> resolver);

        // Opens a connection to each endpoint not already open, and closes the ones no longer
        // needed. Call it off the engine's thread when the sequence's destinations change.
        void Prepare(_In_ std::vector<EndpointRef> const& endpoints);

        void CloseAll() noexcept;

        // The groups of each endpoint the sequencer doesn't play to, one bit each, chosen in
        // Studio setup. Keyed like the connections. A message for one of them is left out on
        // purpose, so it isn't counted as dropped.
        void SetGroupsOff(_In_ std::map<std::pair<std::wstring, std::wstring>, uint16_t> groupsOff);

        void Send(
            _In_ EndpointRef const& endpoint,
            _In_ uint64_t timestamp,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount) noexcept override;

        // Sends what Send is keeping. Cheap when nothing is waiting.
        void Flush() noexcept override;

        uint64_t DroppedCount() const noexcept { return m_dropped.load(); }

        // Calls made to the service, so a measurement can count them.
        uint64_t SendCalls() const noexcept { return m_sendCalls.load(); }

        // An explicit device control must not follow a saved alias to another prepared device.
        // Sends at once.
        void SendToResolvedEndpoint(_In_ EndpointRef const& endpoint, _In_ std::wstring const& expectedDeviceId,
            _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount);

    private:
        struct Destination;

        // Keyed by endpoint name and saved id together, which is what the engine passes. Lookups
        // use views of the two, so finding an endpoint copies no strings.
        using Key = std::pair<std::wstring, std::wstring>;

        struct KeyLess
        {
            using is_transparent = void;

            template <typename A, typename B>
            bool operator()(_In_ A const& a, _In_ B const& b) const noexcept
            {
                auto const first = std::wstring_view{ a.first }.compare(std::wstring_view{ b.first });
                return first != 0 ? first < 0 : std::wstring_view{ a.second } < std::wstring_view{ b.second };
            }
        };

        using DestinationMap = std::map<Key, std::shared_ptr<Destination>, KeyLess>;

        void SendCore(_In_ EndpointRef const& endpoint, _In_opt_ std::wstring const* expectedDeviceId,
            _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        std::wstring Resolve(_In_ EndpointRef const& endpoint) const;
        std::shared_ptr<Destination> OpenDestination(_In_ std::wstring const& deviceId);
        void CloseDestinations(_In_ DestinationMap const& closing) noexcept;

        winrt::Windows::Devices::Midi2::MidiSession m_session{ nullptr };
        SendPath m_path{ SendPath::BatchedRaw };
        std::function<std::wstring(EndpointRef const&)> m_resolver{};

        // Held only to read or replace what follows. Never held while sending.
        mutable std::mutex m_lock{};

        // Replaced whole by Prepare and CloseAll, never changed in place, so Send and Flush copy
        // the pointer and work without the lock. Null when nothing is open.
        std::shared_ptr<DestinationMap const> m_destinations{};
        std::map<Key, uint16_t, KeyLess> m_groupsOff{};

        // Set when Send keeps a message for later, so Flush has nothing to do when it's clear.
        std::atomic<bool> m_pending{ false };

        std::atomic<uint64_t> m_dropped{ 0 };
        std::atomic<uint64_t> m_sendCalls{ 0 };
    };
}
