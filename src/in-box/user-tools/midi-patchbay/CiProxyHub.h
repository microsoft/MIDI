// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI-CI proxies in the patches that route: for each, a virtual device that apps use in
// place of an instrument, made with the Windows MIDI Services Virtual Device API and answering
// MIDI-CI with Microsoft's identity as the Windows MIDI Patchbay MIDI-CI proxy.
//
// Each proxy is an endpoint as far as the routing engine is concerned, the same way an OSC
// connection is: IMidiEndpointConnectionRaw. What apps send the device goes to the engine, and
// what the engine sends goes to the apps. MIDI-CI messages are dropped both ways, so the proxy's
// own MIDI-CI never reaches the instrument and the instrument's never reaches apps through it.
//
// The device declares the Default Control Change Mapping profile when the proxy's file does, and
// turns it on only as CiProxyController says. Its own thread makes the device, tells the
// responder what changed, and takes the device away, so nothing here blocks the engine's
// threads or the service's.

#include "RouteGraph.h"

#include <functional>

namespace midipatchbay
{
    // Stands for the patch's key and the node's id, without regard to case.
    std::wstring CiProxyProductInstanceId(_In_ std::wstring_view deviceId);

    class CiProxyHub
    {
    public:
        static CiProxyHub& Current() noexcept;

        ~CiProxyHub() noexcept;

        // Windows has the version of the MIDI-CI API that manages profiles. A proxy still finds
        // out when it starts whether Windows can.
        static bool ContractPresent() noexcept;

        // ContractPresent, and no proxy has found that Windows can't manage its profile.
        bool ManagedProfilesAvailable() const noexcept;

        // Called once, from a proxy's own thread, when a proxy finds Windows can't manage its
        // profile. Must not block, and must never call Configure or Shutdown synchronously: a
        // proxy can't wait for its own thread to finish. Post the work to another thread.
        using UnavailableHandler = std::function<void()>;
        void OnUnavailable(_In_ UnavailableHandler handler) noexcept;

        // Called when an app turns a proxy's profile off, or on again, so the patch keeps it.
        // From the service's thread. Must not block, and must never call Configure or Shutdown
        // synchronously. Post the work to another thread.
        using RemoteOffHandler = std::function<void(_In_ std::wstring const& deviceId, _In_ bool remoteOff)>;
        void OnRemoteOffChanged(_In_ RemoteOffHandler handler) noexcept;

        // The proxies in every patch that routes. Makes what's new, changes what changed, and
        // takes away what's gone. Waits for proxies that are taken away to finish.
        void Configure(_In_ std::vector<RouteCiProxy> const& proxies) noexcept;

        // A proxy as the routing engine opens a device. Null when it isn't configured.
        winrt::com_ptr<IMidiEndpointConnectionRaw> Endpoint(_In_ std::wstring const& deviceId) noexcept;

        // The person applied the proxy's profile again: a Program Change pause ends.
        void Confirm(_In_ std::wstring const& deviceId) noexcept;

        // Takes every proxy away.
        void Shutdown() noexcept;

    private:
        CiProxyHub() noexcept = default;

        class Proxy;

        void ReportUnavailable() noexcept;
        void ReportRemoteOff(_In_ std::wstring const& deviceId, _In_ bool remoteOff) noexcept;

        mutable std::mutex m_lock{};
        std::map<std::wstring, winrt::com_ptr<Proxy>> m_proxies{};

        std::atomic<bool> m_unavailable{ false };

        std::mutex m_handlerLock{};
        UnavailableHandler m_onUnavailable{};
        RemoteOffHandler m_onRemoteOff{};
    };
}
