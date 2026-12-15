// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================


#pragma once

// Written by configuration calls and read by every socket, worker and watchdog thread, so each
// value is atomic. A reader may see a mix of old and new values while an update is applied, which
// is harmless: each one is used on its own.
struct MidiTransportSettings
{
    std::atomic<uint32_t> OutboundPingInterval{ MIDI_NETWORK_OUTBOUND_PING_INTERVAL_DEFAULT };
    std::atomic<uint32_t> InvitationPendingTimeout{ MIDI_NETWORK_INVITATION_PENDING_TIMEOUT_DEFAULT };
    std::atomic<uint16_t> MaxHostConnections{ MIDI_NETWORK_HOST_MAX_CONNECTIONS_DEFAULT };
    std::atomic<uint16_t> RetransmitBufferMaxCommandPacketCount{ MIDI_NETWORK_RETRANSMIT_BUFFER_PACKET_COUNT_DEFAULT };
    std::atomic<uint8_t> ForwardErrorCorrectionMaxCommandPacketCount{ MIDI_NETWORK_FEC_PACKET_COUNT_DEFAULT };
    std::atomic<uint32_t> DirectConnectionScanInterval{ MIDI_NETWORK_DIRECT_CONNECTION_SCAN_INTERVAL_DEFAULT };
};



// singleton
//
// Threading: every collection below is reachable from socket thread pool threads, the
// configuration manager, and the endpoint creator thread at the same time. m_stateLock guards
// all of them. No method may call into a host, client, or connection while holding it: those
// calls block on the network and re-enter this class (ending a session disassociates its
// endpoint), so holding the lock across them would both deadlock and let one wedged remote
// stall every other connection.
class TransportState
{

public:
    static TransportState& Current();

    // no copying
    TransportState(_In_ const TransportState&) = delete;
    TransportState& operator=(_In_ const TransportState&) = delete;

    MidiTransportSettings TransportSettings{ };

    // The configured machine-wide product instance id, or a machine-derived one if the
    // configuration did not supply it. Never empty.
    std::wstring GetEffectiveProductInstanceId();

    // The name this PC gives a remote host when a connection does not have one of its own. Never
    // empty.
    std::wstring GetEffectiveLocalEndpointName();


    wil::com_ptr<CMidi2NetworkMidiEndpointManager> GetEndpointManager();

    wil::com_ptr<CMidi2NetworkMidiConfigurationManager> GetConfigurationManager();

    // Stops everything that owns a socket or a worker thread, and leaves the managers alone.
    // Safe to call again: a second call finds nothing left to stop.
    HRESULT ShutdownHostsClientsAndConnections();

    // Stops what ShutdownHostsClientsAndConnections stops, then drops this class's references to
    // both managers. Called from both managers' Shutdown, in whichever order the service uses, so
    // it has to be safe to call twice. A manager calling this must hold its own reference for the
    // rest of its Shutdown, because the one released here may otherwise have been the last.
    HRESULT Shutdown();

    HRESULT ConstructEndpointManager();
    HRESULT ConstructConfigurationManager();

    // Lives as long as the transport. Shutdown drains its threadpool work.
    MidiNetworkNotificationSignal& NotificationSignal() { return m_notificationSignal; }

    std::vector<std::shared_ptr<MidiNetworkHost>> GetHosts();

    // Configured host entries, whether or not a host has been built from one. Held and handed
    // out by value, so no caller is ever reading a definition another thread is writing.
    HRESULT AddHostDefinition(_In_ MidiNetworkHostDefinition const& hostDefinition);
    std::vector<MidiNetworkHostDefinition> GetHostDefinitions();
    std::optional<MidiNetworkHostDefinition> GetHostDefinition(_In_ winrt::guid const& hostEntryIdentifier);

    // Changes a stored definition under the state lock. The update must not call into anything.
    HRESULT UpdateHostDefinition(
        _In_ winrt::guid const& hostEntryIdentifier,
        _In_ std::function<void(MidiNetworkHostDefinition&)> const& update);

    std::shared_ptr<MidiNetworkHost> GetHost(_In_ winrt::guid const& hostEntryIdentifier);

    // Detaches a host, and any pending definition sharing its entry identifier, from the state.
    // The host is returned rather than shut down here, because Shutdown blocks on the network
    // and re-enters this class, and the state lock must not be held across that. The caller owns
    // the returned host and must Shutdown() it. Returns nullptr when no live host matched;
    // removedPendingDefinition then says whether an entry was removed before it ever started.
    std::shared_ptr<MidiNetworkHost> RemoveHost(
        _In_ winrt::guid const& hostEntryIdentifier,
        _Out_ bool& removedPendingDefinition);

