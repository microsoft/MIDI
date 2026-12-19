// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "CiProxyTests.h"

#include "CiProxyRules.h"

#include <string>
#include <vector>

using namespace midipatchbay;

namespace
{
    constexpr std::array<uint8_t, 5> MappingProfile{ 0x7E, 0x21, 0x00, 0x01, 0x01 };
    constexpr std::array<uint8_t, 5> OtherProfile{ 0x7E, 0x22, 0x00, 0x01, 0x01 };

    // Writes down what it's told, in order.
    class FakeResponder final : public CiProxyResponder
    {
    public:
        bool Supports{ true };
        bool Adds{ true };
        bool Sets{ true };

        std::vector<std::wstring> Calls{};
        std::optional<bool> Enabled{};
        bool Responding{ false };

        void ListenForRequests() noexcept override { Calls.push_back(L"listen"); }

        bool SupportsRequestHandling() noexcept override { return Supports; }

        bool AddProfile(uint8_t channel, std::array<uint8_t, 5> const& id, bool enabled) noexcept override
        {
            Calls.push_back(std::wstring{ L"add " } + std::to_wstring(channel) + (enabled ? L" on" : L" off"));

            if (Adds && id == MappingProfile)
            {
                Enabled = enabled;
                return true;
            }

            return false;
        }

        bool SetProfileEnabled(uint8_t channel, std::array<uint8_t, 5> const&, bool enabled) noexcept override
        {
            Calls.push_back(std::wstring{ L"set " } + std::to_wstring(channel) + (enabled ? L" on" : L" off"));

            if (Sets)
            {
                Enabled = enabled;
            }

            return Sets;
        }

        void SetResponding(bool responding) noexcept override
        {
            Calls.push_back(responding ? L"respond" : L"silent");
            Responding = responding;
        }
    };

    CiProxyPlan ReadyPlan()
    {
        CiProxyPlan plan{};
        plan.Profile = CiProxyProfile{ MappingProfile, true };
        plan.Channel = 3;
        plan.Ready = true;
        plan.Wanted = true;
        return plan;
    }

    CiProxyClaim FullClaim()
    {
        CiProxyClaim claim{};
        claim.ProfileAdded = true;
        claim.DocumentEnabled = true;
        claim.RoutesReady = true;
        claim.Wanted = true;
        return claim;
    }

    // A MIDI 1.0 channel voice message on group 1.
    uint32_t Midi1(uint8_t status, uint8_t channel, uint8_t data1, uint8_t data2 = 0)
    {
        return 0x20000000u | (static_cast<uint32_t>(status) << 20) | (static_cast<uint32_t>(channel) << 16) |
            (static_cast<uint32_t>(data1) << 8) | data2;
    }

    // A 7-bit SysEx packet on group 1.
    std::array<uint32_t, 2> SysEx(uint8_t status, std::vector<uint8_t> const& bytes)
    {
        std::array<uint8_t, 6> data{};
        std::copy(bytes.begin(), bytes.end(), data.begin());

        return {
            0x30000000u | (static_cast<uint32_t>(status) << 20) | (static_cast<uint32_t>(bytes.size()) << 16) |
                (static_cast<uint32_t>(data[0]) << 8) | data[1],
            (static_cast<uint32_t>(data[2]) << 24) | (static_cast<uint32_t>(data[3]) << 16) |
                (static_cast<uint32_t>(data[4]) << 8) | data[5] };
    }

    bool Pass(CiSysExFilter& filter, std::array<uint32_t, 2> const& words)
    {
        return filter.Pass(words.data(), 2);
    }
}

