// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"

#include <algorithm>
#include <cwctype>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Windows.Devices.Midi2.Enumeration.Legacy.h>

#include "Feature_Servicing_MIDI2FunctionBlockGroupChanges.h"

#include "MidiVirtualDeviceFunctionBlockChangeTests.h"

using namespace winrt::Windows::Devices::Midi2::Enumeration::Legacy;

namespace
{
    // Long enough for the service to rebuild an endpoint's MIDI 1.0 ports on a slow test PC.
    constexpr uint32_t ChangeTimeoutMilliseconds{ 10000 };

    // How long a test watches for a change that shouldn't happen.
    constexpr uint32_t SettleMilliseconds{ 1000 };

    using PortKey = std::pair<Midi1PortFlow, uint8_t>;

    // Without the fix, these changes stop the service or leave it hung, so the tests that make
    // them can't run.
    bool SkipUnlessGroupChangesAreFixed()
    {
        if (Feature_Servicing_MIDI2FunctionBlockGroupChanges::IsEnabled()) { return false; }

        LOG_OUTPUT(L"Feature_Servicing_MIDI2FunctionBlockGroupChanges is disabled. Skipping.");
        return true;
    }

    bool WaitFor(_In_ std::function<bool()> const& condition, _In_ uint32_t const timeoutMilliseconds = ChangeTimeoutMilliseconds)
    {
        auto const start = ::GetTickCount64();

        while (true)
        {
            if (condition()) return true;
            if (::GetTickCount64() - start >= timeoutMilliseconds) return false;

            Sleep(100);
        }
    }

    std::wstring MakeUniqueProductInstanceId()
    {
        std::wstring value{ winrt::to_hstring(winrt::Windows::Foundation::GuidHelper::CreateNewGuid()) };

        value.erase(
            std::remove_if(value.begin(), value.end(), [](wchar_t c) { return !std::iswalnum(c); }),
            value.end());

        return value;
    }

    MidiFunctionBlockUIHint HintFor(_In_ MidiFunctionBlockDirection const direction)
    {
        switch (direction)
        {
        case MidiFunctionBlockDirection::BlockInput: return MidiFunctionBlockUIHint::Receiver;
        case MidiFunctionBlockDirection::BlockOutput: return MidiFunctionBlockUIHint::Sender;
        default: return MidiFunctionBlockUIHint::Bidirectional;
        }
    }

    // A new block every time. The virtual device keeps the block object it was given, so changing
    // that object would also change what the device compares an update against.
    MidiFunctionBlock MakeBlock(
        _In_ uint8_t const number,
        _In_ winrt::hstring const& name,
        _In_ uint8_t const firstGroup,
        _In_ uint8_t const groupCount,
        _In_ MidiFunctionBlockDirection const direction = MidiFunctionBlockDirection::Bidirectional,
        _In_ bool const isActive = true)
    {
        MidiFunctionBlock block{};

        block.Number(number);
        block.Name(name);
        block.IsActive(isActive);
        block.Direction(direction);
        block.UIHint(HintFor(direction));
        block.RepresentsMidi10Connection(MidiFunctionBlockRepresentsMidi10Connection::Not10);
        block.FirstGroup(MidiGroup(firstGroup));
        block.GroupCount(groupCount);
        block.MidiCIMessageVersionFormat(0);
        block.MaxSystemExclusive8Streams(0);

        return block;
    }

    // A Function Block Info Notification built by hand, for values the SDK's virtual device won't
    // send itself.
    IMidiUniversalPacket MakeBlockInfoNotification(
        _In_ uint8_t const number,
        _In_ uint8_t const firstGroup,
        _In_ uint8_t const groupCount,
        _In_ MidiFunctionBlockDirection const direction = MidiFunctionBlockDirection::Bidirectional,
        _In_ bool const isActive = true)
    {
        return MidiStreamMessageBuilder::BuildFunctionBlockInfoNotificationMessage(
            MidiClock::TimestampConstantSendImmediately(),
            isActive,
            number,
            HintFor(direction),
            MidiFunctionBlockRepresentsMidi10Connection::Not10,
            direction,
            firstGroup,
            groupCount,
            0,
            0);
    }

