// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include <windows.h>

#include "CiProxyRules.h"

#include <algorithm>

namespace midipatchbay
{
    namespace
    {
        constexpr uint8_t UniversalNonRealTime = 0x7E;
        constexpr uint8_t MidiCiSubId = 0x0D;

        constexpr uint8_t BankSelectMsb = 0;
        constexpr uint8_t BankSelectLsb = 32;

        constexpr uint8_t ControlChangeStatus = 0xB;
        constexpr uint8_t ProgramChangeStatus = 0xC;

        bool IsDefaultBank(_In_ std::optional<uint8_t> msb, _In_ std::optional<uint8_t> lsb) noexcept
        {
            return msb.value_or(0) == 0 && lsb.value_or(0) == 0;
        }
    }

    _Use_decl_annotations_
    std::optional<CiProxyProfile> DocumentProfile(std::shared_ptr<CiDescription const> const& description, uint8_t channel) noexcept
    {
        if (description == nullptr)
        {
            return std::nullopt;
        }

        for (auto const& profile : description->Profiles)
        {
            if (profile.Target != midiapp::ci::CiProfileTarget::Channel || profile.Channel != channel)
            {
                continue;
            }

            if (!std::equal(DefaultControlChangeMappingPrefix.begin(), DefaultControlChangeMappingPrefix.end(), profile.Id.begin()))
            {
                continue;
            }

            return CiProxyProfile{ profile.Id, profile.Enabled };
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool ShouldClaim(CiProxyClaim const& claim) noexcept
    {
        return claim.ProfileAdded &&
            claim.DocumentEnabled &&
            claim.RoutesReady &&
            !claim.Paused &&
            !claim.RemoteOff &&
            (claim.Wanted || claim.RemoteOn);
    }

    _Use_decl_annotations_
    bool AcceptRemoteRequest(CiProxyClaim& claim, bool turnOn) noexcept
    {
        if (!turnOn)
        {
            claim.RemoteOff = true;
            claim.RemoteOn = false;
            return true;
        }

        if (!claim.ProfileAdded || !claim.DocumentEnabled || !claim.RoutesReady || claim.Paused)
        {
            return false;
        }

        claim.RemoteOff = false;
        claim.RemoteOn = true;
        return true;
    }

    _Use_decl_annotations_
    bool CiSysExFilter::Pass(uint32_t const* words, uint8_t wordCount) noexcept
    {
        SysExPacket packet{};

        if (words == nullptr || !ReadSysExPacket(words, wordCount, packet))
        {
            return true;
        }

        auto& dropping = m_dropping[packet.Group & 0x0F];

        switch (packet.Status)
        {
        case SysExComplete:
        case SysExStart:
            // A first packet too short to say what it is goes through, and so does the rest of
            // its message.
            dropping = packet.ByteCount >= 3 &&
                packet.Bytes[0] == UniversalNonRealTime &&
                packet.Bytes[2] == MidiCiSubId;

            {
                auto const pass = !dropping;

                if (packet.Status == SysExComplete)
                {
                    dropping = false;
                }

                return pass;
            }

        case SysExContinue:
            return !dropping;

        case SysExEnd:
        default:
        {
            auto const pass = !dropping;
            dropping = false;
            return pass;
        }
        }
    }

    _Use_decl_annotations_
    void ProgramPauseTracker::Configure(uint8_t channel, std::optional<uint8_t> checkedProgram) noexcept
    {
        m_channel = static_cast<uint8_t>(channel & 0x0F);
        m_checked = checkedProgram;
        m_bankMsb.reset();
        m_bankLsb.reset();
    }

    _Use_decl_annotations_
    ProgramEvent ProgramPauseTracker::Observe(uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return ProgramEvent::None;
        }

        auto const word0 = words[0];
        auto const type = static_cast<uint8_t>(word0 >> 28);
        auto const group = static_cast<uint8_t>((word0 >> 24) & 0x0F);
        auto const status = static_cast<uint8_t>((word0 >> 20) & 0x0F);
        auto const channel = static_cast<uint8_t>((word0 >> 16) & 0x0F);

        // The proxy's one function block is on group 1.
        if (group != 0 || channel != m_channel)
        {
            return ProgramEvent::None;
        }

        if (type == 0x2)
        {
            auto const data1 = static_cast<uint8_t>((word0 >> 8) & 0x7F);
            auto const data2 = static_cast<uint8_t>(word0 & 0x7F);

            if (status == ControlChangeStatus && (data1 == BankSelectMsb || data1 == BankSelectLsb))
            {
                (data1 == BankSelectMsb ? m_bankMsb : m_bankLsb) = data2;
                return ProgramEvent::Paused;
            }

            if (status == ProgramChangeStatus)
            {
                return m_checked.has_value() && *m_checked == data1 && IsDefaultBank(m_bankMsb, m_bankLsb) ?
                    ProgramEvent::Confirmed : ProgramEvent::Paused;
            }

            return ProgramEvent::None;
        }

        if (type == 0x4 && wordCount >= 2)
        {
            auto const word1 = words[1];

            if (status == ControlChangeStatus)
            {
                auto const index = static_cast<uint8_t>((word0 >> 8) & 0x7F);

                if (index == BankSelectMsb || index == BankSelectLsb)
                {
                    (index == BankSelectMsb ? m_bankMsb : m_bankLsb) = static_cast<uint8_t>(word1 >> 25);
                    return ProgramEvent::Paused;
                }

                return ProgramEvent::None;
            }

            if (status == ProgramChangeStatus)
            {
                auto const program = static_cast<uint8_t>((word1 >> 24) & 0x7F);

                if ((word0 & 0x01) != 0)
                {
                    m_bankMsb = static_cast<uint8_t>((word1 >> 8) & 0x7F);
                    m_bankLsb = static_cast<uint8_t>(word1 & 0x7F);
                }

                return m_checked.has_value() && *m_checked == program && IsDefaultBank(m_bankMsb, m_bankLsb) ?
                    ProgramEvent::Confirmed : ProgramEvent::Paused;
            }
        }

        return ProgramEvent::None;
    }

    namespace
    {
        CiProxyClaim ClaimFor(_In_ CiProxyPlan const& plan) noexcept
        {
            CiProxyClaim claim{};
            claim.DocumentEnabled = plan.Profile.has_value() && plan.Profile->Enabled;
            claim.RoutesReady = plan.Ready;
            claim.Wanted = plan.Wanted;
            claim.RemoteOff = plan.RemoteOff;
            return claim;
        }

        bool SameProfile(_In_ std::array<uint8_t, 5> const& requested, _In_ std::array<uint8_t, 5> const& declared) noexcept
        {
            // An app may ask for a standard profile at another level. It's still this one.
            return std::equal(requested.begin(), requested.begin() + 4, declared.begin());
        }
    }

    _Use_decl_annotations_
    CiProxyController::CiProxyController(CiProxyPlan const& plan) noexcept :
        m_plan{ plan },
        m_claim{ ClaimFor(plan) }
    {
    }

    _Use_decl_annotations_
    CiProxyStartResult CiProxyController::Start(CiProxyResponder& responder) noexcept
    {
        responder.ListenForRequests();

        if (!responder.SupportsRequestHandling())
        {
            return CiProxyStartResult::Unsupported;
        }

        std::optional<CiProxyProfile> profile{};
        uint8_t channel{ 0 };
        bool enabled{ false };

        {
            std::scoped_lock guard{ m_lock };
            profile = m_plan.Profile;
            channel = m_plan.Channel;

            if (profile.has_value())
            {
                m_claim.ProfileAdded = true;
                enabled = ShouldClaim(m_claim);
            }
        }

        if (profile.has_value() && !responder.AddProfile(channel, profile->Id, enabled))
        {
            std::scoped_lock guard{ m_lock };
            m_claim.ProfileAdded = false;
            return CiProxyStartResult::Unsupported;
        }

        {
            std::scoped_lock guard{ m_lock };
            m_started = true;
            m_applied = profile.has_value() ? std::optional<bool>{ enabled } : std::nullopt;
        }

        // Last, so no app asks before the profile is there.
        responder.SetResponding(true);

        {
            std::scoped_lock guard{ m_lock };
            m_responding = true;
        }

        return profile.has_value() ? CiProxyStartResult::Managed : CiProxyStartResult::NoProfile;
    }

    _Use_decl_annotations_
    void CiProxyController::Update(CiProxyPlan const& plan) noexcept
    {
        std::scoped_lock guard{ m_lock };

        m_claim.DocumentEnabled = plan.Profile.has_value() && plan.Profile->Enabled;
        m_claim.RoutesReady = plan.Ready;
        m_claim.Wanted = plan.Wanted;

        if (plan.RemoteOff != m_plan.RemoteOff)
        {
            m_claim.RemoteOff = plan.RemoteOff;

            if (plan.RemoteOff)
            {
                m_claim.RemoteOn = false;
            }
        }

        if (!plan.PauseOnOtherPrograms)
        {
            m_claim.Paused = false;
        }

        m_plan = plan;
    }

    _Use_decl_annotations_
    bool CiProxyController::OnRemoteRequest(std::array<uint8_t, 5> const& id, bool turnOn, bool& remoteOffChanged) noexcept
    {
        remoteOffChanged = false;

        std::scoped_lock guard{ m_lock };

        if (!m_plan.Profile.has_value() || !SameProfile(id, m_plan.Profile->Id))
        {
            return true;
        }

        auto const before = m_claim.RemoteOff;

        if (!AcceptRemoteRequest(m_claim, turnOn))
        {
            return false;
        }

        // The responder makes the change itself once it's accepted.
        m_applied = turnOn;
        m_requests++;

        remoteOffChanged = before != m_claim.RemoteOff;
        return true;
    }

    _Use_decl_annotations_
    void CiProxyController::OnProgram(ProgramEvent event) noexcept
    {
        std::scoped_lock guard{ m_lock };

        if (!m_plan.PauseOnOtherPrograms || event == ProgramEvent::None)
        {
            return;
        }

        m_claim.Paused = event == ProgramEvent::Paused;
    }

    void CiProxyController::Confirm() noexcept
    {
        std::scoped_lock guard{ m_lock };
        m_claim.Paused = false;
    }

    _Use_decl_annotations_
    bool CiProxyController::Sync(CiProxyResponder& responder) noexcept
    {
        bool desired{ false };
        uint64_t requests{ 0 };
        uint8_t channel{ 0 };
        std::array<uint8_t, 5> id{};

        {
            std::scoped_lock guard{ m_lock };

            if (!m_started || !m_claim.ProfileAdded || !m_plan.Profile.has_value())
            {
                return true;
            }

            desired = ShouldClaim(m_claim);

            if (m_applied == desired)
            {
                return true;
            }

            requests = m_requests;
            channel = m_plan.Channel;
            id = m_plan.Profile->Id;
        }

        auto const worked = responder.SetProfileEnabled(channel, id, desired);

        std::scoped_lock guard{ m_lock };

        if (worked && m_requests == requests)
        {
            m_applied = desired;
        }
        else
        {
            m_applied.reset();
        }

        return worked;
    }

    _Use_decl_annotations_
    void CiProxyController::Withdraw(CiProxyResponder& responder) noexcept
    {
        bool turnOff{ false };
        bool responding{ false };
        uint8_t channel{ 0 };
        std::array<uint8_t, 5> id{};

        {
            std::scoped_lock guard{ m_lock };

            turnOff = m_started && m_claim.ProfileAdded && m_plan.Profile.has_value() && m_applied != false;
            responding = m_responding;
            m_started = false;

            if (m_plan.Profile.has_value())
            {
                channel = m_plan.Channel;
                id = m_plan.Profile->Id;
            }
        }

        if (turnOff)
        {
            (void)responder.SetProfileEnabled(channel, id, false);
        }

        if (responding)
        {
            responder.SetResponding(false);
        }

        std::scoped_lock guard{ m_lock };
        m_applied = false;
        m_responding = false;
    }

    bool CiProxyController::Claimed() const noexcept
    {
        std::scoped_lock guard{ m_lock };
        return ShouldClaim(m_claim);
    }

    std::optional<bool> CiProxyController::Applied() const noexcept
    {
        std::scoped_lock guard{ m_lock };
        return m_applied;
    }

    CiProxyClaim CiProxyController::Claim() const noexcept
    {
        std::scoped_lock guard{ m_lock };
        return m_claim;
    }
}