void CiProxyTests::TheProfileIsOnOnlyWhenEveryRuleHolds()
{
    VERIFY_IS_TRUE(ShouldClaim(FullClaim()));

    auto claim = FullClaim();
    claim.ProfileAdded = false;
    VERIFY_IS_FALSE(ShouldClaim(claim));

    claim = FullClaim();
    claim.DocumentEnabled = false;
    VERIFY_IS_FALSE(ShouldClaim(claim));

    claim = FullClaim();
    claim.RoutesReady = false;
    VERIFY_IS_FALSE(ShouldClaim(claim));

    claim = FullClaim();
    claim.Paused = true;
    VERIFY_IS_FALSE(ShouldClaim(claim));

    claim = FullClaim();
    claim.RemoteOff = true;
    VERIFY_IS_FALSE(ShouldClaim(claim));

    // Not wanted locally, but an app asked for it.
    claim = FullClaim();
    claim.Wanted = false;
    VERIFY_IS_FALSE(ShouldClaim(claim));
    claim.RemoteOn = true;
    VERIFY_IS_TRUE(ShouldClaim(claim));
}

void CiProxyTests::AnAppCanAlwaysTurnTheProfileOff()
{
    auto claim = FullClaim();
    VERIFY_IS_TRUE(AcceptRemoteRequest(claim, false));
    VERIFY_IS_TRUE(claim.RemoteOff);
    VERIFY_IS_FALSE(ShouldClaim(claim));

    // On again clears it.
    VERIFY_IS_TRUE(AcceptRemoteRequest(claim, true));
    VERIFY_IS_FALSE(claim.RemoteOff);
    VERIFY_IS_TRUE(claim.RemoteOn);
    VERIFY_IS_TRUE(ShouldClaim(claim));

    // On is refused while the mapping can't work.
    for (auto const which : { 0, 1, 2, 3 })
    {
        auto blocked = FullClaim();
        blocked.RemoteOff = true;

        switch (which)
        {
        case 0: blocked.ProfileAdded = false; break;
        case 1: blocked.DocumentEnabled = false; break;
        case 2: blocked.RoutesReady = false; break;
        default: blocked.Paused = true; break;
        }

        VERIFY_IS_FALSE(AcceptRemoteRequest(blocked, true));
        VERIFY_IS_TRUE(blocked.RemoteOff);
        VERIFY_IS_TRUE(AcceptRemoteRequest(blocked, false));
    }
}

void CiProxyTests::OnlyTheDocumentsMappingProfileIsDeclared()
{
    VERIFY_IS_FALSE(DocumentProfile(nullptr, 0).has_value());

    auto description = std::make_shared<CiDescription>();

    midiapp::ci::CiProfile other{};
    other.Target = midiapp::ci::CiProfileTarget::Channel;
    other.Channel = 3;
    other.Id = OtherProfile;
    other.Enabled = true;
    description->Profiles.push_back(other);

    midiapp::ci::CiProfile wrongChannel{};
    wrongChannel.Target = midiapp::ci::CiProfileTarget::Channel;
    wrongChannel.Channel = 4;
    wrongChannel.Id = MappingProfile;
    description->Profiles.push_back(wrongChannel);

    VERIFY_IS_FALSE(DocumentProfile(description, 3).has_value());

    midiapp::ci::CiProfile mapping{};
    mapping.Target = midiapp::ci::CiProfileTarget::Channel;
    mapping.Channel = 3;
    mapping.Id = { 0x7E, 0x21, 0x00, 0x01, 0x02 };
    mapping.Enabled = true;
    description->Profiles.push_back(mapping);

    auto const found = DocumentProfile(description, 3);
    VERIFY_IS_TRUE(found.has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, found->Id[4]);
    VERIFY_IS_TRUE(found->Enabled);
}