    // Ports a set of groups should have, sorted so they compare with what the system reports.
    std::vector<PortKey> Ports(_In_ std::vector<uint8_t> const& sourceGroups, _In_ std::vector<uint8_t> const& destinationGroups)
    {
        std::vector<PortKey> keys{};

        for (auto const group : sourceGroups) keys.emplace_back(Midi1PortFlow::MidiMessageSource, group);
        for (auto const group : destinationGroups) keys.emplace_back(Midi1PortFlow::MidiMessageDestination, group);

        std::sort(keys.begin(), keys.end());

        return keys;
    }

    // A source and a destination port on each group, as a bidirectional block has.
    std::vector<PortKey> BothWays(_In_ std::vector<uint8_t> const& groups)
    {
        return Ports(groups, groups);
    }

    std::vector<uint8_t> GroupRange(_In_ uint8_t const firstGroup, _In_ uint8_t const lastGroup)
    {
        std::vector<uint8_t> groups{};

        for (uint32_t group = firstGroup; group <= lastGroup; group++)
        {
            groups.push_back(static_cast<uint8_t>(group));
        }

        return groups;
    }

    std::wstring DescribePorts(_In_ std::vector<PortKey> const& keys)
    {
        std::wstring text{};

        for (auto const& key : keys)
        {
            if (!text.empty()) text += L", ";

            text += key.first == Midi1PortFlow::MidiMessageSource ? L"source " : L"destination ";
            text += std::to_wstring(key.second);
        }

        return text.empty() ? std::wstring{ L"none" } : text;
    }

    // The ports of one endpoint. Keys keeps duplicates, so two ports on one flow and group show up.
    struct PortSnapshot
    {
        std::vector<PortKey> Keys{};
        std::map<PortKey, std::wstring> Ids{};
    };

    PortSnapshot GetPorts(_In_ winrt::hstring const& endpointDeviceId)
    {
        PortSnapshot snapshot{};

        auto const ports = MidiLegacyPortDeviceInformation::FindAllForAssociatedEndpoint(endpointDeviceId);

        if (ports != nullptr)
        {
            for (auto const& port : ports)
            {
                PortKey key{ port.Flow(), port.Group().Index() };

                snapshot.Keys.push_back(key);
                snapshot.Ids[key] = std::wstring{ port.PortDeviceId() };
            }
        }

        std::sort(snapshot.Keys.begin(), snapshot.Keys.end());

        return snapshot;
    }

    PortSnapshot WaitForPorts(
        _In_ winrt::hstring const& endpointDeviceId,
        _In_ std::vector<PortKey> const& expected,
        _In_ uint32_t const timeoutMilliseconds = ChangeTimeoutMilliseconds)
    {
        PortSnapshot snapshot{};

        bool const matched = WaitFor([&]()
            {
                snapshot = GetPorts(endpointDeviceId);
                return snapshot.Keys == expected;
            }, timeoutMilliseconds);

        if (!matched)
        {
            LOG_OUTPUT(L"Expected MIDI 1.0 ports: %ls", DescribePorts(expected).c_str());
            LOG_OUTPUT(L"Actual MIDI 1.0 ports: %ls", DescribePorts(snapshot.Keys).c_str());
        }

        VERIFY_IS_TRUE(matched, L"the MIDI 1.0 ports follow the function blocks");

        return snapshot;
    }

    // For a change that shouldn't touch the ports at all.
    void VerifyPortsStayTheSame(_In_ winrt::hstring const& endpointDeviceId, _In_ PortSnapshot const& expected)
    {
        auto const start = ::GetTickCount64();

        while (::GetTickCount64() - start < SettleMilliseconds)
        {
            auto const now = GetPorts(endpointDeviceId);

            if (now.Keys != expected.Keys || now.Ids != expected.Ids)
            {
                LOG_OUTPUT(L"Expected MIDI 1.0 ports: %ls", DescribePorts(expected.Keys).c_str());
                LOG_OUTPUT(L"Actual MIDI 1.0 ports: %ls", DescribePorts(now.Keys).c_str());

                VERIFY_FAIL(L"the MIDI 1.0 ports changed");
            }

            Sleep(100);
        }
    }

