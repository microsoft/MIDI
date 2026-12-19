// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The rules a MIDI-CI proxy follows for its Default Control Change Mapping profile: when it may
// say the profile is on, what an app's request to turn it on or off does, which messages are
// the proxy's own MIDI-CI traffic, and when a Bank Select or Program Change pauses the profile.
// Pure, so the unit tests compile it exactly as it ships.

#include "CapabilityInquiry.h"

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace midipatchbay
{
    // The first four bytes of the Default Control Change Mapping profile ID. The fifth is the
    // level.
    constexpr std::array<uint8_t, 4> DefaultControlChangeMappingPrefix{ 0x7E, 0x21, 0x00, 0x01 };

    struct CiProxyProfile
    {
        std::array<uint8_t, 5> Id{};

        // What the file says the profile starts as.
        bool Enabled{ false };
    };

    // The Default Control Change Mapping profile the file declares for the channel, or nothing.
    // A proxy declares no profile the file doesn't.
    std::optional<CiProxyProfile> DocumentProfile(
        _In_ std::shared_ptr<CiDescription const> const& description,
        _In_ uint8_t channel) noexcept;

    struct CiProxyClaim
    {
        // The proxy declared the profile. False when the file has none, or Windows can't manage
        // one.
        bool ProfileAdded{ false };

        // The file says the profile is on.
        bool DocumentEnabled{ false };

        // Both routes are there, nothing on them is muted or bypassed, and the mapping steps are
        // what they were when the profile was applied.
        bool RoutesReady{ false };

        // A Bank Select or Program Change picked another program.
        bool Paused{ false };

        // An app turned the profile off. Kept across restarts.
        bool RemoteOff{ false };

        // The person wants the profile on.
        bool Wanted{ false };

        // An app turned the profile on, which holds until it's turned off.
        bool RemoteOn{ false };
    };

    // The profile is on only when all of this holds.
    bool ShouldClaim(_In_ CiProxyClaim const& claim) noexcept;

    // What an app's request does. Turning on is accepted only when the profile could be on;
    // turning off always is. Returns whether to accept, and changes claim to match.
    bool AcceptRemoteRequest(_Inout_ CiProxyClaim& claim, _In_ bool turnOn) noexcept;

    // Drops MIDI-CI messages, the Universal SysEx with sub-ID 0x0D, so the proxy's own MIDI-CI
    // traffic never reaches the instrument and the instrument's never reaches apps through the
    // proxy. Remembers, for each group, whether the message in progress is being dropped.
    class CiSysExFilter
    {
    public:
        // false to drop.
        bool Pass(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

        void Reset() noexcept { m_dropping = {}; }

    private:
        std::array<bool, 16> m_dropping{};
    };

    enum class ProgramEvent : uint8_t
    {
        None,

        // Another program, or a bank, was picked.
        Paused,

        // The program the mapping was checked with was picked again, in the default bank.
        Confirmed,
    };

    // Watches what apps send the proxy on group 1 and the profile's channel for Bank Select and
    // Program Change.
    class ProgramPauseTracker
    {
    public:
        void Configure(_In_ uint8_t channel, _In_ std::optional<uint8_t> checkedProgram) noexcept;

        ProgramEvent Observe(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    private:
        uint8_t m_channel{ 0 };
        std::optional<uint8_t> m_checked{};

        // The bank the last Bank Select messages picked, unset until one does.
        std::optional<uint8_t> m_bankMsb{};
        std::optional<uint8_t> m_bankLsb{};
    };

    // What a proxy needs from its device's MIDI-CI responder. The app's is the Windows MIDI
    // Services responder; the tests use a fake.
    class CiProxyResponder
    {
    public:
        // Starts hearing apps' requests to turn the profile on or off. Called before anything
        // else, so no request is missed.
        virtual void ListenForRequests() noexcept = 0;

        // Windows can manage profiles for the app.
        virtual bool SupportsRequestHandling() noexcept = 0;

        // The profile at the channel address on the device's one function block.
        virtual bool AddProfile(_In_ uint8_t channel, _In_ std::array<uint8_t, 5> const& id, _In_ bool enabled) noexcept = 0;
        virtual bool SetProfileEnabled(_In_ uint8_t channel, _In_ std::array<uint8_t, 5> const& id, _In_ bool enabled) noexcept = 0;

        // Whether the responder answers MIDI-CI at all.
        virtual void SetResponding(_In_ bool responding) noexcept = 0;

    protected:
        ~CiProxyResponder() = default;
    };

    // What the patch says about a proxy now.
    struct CiProxyPlan
    {
        std::optional<CiProxyProfile> Profile{};
        uint8_t Channel{ 0 };
        bool Ready{ false };
        bool Wanted{ false };
        bool RemoteOff{ false };
        bool PauseOnOtherPrograms{ false };
    };

    enum class CiProxyStartResult : uint8_t
    {
        // The profile is declared, and on or off as the rules say.
        Managed,

        // The file declares no Default Control Change Mapping profile for the channel, so there's
        // nothing to manage.
        NoProfile,

        // Windows can't manage the profile: the responder doesn't take requests, or wouldn't add
        // it. The responder stays off and the proxy only carries messages.
        Unsupported,
    };

    // Keeps one proxy's profile in step with the rules. Thread safe: the decisions are made under
    // a lock of its own, which is never held while the responder is called, so a request from an
    // app is answered at once whatever the worker is doing.
    class CiProxyController
    {
    public:
        explicit CiProxyController(_In_ CiProxyPlan const& plan) noexcept;

        // On the worker, once the device is made. Listens for requests first, then adds the
        // profile, then turns the responder on.
        CiProxyStartResult Start(_In_ CiProxyResponder& responder) noexcept;

        // A new plan from the patch. RemoteOff is taken from it only when it changed since the
        // last plan, so an app's Off isn't undone by a plan that was made before it was saved.
        void Update(_In_ CiProxyPlan const& plan) noexcept;

        // On the responder's thread. Returns whether to accept. remoteOffChanged is set when
        // the app's Off was set or cleared, for the host to save.
        bool OnRemoteRequest(_In_ std::array<uint8_t, 5> const& id, _In_ bool turnOn, _Out_ bool& remoteOffChanged) noexcept;

        // On the receive thread. Ignored unless the plan pauses on other programs.
        void OnProgram(_In_ ProgramEvent event) noexcept;

        // The person applied the profile again from the Profile Builder.
        void Confirm() noexcept;

        // On the worker: turns the profile on or off to match the rules. true when it already
        // matched or the call worked.
        bool Sync(_In_ CiProxyResponder& responder) noexcept;

        // On the worker, before the device goes: turns the profile off and the responder off.
        void Withdraw(_In_ CiProxyResponder& responder) noexcept;

        // What the rules say now, and what the responder was last told.
        bool Claimed() const noexcept;
        std::optional<bool> Applied() const noexcept;
        CiProxyClaim Claim() const noexcept;

    private:
        mutable std::mutex m_lock{};
        CiProxyPlan m_plan{};
        CiProxyClaim m_claim{};
        bool m_started{ false };
        bool m_responding{ false };

        // Unknown after a call raced an app's request, so the next Sync says it again.
        std::optional<bool> m_applied{};

        // Counts the requests the responder made. A call that overlapped one can't know which
        // came last.
        uint64_t m_requests{ 0 };
    };
}