    // Used by the endpoint creator thread instead of AddHost, so a host cannot be registered
    // after its definition has been removed.
    bool AddHostIfStillPending(
        _In_ std::shared_ptr<MidiNetworkHost> host,
        _In_ winrt::guid const& hostEntryIdentifier);

    // The service instance name becomes both the DNS-SD instance and the virtual parent device
    // id, so two host entries cannot share one. Compared case-insensitively.
    bool IsHostServiceInstanceNameInUse(
        _In_ std::wstring const& serviceInstanceName,
        _In_ winrt::guid const& excludingEntryIdentifier);

    // A manually assigned port has to be free. Checked against the port each started host is
    // actually bound to, which is what catches a manual port colliding with one the system
    // handed out automatically, as well as against other entries which have asked for the same
    // number but have not started yet.
    bool IsHostPortInUse(
        _In_ std::wstring const& port,
        _In_ winrt::guid const& excludingEntryIdentifier);






    // Registers a client only if its definition is still pending, the same way
    // AddHostIfStillPending does for hosts. A client takes seconds to build - invitation,
    // reply, then endpoint creation - and the entry can be removed in that window. Losing
    // that race means the client is unreachable: enumerateClients is definition-driven, so
    // nothing would ever list it, and nothing would ever disconnect it, while it keeps a
    // socket and a live MIDI endpoint. Returns false in that case, and the caller must shut
    // the client down instead.
    bool AddClientIfStillPending(
        _In_ std::shared_ptr<MidiNetworkClient> client,
        _In_ winrt::guid const& clientEntryIdentifier);

    // Removes the live client AND the configured definition it was built from. enumerateClients
    // is definition-driven, so leaving the definition behind keeps reporting an entry the user
    // has already disconnected. Returns S_OK if either was found, E_NOTFOUND if neither was.
    // removedPendingDefinition says whether an entry which never connected was taken away. The
    // live client is handed back, not shut down: the caller must, outside the state lock.
    HRESULT RemoveClient(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _Out_ bool& removedPendingDefinition,
        _Out_ std::shared_ptr<MidiNetworkClient>& removedLiveClient);

    // Drops only the live client, keeping the definition. Used when reconnecting an entry: the
    // dead client object has to go, but the entry it was built from is still wanted.
    HRESULT RemoveLiveClient(_In_ winrt::guid const& clientConfigEntryIdentifier);

    std::vector<std::shared_ptr<MidiNetworkClient>> GetClients();

    std::shared_ptr<MidiNetworkClient> GetClient(_In_ winrt::guid const& clientEntryIdentifier);


    // Configured client entries, held and handed out by value like the host definitions
    HRESULT AddClientDefinition(_In_ MidiNetworkClientDefinition const& clientDefinition);
    std::vector<MidiNetworkClientDefinition> GetClientDefinitions();
    std::optional<MidiNetworkClientDefinition> GetClientDefinition(_In_ winrt::guid const& clientEntryIdentifier);

    HRESULT UpdateClientDefinition(
        _In_ winrt::guid const& clientEntryIdentifier,
        _In_ std::function<void(MidiNetworkClientDefinition&)> const& update);