    // A port that should be left alone keeps its device id, so apps that have it open keep it.
    void VerifySamePort(_In_ PortSnapshot const& before, _In_ PortSnapshot const& after, _In_ Midi1PortFlow const flow, _In_ uint8_t const group)
    {
        PortKey const key{ flow, group };

        VERIFY_ARE_EQUAL(before.Ids.count(key), (size_t)1);
        VERIFY_ARE_EQUAL(after.Ids.count(key), (size_t)1);

        if (before.Ids.at(key) != after.Ids.at(key))
        {
            LOG_OUTPUT(L"Port before: %ls", before.Ids.at(key).c_str());
            LOG_OUTPUT(L"Port after: %ls", after.Ids.at(key).c_str());
        }

        VERIFY_IS_TRUE(before.Ids.at(key) == after.Ids.at(key), L"the port wasn't replaced");
    }

    MidiFunctionBlock GetClientBlock(_In_ winrt::hstring const& endpointDeviceId, _In_ uint8_t const number)
    {
        auto const info = MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(endpointDeviceId);

        if (info == nullptr) return nullptr;

        for (auto const& block : info.GetDeclaredFunctionBlocks())
        {
            if (block.Number() == number) return block;
        }

        return nullptr;
    }

    MidiFunctionBlock WaitForClientBlock(
        _In_ winrt::hstring const& endpointDeviceId,
        _In_ uint8_t const number,
        _In_ std::function<bool(MidiFunctionBlock const&)> const& matches)
    {
        MidiFunctionBlock block{ nullptr };

        bool const matched = WaitFor([&]()
            {
                block = GetClientBlock(endpointDeviceId, number);
                return block != nullptr && matches(block);
            });

        VERIFY_IS_TRUE(matched, L"the client endpoint shows the function block as expected");

        return block;
    }

    bool IsOnGroups(_In_ MidiFunctionBlock const& block, _In_ uint8_t const firstGroup, _In_ uint8_t const groupCount)
    {
        return block.FirstGroup().Index() == firstGroup && block.GroupCount() == groupCount;
    }

    std::vector<Midi1PortNameTableEntry> GetNameTableEntries(_In_ winrt::hstring const& endpointDeviceId, _In_ Midi1PortFlow const flow)
    {
        std::vector<Midi1PortNameTableEntry> entries{};

        auto const info = MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(endpointDeviceId);

        if (info == nullptr) return entries;

        auto const table = info.GetNameTable();

        if (table == nullptr) return entries;

        for (auto const& entry : table)
        {
            if (entry.Flow() == flow) entries.push_back(entry);
        }

        return entries;
    }

    std::vector<uint8_t> GetNameTableGroups(_In_ winrt::hstring const& endpointDeviceId, _In_ Midi1PortFlow const flow)
    {
        std::vector<uint8_t> groups{};

        for (auto const& entry : GetNameTableEntries(endpointDeviceId, flow))
        {
            groups.push_back(entry.Group().Index());
        }

        std::sort(groups.begin(), groups.end());

        return groups;
    }

    // The service names a MIDI 1.0 port for every group a function block spans, active or not.
    void WaitForNameTableGroups(
        _In_ winrt::hstring const& endpointDeviceId,
        _In_ std::vector<uint8_t> sourceGroups,
        _In_ std::vector<uint8_t> destinationGroups)
    {
        std::sort(sourceGroups.begin(), sourceGroups.end());
        std::sort(destinationGroups.begin(), destinationGroups.end());

        bool const matched = WaitFor([&]()
            {
                return GetNameTableGroups(endpointDeviceId, Midi1PortFlow::MidiMessageSource) == sourceGroups &&
                    GetNameTableGroups(endpointDeviceId, Midi1PortFlow::MidiMessageDestination) == destinationGroups;
            });

        if (!matched)
        {
            LOG_OUTPUT(L"Name table: %u source and %u destination entries",
                static_cast<uint32_t>(GetNameTableGroups(endpointDeviceId, Midi1PortFlow::MidiMessageSource).size()),
                static_cast<uint32_t>(GetNameTableGroups(endpointDeviceId, Midi1PortFlow::MidiMessageDestination).size()));
        }

        VERIFY_IS_TRUE(matched, L"the port name table covers exactly the groups the function blocks span");
    }