void CiProxyTests::StartListensThenAddsThenResponds()
{
    FakeResponder responder{};
    CiProxyController controller{ ReadyPlan() };

    VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Managed);

    std::vector<std::wstring> const expected{ L"listen", L"add 3 on", L"respond" };
    VERIFY_IS_TRUE(responder.Calls == expected);
    VERIFY_IS_TRUE(controller.Claimed());
    VERIFY_IS_TRUE(controller.Applied() == std::optional<bool>{ true });

    // Nothing more to say.
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_ARE_EQUAL(expected.size(), responder.Calls.size());

    // Not wanted: declared, but off.
    FakeResponder second{};
    auto plan = ReadyPlan();
    plan.Wanted = false;
    CiProxyController unwanted{ plan };
    VERIFY_IS_TRUE(unwanted.Start(second) == CiProxyStartResult::Managed);
    VERIFY_IS_TRUE(second.Enabled == std::optional<bool>{ false });

    // No profile in the file: nothing declared, but the responder still answers Discovery.
    FakeResponder third{};
    plan = ReadyPlan();
    plan.Profile.reset();
    CiProxyController none{ plan };
    VERIFY_IS_TRUE(none.Start(third) == CiProxyStartResult::NoProfile);
    std::vector<std::wstring> const plain{ L"listen", L"respond" };
    VERIFY_IS_TRUE(third.Calls == plain);
}

void CiProxyTests::NoProfileIsClaimedWhenWindowsCantManageIt()
{
    {
        FakeResponder responder{};
        responder.Supports = false;
        CiProxyController controller{ ReadyPlan() };

        VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Unsupported);
        std::vector<std::wstring> const expected{ L"listen" };
        VERIFY_IS_TRUE(responder.Calls == expected);
        VERIFY_IS_FALSE(responder.Responding);
    }

    {
        FakeResponder responder{};
        responder.Adds = false;
        CiProxyController controller{ ReadyPlan() };

        VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Unsupported);
        VERIFY_IS_FALSE(responder.Responding);
        VERIFY_IS_FALSE(responder.Enabled.has_value());
        VERIFY_IS_FALSE(controller.Claimed());

        // Later work doesn't try again.
        VERIFY_IS_TRUE(controller.Sync(responder));
        std::vector<std::wstring> const expected{ L"listen", L"add 3 on" };
        VERIFY_IS_TRUE(responder.Calls == expected);
    }
}

void CiProxyTests::BypassingOrChangingTheRoutesWithdrawsTheProfile()
{
    FakeResponder responder{};
    CiProxyController controller{ ReadyPlan() };
    VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Managed);

    // A step bypassed, a line muted, or a mapping step edited all make the plan not ready.
    auto plan = ReadyPlan();
    plan.Ready = false;
    controller.Update(plan);
    VERIFY_IS_FALSE(controller.Claimed());
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_IS_TRUE(responder.Enabled == std::optional<bool>{ false });

    // An app can't turn it back on meanwhile.
    bool changed{ false };
    VERIFY_IS_FALSE(controller.OnRemoteRequest(MappingProfile, true, changed));
    VERIFY_IS_FALSE(changed);

    // Back as applied.
    controller.Update(ReadyPlan());
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_IS_TRUE(responder.Enabled == std::optional<bool>{ true });

    // The file turned the profile off.
    plan = ReadyPlan();
    plan.Profile->Enabled = false;
    controller.Update(plan);
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_IS_TRUE(responder.Enabled == std::optional<bool>{ false });
}

void CiProxyTests::WithdrawTurnsTheProfileAndTheResponderOff()
{
    FakeResponder responder{};
    CiProxyController controller{ ReadyPlan() };
    VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Managed);

    controller.Withdraw(responder);
    VERIFY_IS_TRUE(responder.Enabled == std::optional<bool>{ false });
    VERIFY_IS_FALSE(responder.Responding);
    VERIFY_IS_TRUE(responder.Calls.back() == L"silent");

    // After it's withdrawn nothing turns it back on.
    auto const count = responder.Calls.size();
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_ARE_EQUAL(count, responder.Calls.size());

    // A profile already off isn't turned off again.
    FakeResponder off{};
    auto plan = ReadyPlan();
    plan.Wanted = false;
    CiProxyController unwanted{ plan };
    VERIFY_IS_TRUE(unwanted.Start(off) == CiProxyStartResult::Managed);
    unwanted.Withdraw(off);
    std::vector<std::wstring> const expected{ L"listen", L"add 3 off", L"respond", L"silent" };
    VERIFY_IS_TRUE(off.Calls == expected);
}

