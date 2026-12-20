// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <atomic>
#include <future>
#include <memory>
#include <thread>

#include <winrt/Windows.Foundation.h>

#include "MidiCiApiSupport.h"
#include "MidiCiSubscriptionShare.h"
#include "ExplorerDocking.h"
#include "LayoutFile.h"

#include "MidiCiAppSupportTests.h"

using namespace WEX::Logging;
using namespace WEX::TestExecution;

namespace
{
    // A subscription is a number the device handed out; 0 once the device ends it.
    using Subscription = std::shared_ptr<int>;
    using Share = midiapp::ci::SubscriptionShare<Subscription>;

    struct FakeDevice
    {
        std::atomic<int> Subscribes{ 0 };
        std::atomic<int> Unsubscribes{ 0 };
        bool Accept{ true };

        Share::SubscribeFunction Subscribe()
        {
            return [this]() -> Subscription
            {
                auto const number = ++Subscribes;
                return Accept ? std::make_shared<int>(number) : nullptr;
            };
        }

        static Share::IsActiveFunction IsActive()
        {
            return [](Subscription const& subscription) { return subscription != nullptr && *subscription != 0; };
        }

        Share::UnsubscribeFunction Unsubscribe()
        {
            return [this](Subscription const&) { ++Unsubscribes; };
        }
    };

    // A subscribe that waits until the test lets the device answer.
    struct SlowDevice : FakeDevice
    {
        std::promise<void> Started{};
        std::promise<void> Answer{};

        Share::SubscribeFunction Subscribe()
        {
            return [this]() -> Subscription
            {
                ++Subscribes;
                Started.set_value();
                Answer.get_future().wait();
                return std::make_shared<int>(1);
            };
        }
    };
}

void MidiCiAppSupportTests::BuilderFloatsFirstAndRemembersItsWindow()
{
    using namespace midiexplorer;
    auto layout = DefaultExplorerLayout();
    layout.SetPinned(layout.MainWindow()->id, true);
    VERIFY_IS_FALSE(layout.Contains(BuilderPaneId));
    VERIFY_IS_TRUE(layout.Open(BuilderPaneId, PlaceBuilder));
    auto const window = layout.Find(BuilderPaneId)->window;
    VERIFY_IS_TRUE(window != layout.MainWindow()->id);
    VERIFY_IS_TRUE(layout.Window(window)->pinned);
    layout.SetPinned(window, false);
    docking::Placement place{};
    place.bounds = { 70, 80, 970, 720 };
    layout.SetPlacement(window, place);
    VERIFY_IS_TRUE(layout.Close(BuilderPaneId));

    auto restored = docking::FromJson(docking::ToJson(layout));
    VERIFY_IS_TRUE(restored && RestoreExplorerLayout(*restored));
    VERIFY_IS_TRUE(restored->Open(BuilderPaneId, PlaceBuilder));
    auto const reopened = restored->Window(restored->Find(BuilderPaneId)->window);
    VERIFY_IS_TRUE(reopened && !reopened->isMain && !reopened->pinned && reopened->placement.bounds == place.bounds);
}

void MidiCiAppSupportTests::BuilderReopensBesideTheExplorerPages()
{
    using namespace midiexplorer;
    auto layout = DefaultExplorerLayout();
    VERIFY_IS_TRUE(layout.Open(BuilderPaneId, PlaceBuilder));
    VERIFY_IS_TRUE(layout.Dock(BuilderPaneId, layout.Find(ExplorerPaneId)->group, docking::Side::Right));
    auto restored = docking::FromJson(docking::ToJson(layout));
    VERIFY_IS_TRUE(restored && RestoreExplorerLayout(*restored));
    VERIFY_IS_TRUE(restored->Find(BuilderPaneId)->window == restored->MainWindow()->id);
    VERIFY_IS_TRUE(restored->Close(BuilderPaneId));
    VERIFY_IS_TRUE(restored->Open(BuilderPaneId, PlaceBuilder));
    VERIFY_IS_TRUE(restored->Find(BuilderPaneId)->window == restored->MainWindow()->id);
    VERIFY_IS_TRUE(restored->Find(BuilderPaneId)->group != restored->Find(ExplorerPaneId)->group);
}