    std::wstring GetNameTableName(_In_ winrt::hstring const& endpointDeviceId, _In_ Midi1PortFlow const flow, _In_ uint8_t const group)
    {
        for (auto const& entry : GetNameTableEntries(endpointDeviceId, flow))
        {
            if (entry.Group().Index() == group) return std::wstring{ entry.NewStyleName() };
        }

        return {};
    }

    bool Contains(_In_ std::wstring const& text, _In_ std::wstring const& part)
    {
        return text.find(part) != std::wstring::npos;
    }

    // When a group is shared, its port takes the name of the highest-numbered block on it.
    void WaitForGroupNamedAfter(
        _In_ winrt::hstring const& endpointDeviceId,
        _In_ uint8_t const group,
        _In_ std::wstring const& blockName,
        _In_ std::wstring const& otherBlockName)
    {
        bool const matched = WaitFor([&]()
            {
                auto const source = GetNameTableName(endpointDeviceId, Midi1PortFlow::MidiMessageSource, group);
                auto const destination = GetNameTableName(endpointDeviceId, Midi1PortFlow::MidiMessageDestination, group);

                return Contains(source, blockName) && !Contains(source, otherBlockName) &&
                    Contains(destination, blockName) && !Contains(destination, otherBlockName);
            });

        if (!matched)
        {
            LOG_OUTPUT(L"Source name for group index %u: %ls", group, GetNameTableName(endpointDeviceId, Midi1PortFlow::MidiMessageSource, group).c_str());
            LOG_OUTPUT(L"Destination name for group index %u: %ls", group, GetNameTableName(endpointDeviceId, Midi1PortFlow::MidiMessageDestination, group).c_str());
        }

        VERIFY_IS_TRUE(matched, L"the group's ports are named after the expected function block");
    }

    // True when the service still knows this session, so the service that answered is the one the
    // session was created with. A service that stopped either fails the call or comes back as a new
    // instance that has never heard of the session.
    bool ServiceStillHasSession(_In_ MidiSession const& session)
    {
        auto const sessions = MidiReporting::GetActiveSessions();

        if (sessions == nullptr) return false;

        for (auto const& info : sessions)
        {
            if (info.SessionId() == session.SessionId())
            {
                return true;
            }
        }

        return false;
    }

    // A virtual device with a client connected to it, the way an app that acts as a device uses it.
    struct DeviceUnderTest
    {
        MidiSession Session{ nullptr };
        MidiVirtualDevice Device{ nullptr };
        MidiEndpointConnection DeviceConnection{ nullptr };
        MidiEndpointConnection ClientConnection{ nullptr };
        winrt::hstring ClientEndpointDeviceId{};

        ~DeviceUnderTest()
        {
            try
            {
                if (DeviceConnection != nullptr && Device != nullptr)
                {
                    DeviceConnection.RemoveMessageProcessingPlugin(Device.PluginId());
                }

                if (Session != nullptr)
                {
                    Session.Close();
                }
            }
            catch (...)
            {
                // A test that stopped the service has already failed, and cleanup can't reach it.
                LOG_OUTPUT(L"Closing the virtual device's session failed.");
            }
        }

        // Sends from the device side, as if the device firmware sent it.
        void Send(_In_ IMidiUniversalPacket const& message)
        {
            VERIFY_IS_TRUE(MidiEndpointConnection::SendMessageSucceeded(DeviceConnection.SendSingleMessagePacket(message)));
        }

        void VerifyServiceStillRunning()
        {
            VERIFY_IS_TRUE(ServiceStillHasSession(Session), L"the service that started the test is still running");
        }
    };