void CiProxyTests::AnAppsOffSurvivesARestart()
{
    FakeResponder responder{};
    CiProxyController controller{ ReadyPlan() };
    VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Managed);

    bool changed{ false };

    // Another profile isn't this proxy's business.
    VERIFY_IS_TRUE(controller.OnRemoteRequest(OtherProfile, false, changed));
    VERIFY_IS_FALSE(changed);
    VERIFY_IS_TRUE(controller.Claimed());

    // An app asks at another level: it's still this profile.
    auto otherLevel = MappingProfile;
    otherLevel[4] = 0x02;
    VERIFY_IS_TRUE(controller.OnRemoteRequest(otherLevel, false, changed));
    VERIFY_IS_TRUE(changed);
    VERIFY_IS_FALSE(controller.Claimed());
    VERIFY_IS_TRUE(controller.Claim().RemoteOff);

    // The responder made the change itself, so there's nothing to send.
    auto const count = responder.Calls.size();
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_ARE_EQUAL(count, responder.Calls.size());

    // A plan made before the host saved the Off still says false. That doesn't undo it.
    controller.Update(ReadyPlan());
    VERIFY_IS_FALSE(controller.Claimed());

    // The route restarts, and the saved patch now says the app turned it off.
    controller.Withdraw(responder);

    auto saved = ReadyPlan();
    saved.RemoteOff = true;
    FakeResponder restarted{};
    CiProxyController again{ saved };
    VERIFY_IS_TRUE(again.Start(restarted) == CiProxyStartResult::Managed);
    VERIFY_IS_TRUE(restarted.Enabled == std::optional<bool>{ false });
    VERIFY_IS_FALSE(again.Claimed());

    // Applying again from the Builder clears it.
    again.Update(ReadyPlan());
    VERIFY_IS_TRUE(again.Claimed());
    VERIFY_IS_TRUE(again.Sync(restarted));
    VERIFY_IS_TRUE(restarted.Enabled == std::optional<bool>{ true });

    // An app's On clears an earlier Off.
    VERIFY_IS_TRUE(again.OnRemoteRequest(MappingProfile, false, changed));
    VERIFY_IS_TRUE(changed);
    VERIFY_IS_TRUE(again.OnRemoteRequest(MappingProfile, true, changed));
    VERIFY_IS_TRUE(changed);
    VERIFY_IS_TRUE(again.Claimed());
}

void CiProxyTests::AnotherProgramPausesTheProfileUntilConfirmed()
{
    auto plan = ReadyPlan();
    plan.PauseOnOtherPrograms = true;

    FakeResponder responder{};
    CiProxyController controller{ plan };
    VERIFY_IS_TRUE(controller.Start(responder) == CiProxyStartResult::Managed);

    controller.OnProgram(ProgramEvent::Paused);
    VERIFY_IS_FALSE(controller.Claimed());
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_IS_TRUE(responder.Enabled == std::optional<bool>{ false });

    // While paused, an app can't turn it on.
    bool changed{ false };
    VERIFY_IS_FALSE(controller.OnRemoteRequest(MappingProfile, true, changed));

    controller.OnProgram(ProgramEvent::Confirmed);
    VERIFY_IS_TRUE(controller.Claimed());
    VERIFY_IS_TRUE(controller.Sync(responder));
    VERIFY_IS_TRUE(responder.Enabled == std::optional<bool>{ true });

    controller.OnProgram(ProgramEvent::Paused);
    VERIFY_IS_FALSE(controller.Claimed());
    controller.Confirm();
    VERIFY_IS_TRUE(controller.Claimed());

    // Turning the option off ends a pause.
    controller.OnProgram(ProgramEvent::Paused);
    VERIFY_IS_FALSE(controller.Claimed());
    plan.PauseOnOtherPrograms = false;
    controller.Update(plan);
    VERIFY_IS_TRUE(controller.Claimed());

    // Without the option, programs don't matter.
    controller.OnProgram(ProgramEvent::Paused);
    VERIFY_IS_TRUE(controller.Claimed());
}