void MidiCiAppSupportTests::BuilderCanBeTheActiveTabInExplorer()
{
    using namespace midiexplorer;
    auto layout = DefaultExplorerLayout();
    VERIFY_IS_TRUE(layout.Open(BuilderPaneId, PlaceBuilder));
    VERIFY_IS_TRUE(layout.Dock(BuilderPaneId, layout.Find(ExplorerPaneId)->group, docking::Side::Center));
    auto restored = docking::FromJson(docking::ToJson(layout));
    VERIFY_IS_TRUE(restored && RestoreExplorerLayout(*restored));
    auto const group = restored->Find(ExplorerPaneId)->group;
    VERIFY_IS_TRUE(restored->Find(BuilderPaneId)->group == group);
    VERIFY_IS_TRUE(*restored->FindNode(group)->ActivePane() == BuilderPaneId);
    VERIFY_IS_TRUE(restored->Activate(ExplorerPaneId));
}

void MidiCiAppSupportTests::ExplorerPagesMustStayInTheMainWindow()
{
    using namespace midiexplorer;
    docking::Layout layout{};
    layout.SetMainRoot(docking::Layout::MakeGroup({ BuilderPaneId }));
    VERIFY_IS_FALSE(RestoreExplorerLayout(layout));

    layout.AddFloatingWindow(docking::Layout::MakeGroup({ ExplorerPaneId }), {});
    auto restored = docking::FromJson(docking::ToJson(layout));
    VERIFY_IS_TRUE(restored.has_value());
    VERIFY_IS_FALSE(RestoreExplorerLayout(*restored));

    VERIFY_IS_TRUE(layout.Dock(ExplorerPaneId, layout.Find(BuilderPaneId)->group, docking::Side::Left));
    VERIFY_IS_TRUE(layout.Collapse(layout.Find(ExplorerPaneId)->group, docking::Side::Left));
    VERIFY_IS_FALSE(RestoreExplorerLayout(layout));
}

void MidiCiAppSupportTests::OnlyAnUnregisteredContractUsesTheLocalSdk()
{
    int windowsVersion{ 0 };
    bool localVersion2{ true };
    int probes{ 0 };
    auto const available = [&]()
    {
        return midiapp::ci::HasCapabilityInquiryVersion2(
            [&](int version) { return windowsVersion >= version; },
            [&]() { ++probes; return localVersion2; });
    };

    VERIFY_IS_TRUE(available());
    windowsVersion = 1;
    VERIFY_IS_FALSE(available(), L"The local SDK must not override a version 1 Windows contract.");
    windowsVersion = 2;
    localVersion2 = false;
    VERIFY_IS_TRUE(available());
    VERIFY_ARE_EQUAL(1, probes);
    windowsVersion = 0;
    VERIFY_IS_FALSE(available());
}

void MidiCiAppSupportTests::SubscriptionShareReusesOneSubscription()
{
    Share share{};
    FakeDevice device{};

    auto const first = share.Join(L"session/device/ChannelList");
    auto const second = share.Join(L"session/device/ChannelList");

    auto const one = share.Wait(first, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());
    auto const two = share.Wait(second, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());

    VERIFY_IS_NOT_NULL(one.get());
    VERIFY_ARE_EQUAL(one.get(), two.get());
    VERIFY_ARE_EQUAL(1, device.Subscribes.load());

    share.Leave(first);
    VERIFY_ARE_EQUAL(0, device.Unsubscribes.load(), L"Another watcher still uses it.");

    // leaving twice counts once
    share.Leave(first);
    VERIFY_ARE_EQUAL(0, device.Unsubscribes.load());

    share.Leave(second);
    VERIFY_ARE_EQUAL(1, device.Unsubscribes.load(), L"The last watcher out unsubscribes.");
    VERIFY_ARE_EQUAL(static_cast<size_t>(0), share.EntryCount());
}

void MidiCiAppSupportTests::SubscriptionShareKeepsKeysApart()
{
    Share share{};
    FakeDevice device{};

    auto const channelList = share.Join(L"session/device/ChannelList");
    auto const otherDevice = share.Join(L"session/other/ChannelList");

    auto const one = share.Wait(channelList, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());
    auto const two = share.Wait(otherDevice, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());

    VERIFY_ARE_NOT_EQUAL(one.get(), two.get());
    VERIFY_ARE_EQUAL(2, device.Subscribes.load());

    share.Leave(channelList);
    share.Leave(otherDevice);
    VERIFY_ARE_EQUAL(2, device.Unsubscribes.load());
}