    std::unique_ptr<DeviceUnderTest> CreateDevice(
        _In_ std::wstring const& name,
        _In_ std::vector<MidiFunctionBlock> const& blocks,
        _In_ bool const staticBlocks,
        _In_ std::vector<PortKey> const& expectedPorts)
    {
        auto result = std::make_unique<DeviceUnderTest>();

        MidiDeclaredEndpointInfo declaredEndpointInfo{};
        declaredEndpointInfo.Name(winrt::hstring{ name });
        declaredEndpointInfo.ProductInstanceId(winrt::hstring{ MakeUniqueProductInstanceId() });
        declaredEndpointInfo.SpecificationVersionMajor(1);
        declaredEndpointInfo.SpecificationVersionMinor(1);
        declaredEndpointInfo.SupportsMidi10Protocol(true);
        declaredEndpointInfo.SupportsMidi20Protocol(true);
        declaredEndpointInfo.HasStaticFunctionBlocks(staticBlocks);

        MidiVirtualDeviceCreationConfig config(
            winrt::hstring{ name },
            L"Function block change integration test",
            L"Windows MIDI Services Test",
            declaredEndpointInfo);

        for (auto const& block : blocks)
        {
            config.FunctionBlocks().Append(block);
        }

        result->Session = MidiSession::Create(L"Function block change integration tests");
        VERIFY_IS_NOT_NULL(result->Session);

        result->Device = MidiVirtualDeviceManager::CreateVirtualDevice(config);
        VERIFY_IS_NOT_NULL(result->Device);

        result->DeviceConnection = result->Session.CreateEndpointConnection(result->Device.DeviceEndpointDeviceId());
        VERIFY_IS_NOT_NULL(result->DeviceConnection);

        VERIFY_IS_TRUE(result->DeviceConnection.AddMessageProcessingPlugin(result->Device) == MidiMessageProcessingPluginAddResult::Succeeded);
        VERIFY_IS_TRUE(result->DeviceConnection.Open());

        // the client endpoint is created once the device side opens
        VERIFY_IS_TRUE(WaitFor([&]()
            {
                result->ClientEndpointDeviceId = MidiVirtualDeviceManager::GetAssociatedClientEndpointDeviceId(result->Device.AssociationId());
                return !result->ClientEndpointDeviceId.empty();
            }));

        result->ClientConnection = result->Session.CreateEndpointConnection(result->ClientEndpointDeviceId);
        VERIFY_IS_NOT_NULL(result->ClientConnection);
        VERIFY_IS_TRUE(result->ClientConnection.Open());

        // Discovery ends after every block and its name has arrived. A change sent before then is
        // taken as part of discovery rather than as a change.
        VERIFY_IS_TRUE(WaitFor([&]()
            {
                for (auto const& block : blocks)
                {
                    auto const clientBlock = GetClientBlock(result->ClientEndpointDeviceId, block.Number());

                    if (clientBlock == nullptr || clientBlock.Name() != block.Name()) return false;
                }

                return true;
            }), L"discovery found every function block");

        WaitForPorts(result->ClientEndpointDeviceId, expectedPorts);

        return result;
    }
}


bool MidiVirtualDeviceFunctionBlockChangeTests::TestSetup()
{
    m_deviceNodeTracker.Start();

    return true;
}

bool MidiVirtualDeviceFunctionBlockChangeTests::TestCleanup()
{
    m_deviceNodeTracker.RemoveDeviceNodesCreatedSinceStart();

    return true;
}