void CiProxyTests::TheTrackerReadsBothProtocols()
{
    ProgramPauseTracker tracker{};
    tracker.Configure(3, uint8_t{ 10 });

    uint32_t word{};

    // Another channel, or a note, isn't a program change.
    word = Midi1(0xC, 4, 20);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::None);
    word = Midi1(0x9, 3, 60, 100);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::None);

    // Another group isn't the proxy's.
    word = Midi1(0xC, 3, 20) | 0x01000000u;
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::None);

    word = Midi1(0xC, 3, 20);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Paused);
    word = Midi1(0xC, 3, 10);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Confirmed);

    // The checked program in another bank is still another program.
    word = Midi1(0xB, 3, 0, 1);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Paused);
    word = Midi1(0xC, 3, 10);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Paused);
    word = Midi1(0xB, 3, 0, 0);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Paused);
    word = Midi1(0xC, 3, 10);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Confirmed);

    // MIDI 2.0: Program Change with and without its bank.
    std::array<uint32_t, 2> midi2{ 0x40C30000u, 0x0A000000u };
    VERIFY_IS_TRUE(tracker.Observe(midi2.data(), 2) == ProgramEvent::Confirmed);

    midi2 = { 0x40C30001u, 0x0A000001u };
    VERIFY_IS_TRUE(tracker.Observe(midi2.data(), 2) == ProgramEvent::Paused);

    midi2 = { 0x40C30001u, 0x0A000000u };
    VERIFY_IS_TRUE(tracker.Observe(midi2.data(), 2) == ProgramEvent::Confirmed);

    midi2 = { 0x40C30000u, 0x0B000000u };
    VERIFY_IS_TRUE(tracker.Observe(midi2.data(), 2) == ProgramEvent::Paused);

    // MIDI 2.0 Bank Select.
    midi2 = { 0x40B32000u, 0x02000000u };
    VERIFY_IS_TRUE(tracker.Observe(midi2.data(), 2) == ProgramEvent::Paused);

    // No checked program: any program pauses.
    tracker.Configure(3, std::nullopt);
    word = Midi1(0xC, 3, 10);
    VERIFY_IS_TRUE(tracker.Observe(&word, 1) == ProgramEvent::Paused);
}

void CiProxyTests::TheProxysMidiCiTrafficIsDropped()
{
    CiSysExFilter filter{};

    // A whole MIDI-CI message in one packet.
    VERIFY_IS_FALSE(Pass(filter, SysEx(0x0, { 0x7E, 0x7F, 0x0D, 0x70, 0x02 })));

    // Another Universal SysEx, such as an Identity Request, goes through.
    VERIFY_IS_TRUE(Pass(filter, SysEx(0x0, { 0x7E, 0x7F, 0x06, 0x01 })));

    // A MIDI-CI message over several packets is dropped to its end, and what follows isn't.
    VERIFY_IS_FALSE(Pass(filter, SysEx(0x1, { 0x7E, 0x7F, 0x0D, 0x34, 0x02, 0x01 })));
    VERIFY_IS_FALSE(Pass(filter, SysEx(0x2, { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 })));
    VERIFY_IS_FALSE(Pass(filter, SysEx(0x3, { 0x07 })));
    VERIFY_IS_TRUE(Pass(filter, SysEx(0x0, { 0x43, 0x10, 0x4C })));

    // A manufacturer's message over several packets goes through whole.
    VERIFY_IS_TRUE(Pass(filter, SysEx(0x1, { 0x43, 0x10, 0x4C, 0x00, 0x00, 0x7E })));
    VERIFY_IS_TRUE(Pass(filter, SysEx(0x2, { 0x7E, 0x7F, 0x0D, 0x00, 0x00, 0x00 })));
    VERIFY_IS_TRUE(Pass(filter, SysEx(0x3, { 0x00 })));

    // Anything else isn't looked at.
    uint32_t note = Midi1(0x9, 0, 60, 100);
    VERIFY_IS_TRUE(filter.Pass(&note, 1));
}