void MidiCiAppSupportTests::SubscriptionShareUndoesSubscribeWhenLastWatcherLeavesFirst()
{
    Share share{};
    SlowDevice device{};

    auto const ticket = share.Join(L"session/device/ChannelList");
    auto started = device.Started.get_future();

    Subscription result{ std::make_shared<int>(99) };

    std::thread watcher([&]()
    {
        result = share.Wait(ticket, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());
    });

    // canceled while the device hasn't answered yet
    started.wait();
    share.Leave(ticket);
    VERIFY_ARE_EQUAL(0, device.Unsubscribes.load(), L"Nothing to undo until the device answers.");

    device.Answer.set_value();
    watcher.join();

    VERIFY_IS_NULL(result.get());
    VERIFY_ARE_EQUAL(1, device.Unsubscribes.load(), L"The subscribe the device accepted late is undone.");
    VERIFY_ARE_EQUAL(static_cast<size_t>(0), share.EntryCount());
}

void MidiCiAppSupportTests::SubscriptionShareKeepsSubscribeForWatcherStillWaiting()
{
    Share share{};
    SlowDevice device{};

    auto const first = share.Join(L"session/device/ChannelList");
    auto const second = share.Join(L"session/device/ChannelList");
    auto started = device.Started.get_future();

    Subscription firstResult{};
    Subscription secondResult{};

    std::thread firstWatcher([&]()
    {
        firstResult = share.Wait(first, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());
    });

    started.wait();

    std::thread secondWatcher([&]()
    {
        secondResult = share.Wait(second, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());
    });

    // the one that asked leaves, but the other still wants it
    share.Leave(first);
    device.Answer.set_value();

    firstWatcher.join();
    secondWatcher.join();

    VERIFY_IS_NULL(firstResult.get());
    VERIFY_IS_NOT_NULL(secondResult.get());
    VERIFY_ARE_EQUAL(1, device.Subscribes.load());
    VERIFY_ARE_EQUAL(0, device.Unsubscribes.load());

    share.Leave(second);
    VERIFY_ARE_EQUAL(1, device.Unsubscribes.load());
}

void MidiCiAppSupportTests::SubscriptionShareFailedSubscribeLeavesNothing()
{
    Share share{};
    FakeDevice device{};
    device.Accept = false;

    auto const ticket = share.Join(L"session/device/ChannelList");
    auto const result = share.Wait(ticket, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());

    VERIFY_IS_NULL(result.get());

    share.Leave(ticket);
    VERIFY_ARE_EQUAL(0, device.Unsubscribes.load(), L"Nothing was accepted, so nothing is undone.");
    VERIFY_ARE_EQUAL(static_cast<size_t>(0), share.EntryCount());

    // a later watcher asks again
    device.Accept = true;
    auto const later = share.Join(L"session/device/ChannelList");
    VERIFY_IS_NOT_NULL(share.Wait(later, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe()).get());
    VERIFY_ARE_EQUAL(2, device.Subscribes.load());
    share.Leave(later);
}

void MidiCiAppSupportTests::SubscriptionShareAsksAgainAfterTheDeviceEndsIt()
{
    Share share{};
    FakeDevice device{};

    auto const first = share.Join(L"session/device/ChannelList");
    auto const one = share.Wait(first, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());
    VERIFY_IS_NOT_NULL(one.get());

    // the device ended it
    *one = 0;

    auto const second = share.Join(L"session/device/ChannelList");
    auto const two = share.Wait(second, device.Subscribe(), FakeDevice::IsActive(), device.Unsubscribe());

    VERIFY_IS_NOT_NULL(two.get());
    VERIFY_ARE_NOT_EQUAL(one.get(), two.get());
    VERIFY_ARE_EQUAL(2, device.Subscribes.load());

    share.Leave(first);
    share.Leave(second);
    VERIFY_ARE_EQUAL(1, device.Unsubscribes.load(), L"Only the live subscription is given up.");
}

void MidiCiAppSupportTests::DetailsOutcomeFollowsStatus()
{
    using midiapp::ci::ChooseDetailsOutcome;
    using midiapp::ci::DetailsOutcome;

    // the values of MidiCapabilityInquiryStatus
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 0) == DetailsOutcome::Answered);
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 1) == DetailsOutcome::NotAnswered);
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 2) == DetailsOutcome::NotAnswered);
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 3) == DetailsOutcome::NotAnswered);
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 4) == DetailsOutcome::AskByHand);
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 5) == DetailsOutcome::NotAnswered);
    VERIFY_IS_TRUE(ChooseDetailsOutcome(true, 6) == DetailsOutcome::AskByHand);

    // no answer object at all: an older Windows, or one where the call isn't turned on
    VERIFY_IS_TRUE(ChooseDetailsOutcome(false, 0) == DetailsOutcome::AskByHand);
}