    // Puts the entry back in front of the endpoint creator worker. Returns S_FALSE when no
    // definition remains, which is how a user-requested disconnect avoids being reconnected.
    HRESULT MarkClientDefinitionForReconnect(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // Nobody approved the invitation, or the host ended it with a Bye this client can do nothing
    // about. An advertised host is tried again while it advertises, which costs nothing while it
    // is absent. Nothing announces a direct host's return, so it is tried again after the direct
    // connection scan interval. Returns S_OK when it will be retried, S_FALSE when there is no
    // enabled entry.
    HRESULT MarkClientDefinitionForRetry(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _In_ uint32_t const errorCode);

    // Nobody answered the invitation at the address it went to, so the next attempt goes to the
    // remote's next address. True when that one hasn't been tried yet and can go at once.
    // Otherwise the entry is paced the way MarkClientDefinitionForRetry paces it.
    bool MarkClientDefinitionUnanswered(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // The client could not even start at the address it was given, so the next attempt goes to
    // the remote's next address
    HRESULT MarkClientDefinitionAddressUnreachable(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // The remote host said it was busy. Tried again, direct or advertised, once the delay passes.
    HRESULT MarkClientDefinitionForRetryAfter(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _In_ uint32_t const delayMilliseconds,
        _In_ uint32_t const errorCode);

    // The remote host refused the connection. Not tried again until the app asks.
    HRESULT MarkClientDefinitionFailed(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _In_ uint32_t const errorCode);

    // A session opened. The reason the last attempt failed no longer applies, and the address it
    // opened on is tried first next time.
    HRESULT MarkClientDefinitionSessionOpened(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // The remote host ended the session itself, saying the user ended it or it is powering down.
    // The entry stops, as Failed with this error code, until the app connects it again or, for an
    // advertised host, the host stops advertising and then advertises again.
    HRESULT MarkClientDefinitionEndedByRemote(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _In_ uint32_t const errorCode);

    // This PC is going to sleep, and ended the entry's session itself. Unlike a session the remote
    // ended, the entry goes back to Pending, so it is invited again once the PC is awake. Returns
    // S_OK only for an enabled entry which was live, so one the remote had already ended, or one
    // which had failed, stays as it was.
    HRESULT MarkClientDefinitionSuspendedForSystemPower(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // An advertised host appeared again. Puts back to Pending every entry it ended which
    // isAdvertisedAgain matches, and returns how many. isAdvertisedAgain runs under the state lock,
    // so it must not call back into this class.
    uint32_t RearmClientDefinitionsEndedByRemote(_In_ std::function<bool(MidiNetworkClientDefinition const&)> const& isAdvertisedAgain);

    // The app asking to connect an entry which is already configured: "it is available now, try
    // again". Returns S_FALSE when there is no such definition.
    HRESULT RearmClientDefinition(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // The remote host accepted, and the session was then declined because the remote already
    // has one with this PC: it is a client of the host blockingEntryIdentifier here, or this PC
    // is connected to it through the client entry blockingEntryIdentifier. The entry waits for
    // that session to end rather than retrying on a timer.
    HRESULT MarkClientDefinitionWaitingForSession(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _In_ winrt::guid const& blockingEntryIdentifier,
        _In_ bool const blockingEntryIsHost,
        _In_ std::wstring const& remoteEndpointName,
        _In_ std::wstring const& remoteProductInstanceId);

    // The session it was waiting for has ended
    HRESULT ClearClientDefinitionWaitingForSession(_In_ winrt::guid const& clientConfigEntryIdentifier);

    // So a session ending only wakes the endpoint creator worker when something waits for it
    bool AnyClientDefinitionWaitingForSession();

    // Set by the endpoint creator worker once an entry has been built, or once its definition has
    // been rejected. Every legal transition of MidiNetworkEntryState is one of these calls. A
    // client's invitation goes to remoteAddress, one of the remote's remoteAddressCount addresses.
    HRESULT MarkClientDefinitionLive(
        _In_ winrt::guid const& clientConfigEntryIdentifier,
        _In_ winrt::hstring const& remoteAddress,
        _In_ uint32_t const remoteAddressCount);
    HRESULT MarkHostDefinitionLive(_In_ winrt::guid const& hostConfigEntryIdentifier);
    HRESULT MarkHostDefinitionFailed(_In_ winrt::guid const& hostConfigEntryIdentifier);



    // these two sets of functions, and their related maps, work with the same
    // connection objects, just in different states
    //
    // A connection belongs to the host or client entry whose socket it arrived on, so it is found
    // by that entry's identifier as well as by the remote's address and port. One remote address
    // and port can be a client of a host here and a host for a client here at the same time, or a
    // client of two hosts here, and each of those is a separate connection.

    // these are for when the connection is associated with a UMP endpoint. Fails unless
    // connection is the one registered for that entry and remote.
    HRESULT AssociateMidiEndpointWithConnection(
        _In_ std::wstring endpointDeviceInterfaceId,
        _In_ winrt::guid const& configEntryIdentifier,
        _In_ winrt::Windows::Networking::HostName const& remoteHostName,
        _In_ winrt::hstring const& remotePort,
        _In_ MidiNetworkConnection const* connection);

    HRESULT DisassociateMidiEndpointFromConnection(
        _In_ std::wstring endpointDeviceInterfaceId);

    std::shared_ptr<MidiNetworkConnection> GetSessionConnection(
        _In_ std::wstring endpointDeviceInterfaceId);

    // An endpoint is visible to apps before its creation returns, so an app can open it before
    // any session has claimed it. Until then its connection is found by instance id.
    HRESULT RegisterEndpointBeingCreated(
        _In_ std::wstring const& deviceInstanceId,
        _In_ std::shared_ptr<MidiNetworkConnection> const& connection);

    void UnregisterEndpointBeingCreated(
        _In_ std::wstring const& deviceInstanceId,
        _In_ MidiNetworkConnection const* connection) noexcept;

    // these are for when the connection is first created. They also live through when they become UMP endpoints
    std::shared_ptr<MidiNetworkConnection> GetNetworkConnection(
        _In_ winrt::guid const& configEntryIdentifier,
        _In_ winrt::Windows::Networking::HostName const& remoteHostName,
        _In_ winrt::hstring const& remotePort);

    std::vector<std::shared_ptr<MidiNetworkConnection>> GetAllNetworkConnectionsForHost(_In_ winrt::guid const& hostEntryIdentifier);

    // The same set, typed. A host's connections are all host-role, and the approval and
    // enumeration paths need the host-only surface.
    std::vector<std::shared_ptr<MidiNetworkHostConnection>> GetHostConnectionsForHost(_In_ winrt::guid const& hostEntryIdentifier);

    std::vector<std::shared_ptr<MidiNetworkConnection>> GetAllNetworkConnectionsForClient(_In_ winrt::guid const& clientEntryIdentifier);

    size_t CountNetworkConnectionsForConfigIdentifier(_In_ winrt::guid const& configEntryIdentifier);

    // Removes and shuts down connections which have no session and have gone quiet. Safe to call
    // from any thread except a worker belonging to one of the connections being reclaimed.
    HRESULT ReapIdleNetworkConnections(_In_ winrt::guid const& configEntryIdentifier);

    HRESULT RemoveAllNetworkConnectionsForHost(_In_ winrt::guid const& hostEntryIdentifier);

    // Inserts only if nothing is mapped to this entry and remote yet, and returns whichever
    // connection ends up in the map. Datagrams from one remote can be dispatched on different
    // thread pool threads, so a separate exists-then-add would build duplicate connections for the
    // same peer. A live connection is never replaced. Returns nullptr, and inserts nothing, when
    // the entry already has maxConnectionsForEntry connections, so the count and the insert are
    // one decision.
    std::shared_ptr<MidiNetworkConnection> AddNetworkConnectionIfAbsent(
        _In_ winrt::Windows::Networking::HostName const& remoteHostName,
        _In_ winrt::hstring const& remotePort,
        _In_ std::shared_ptr<MidiNetworkConnection> connection,
        _In_ size_t const maxConnectionsForEntry = SIZE_MAX);

    // Removes the entry and hands the connection back WITHOUT shutting it down. Shutdown joins
    // worker threads, which must never happen on the socket receive callback. Only removes
    // expected, when given, so a caller can't take away a newer connection for the same remote.
    std::shared_ptr<MidiNetworkConnection> DetachNetworkConnection(
        _In_ winrt::guid const& configEntryIdentifier,
        _In_ winrt::Windows::Networking::HostName const& remoteHostName,
        _In_ winrt::hstring const& remotePort,
        _In_opt_ MidiNetworkConnection const* expected = nullptr);


private:
    TransportState();
    ~TransportState();

    wil::srwlock m_stateLock;

    wil::com_ptr<CMidi2NetworkMidiEndpointManager> m_endpointManager;
    wil::com_ptr<CMidi2NetworkMidiConfigurationManager> m_configurationManager;

    MidiNetworkNotificationSignal m_notificationSignal{ };

    std::vector<std::shared_ptr<MidiNetworkHost>> m_hosts{ };
    std::vector<std::shared_ptr<MidiNetworkClient>> m_clients{ };

    std::vector<MidiNetworkHostDefinition> m_hostDefinitions{ };
    std::vector<MidiNetworkClientDefinition> m_clientDefinitions{ };

    std::map<std::wstring, std::shared_ptr<MidiNetworkConnection>> m_sessionConnections{ };

    // keyed by normalized device instance id
    std::map<std::wstring, std::shared_ptr<MidiNetworkConnection>> m_endpointsBeingCreated{ };

    // Map of MidiNetworkConnections, keyed by CreateNetworkConnectionMapKey
    std::map<std::string, std::shared_ptr<MidiNetworkConnection>> m_networkConnections{ };

    // The owning host or client entry, then the remote address and port. Each entry has its own
    // socket, so this is also "which socket, and which remote on it".
    static std::string CreateNetworkConnectionMapKey(
        _In_ winrt::guid const& configEntryIdentifier,
        _In_ winrt::Windows::Networking::HostName const& remoteHostName,
        _In_ winrt::hstring const& remotePort)
    {
        return winrt::to_string(winrt::to_hstring(configEntryIdentifier) + L"|" + remoteHostName.CanonicalName() + L":" + remotePort);
    }

    // caller already holds m_stateLock exclusively
    std::vector<std::shared_ptr<MidiNetworkConnection>> DetachNetworkConnectionsForConfigIdentifier(_In_ winrt::guid const& configEntryIdentifier);

};