void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveBlockToUnusedGroup()
{
    if (SkipUnlessGroupChangesAreFixed()) return;

    auto const device = CreateDevice(L"FB Change Move", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    // same size, no group in common with where it was
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 1, 1)));

    WaitForClientBlock(device->ClientEndpointDeviceId, 0, [](auto const& block) { return IsOnGroups(block, 1, 1); });
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 1 }));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 1 }, { 1 });

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveOneOfSeveralBlocks()
{
    if (SkipUnlessGroupChangesAreFixed()) return;

    auto const device = CreateDevice(L"FB Change Move One",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1) }, false, BothWays({ 0, 1 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 2, 1)));

    auto const after = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0, 2 }));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 0, 2 }, { 0, 2 });

    // the block that didn't move keeps its ports
    VerifySamePort(before, after, Midi1PortFlow::MidiMessageSource, 0);
    VerifySamePort(before, after, Midi1PortFlow::MidiMessageDestination, 0);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveReceiveOnlyBlock()
{
    if (SkipUnlessGroupChangesAreFixed()) return;

    // a block that only receives has destination ports and no source ports
    auto const device = CreateDevice(L"FB Change Move Receiver",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1, MidiFunctionBlockDirection::BlockInput) },
        false,
        Ports({ 0 }, { 0, 1 }));

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 2, 1, MidiFunctionBlockDirection::BlockInput)));

    WaitForPorts(device->ClientEndpointDeviceId, Ports({ 0 }, { 0, 2 }));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 0 }, { 0, 2 });

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveAndResizeBlock()
{
    auto const device = CreateDevice(L"FB Change Resize", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 1, 2)));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 1, 2 }));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 1, 2 }, { 1, 2 });

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 0, 1)));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0 }));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 0 }, { 0 });

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveBlockOntoSharedGroup()
{
    auto const device = CreateDevice(L"FB Change Onto Shared",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1) }, false, BothWays({ 0, 1 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    // block 0 joins block 1 on group index 1, which leaves group index 0 with no block
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 1, 1)));

    auto const after = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 1 }));

    VerifySamePort(before, after, Midi1PortFlow::MidiMessageSource, 1);
    VerifySamePort(before, after, Midi1PortFlow::MidiMessageDestination, 1);

    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 1 }, { 1 });
    WaitForGroupNamedAfter(device->ClientEndpointDeviceId, 1, L"Beta", L"Alpha");

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveBlockOffSharedGroup()
{
    auto const device = CreateDevice(L"FB Change Off Shared",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 0, 1) }, false, BothWays({ 0 }));

    WaitForGroupNamedAfter(device->ClientEndpointDeviceId, 0, L"Beta", L"Alpha");

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 1, 1)));

    auto const after = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0, 1 }));

    VerifySamePort(before, after, Midi1PortFlow::MidiMessageSource, 0);
    VerifySamePort(before, after, Midi1PortFlow::MidiMessageDestination, 0);

    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 0, 1 }, { 0, 1 });
    WaitForGroupNamedAfter(device->ClientEndpointDeviceId, 0, L"Alpha", L"Beta");
    WaitForGroupNamedAfter(device->ClientEndpointDeviceId, 1, L"Beta", L"Alpha");

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestDeactivateBlockOnUnusedGroup()
{
    auto const device = CreateDevice(L"FB Change Deactivate",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1) }, false, BothWays({ 0, 1 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 1, 1, MidiFunctionBlockDirection::Bidirectional, false)));

    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return !block.IsActive(); });

    auto const after = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0 }));

    VerifySamePort(before, after, Midi1PortFlow::MidiMessageSource, 0);
    VerifySamePort(before, after, Midi1PortFlow::MidiMessageDestination, 0);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestDeactivateBlockOnSharedGroup()
{
    auto const device = CreateDevice(L"FB Change Deactivate Shared",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 0, 1) }, false, BothWays({ 0 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    // block 0 is still active on the group, so its ports stay
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 0, 1, MidiFunctionBlockDirection::Bidirectional, false)));

    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return !block.IsActive(); });

    VerifyPortsStayTheSame(device->ClientEndpointDeviceId, before);
    WaitForGroupNamedAfter(device->ClientEndpointDeviceId, 0, L"Beta", L"Alpha");

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestReactivateBlockOnUnusedGroup()
{
    auto const device = CreateDevice(L"FB Change Reactivate",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1) }, false, BothWays({ 0, 1 }));

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 1, 1, MidiFunctionBlockDirection::Bidirectional, false)));
    auto const deactivated = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0 }));

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 1, 1)));
    auto const reactivated = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0, 1 }));

    VerifySamePort(deactivated, reactivated, Midi1PortFlow::MidiMessageSource, 0);
    VerifySamePort(deactivated, reactivated, Midi1PortFlow::MidiMessageDestination, 0);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestReactivateBlockOnSharedGroup()
{
    auto const device = CreateDevice(L"FB Change Reactivate Shared",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 0, 1) }, false, BothWays({ 0 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 0, 1, MidiFunctionBlockDirection::Bidirectional, false)));
    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return !block.IsActive(); });

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 0, 1)));
    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return block.IsActive(); });

    // still one port each way on the group, and the same ones
    VerifyPortsStayTheSame(device->ClientEndpointDeviceId, before);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestMoveInactiveBlockThenReactivate()
{
    if (SkipUnlessGroupChangesAreFixed()) return;

    auto const device = CreateDevice(L"FB Change Move Inactive",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1, MidiFunctionBlockDirection::Bidirectional, false) },
        false,
        BothWays({ 0 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    // an inactive block has no ports, but its groups are still named
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 2, 1, MidiFunctionBlockDirection::Bidirectional, false)));

    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return IsOnGroups(block, 2, 1); });
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 0, 2 }, { 0, 2 });
    VerifyPortsStayTheSame(device->ClientEndpointDeviceId, before);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Beta", 2, 1)));

    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0, 2 }));

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestChangeBlockDirection()
{
    auto const device = CreateDevice(L"FB Change Direction", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    // a block that only sends has a source port and no destination port
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 0, 1, MidiFunctionBlockDirection::BlockOutput)));
    WaitForPorts(device->ClientEndpointDeviceId, Ports({ 0 }, {}));

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 0, 1, MidiFunctionBlockDirection::BlockInput)));
    WaitForPorts(device->ClientEndpointDeviceId, Ports({}, { 0 }));

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 0, 1)));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0 }));

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestRenameBlock()
{
    auto const device = CreateDevice(L"FB Change Rename", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Omega", 0, 1)));

    WaitForClientBlock(device->ClientEndpointDeviceId, 0, [](auto const& block) { return block.Name() == L"Omega"; });
    WaitForGroupNamedAfter(device->ClientEndpointDeviceId, 0, L"Omega", L"Alpha");

    auto const after = WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0 }));

    VerifySamePort(before, after, Midi1PortFlow::MidiMessageSource, 0);
    VerifySamePort(before, after, Midi1PortFlow::MidiMessageDestination, 0);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestChangeOtherBlockFields()
{
    auto const device = CreateDevice(L"FB Change Other Fields", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    auto changed = MakeBlock(0, L"Alpha", 0, 1);
    changed.UIHint(MidiFunctionBlockUIHint::Sender);
    changed.RepresentsMidi10Connection(MidiFunctionBlockRepresentsMidi10Connection::YesBandwidthRestricted);
    changed.MidiCIMessageVersionFormat(0x02);
    changed.MaxSystemExclusive8Streams(4);

    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(changed));

    WaitForClientBlock(device->ClientEndpointDeviceId, 0, [](auto const& block)
        {
            return block.UIHint() == MidiFunctionBlockUIHint::Sender &&
                block.RepresentsMidi10Connection() == MidiFunctionBlockRepresentsMidi10Connection::YesBandwidthRestricted &&
                block.MidiCIMessageVersionFormat() == 0x02 &&
                block.MaxSystemExclusive8Streams() == 4;
        });

    // none of these fields decide which groups have ports
    VerifyPortsStayTheSame(device->ClientEndpointDeviceId, before);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestStaticBlocksIgnoreChanges()
{
    auto const device = CreateDevice(L"FB Change Static",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1) }, true, BothWays({ 0, 1 }));

    auto const before = GetPorts(device->ClientEndpointDeviceId);

    // The SDK refuses to change a static block, so the changes go out by hand, the way a device
    // that breaks the rule would send them.
    VERIFY_IS_FALSE(device->Device.UpdateFunctionBlock(MakeBlock(0, L"Alpha", 2, 1)));

    device->Send(MakeBlockInfoNotification(0, 2, 1));
    device->Send(MakeBlockInfoNotification(1, 1, 1, MidiFunctionBlockDirection::Bidirectional, false));

    // A static block's name is still accepted. It arrives after the changes above, so once it
    // shows up, the service has handled them too.
    for (auto const& message : MidiStreamMessageBuilder::BuildFunctionBlockNameNotificationMessages(
        MidiClock::TimestampConstantSendImmediately(), 1, L"Marker"))
    {
        device->Send(message);
    }

    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return block.Name() == L"Marker"; });

    auto const block0 = GetClientBlock(device->ClientEndpointDeviceId, 0);
    VERIFY_IS_NOT_NULL(block0);
    VERIFY_IS_TRUE(IsOnGroups(block0, 0, 1), L"a static block can't move");

    auto const block1 = GetClientBlock(device->ClientEndpointDeviceId, 1);
    VERIFY_IS_NOT_NULL(block1);
    VERIFY_IS_TRUE(block1.IsActive(), L"a static block can't be deactivated");

    VerifyPortsStayTheSame(device->ClientEndpointDeviceId, before);

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestBlockCountAndStaticFlagCannotChange()
{
    auto const device = CreateDevice(L"FB Change Count",
        { MakeBlock(0, L"Alpha", 0, 1), MakeBlock(1, L"Beta", 1, 1) }, false, BothWays({ 0, 1 }));

    // a third block, which the device didn't declare in discovery
    device->Send(MakeBlockInfoNotification(2, 2, 1));

    // Endpoint Info with another block count, then with the blocks declared static
    device->Send(MidiStreamMessageBuilder::BuildEndpointInfoNotificationMessage(
        MidiClock::TimestampConstantSendImmediately(), 1, 1, false, 3, true, true, false, false));
    device->Send(MidiStreamMessageBuilder::BuildEndpointInfoNotificationMessage(
        MidiClock::TimestampConstantSendImmediately(), 1, 1, true, 2, true, true, false, false));

    // arrives after the messages above, so once it shows up, the service has handled them too
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Marker", 1, 1)));
    WaitForClientBlock(device->ClientEndpointDeviceId, 1, [](auto const& block) { return block.Name() == L"Marker"; });

    auto const info = MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(device->ClientEndpointDeviceId);
    VERIFY_IS_NOT_NULL(info);

    VERIFY_ARE_EQUAL(info.GetDeclaredFunctionBlocks().Size(), (uint32_t)2);
    VERIFY_ARE_EQUAL(info.GetDeclaredEndpointInfo().DeclaredFunctionBlockCount(), (uint8_t)2);
    VERIFY_IS_FALSE(info.GetDeclaredEndpointInfo().HasStaticFunctionBlocks());

    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0, 1 }));

    // The blocks can still change. The move also changes the block's size, which works without
    // the fix too.
    VERIFY_IS_TRUE(device->Device.UpdateFunctionBlock(MakeBlock(1, L"Marker", 3, 2)));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0, 3, 4 }));

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestGroupsPastLastGroupAreIgnored()
{
    if (SkipUnlessGroupChangesAreFixed()) return;

    // Groups run from index 0 to 15. A device can still send a first group and group count that
    // go past the last group. The service keeps what the device sent, and makes ports and port
    // names only for groups that exist.
    auto const device = CreateDevice(L"FB Change Group Range", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    // last group, plus one past it
    device->Send(MakeBlockInfoNotification(0, 15, 2));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 15 }));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, { 15 }, { 15 });

    // no groups at all
    device->Send(MakeBlockInfoNotification(0, 2, 0));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({}));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, {}, {});

    device->Send(MakeBlockInfoNotification(0, 0, 1));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 0 }));

    // starts past the last group
    device->Send(MakeBlockInfoNotification(0, 16, 1));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({}));
    WaitForNameTableGroups(device->ClientEndpointDeviceId, {}, {});

    device->Send(MakeBlockInfoNotification(0, 3, 1));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 3 }));

    device->VerifyServiceStillRunning();
}

void MidiVirtualDeviceFunctionBlockChangeTests::TestGroupSpanOf256OrMoreIsHandled()
{
    if (SkipUnlessGroupChangesAreFixed()) return;

    auto const device = CreateDevice(L"FB Change Group Span", { MakeBlock(0, L"Alpha", 0, 1) }, false, BothWays({ 0 }));

    // A first group plus group count of 256 or more. The service has to finish handling this one,
    // or it never handles another message from the device.
    device->Send(MakeBlockInfoNotification(0, 1, 255));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays(GroupRange(1, 15)), ChangeTimeoutMilliseconds * 2);
    WaitForNameTableGroups(device->ClientEndpointDeviceId, GroupRange(1, 15), GroupRange(1, 15));

    device->Send(MakeBlockInfoNotification(0, 3, 1));
    WaitForPorts(device->ClientEndpointDeviceId, BothWays({ 3 }), ChangeTimeoutMilliseconds * 2);

    device->VerifyServiceStillRunning();
}
