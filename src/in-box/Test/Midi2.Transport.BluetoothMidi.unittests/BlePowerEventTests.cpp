// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#include "pch.h"
#include "BlePowerEventTests.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;

namespace
{
    bool SkipIfPowerEventsDisabled()
    {
        if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
        {
            Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
            return true;
        }

        return false;
    }
}


void BlePowerEventTests::TestSuspendingQueuesNothing()
{
    if (SkipIfPowerEventsDisabled())
    {
        return;
    }

    // Windows drops the links itself, and anything done here would race the sleep
    auto const work = MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_Suspending);

    VERIFY_IS_FALSE(work.Any());
}


void BlePowerEventTests::TestResumedResynchronizesClocksRestartsDiscoveryAndReconnects()
{
    if (SkipIfPowerEventsDisabled())
    {
        return;
    }

    auto const work = MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_Resumed);

    VERIFY_IS_TRUE(work.ResynchronizeIncomingClocks);
    VERIFY_IS_TRUE(work.RestartStoppedDiscovery);
    VERIFY_IS_TRUE(work.ReconnectDroppedDevices);
}


void BlePowerEventTests::TestResumeSettledKeepsTheClocks()
{
    if (SkipIfPowerEventsDisabled())
    {
        return;
    }

    // By now the clocks have been rebuilt against the links as they are after the resume, so a
    // second reset would only throw that away.
    auto const work = MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_ResumeSettled);

    VERIFY_IS_FALSE(work.ResynchronizeIncomingClocks);
    VERIFY_IS_TRUE(work.RestartStoppedDiscovery);
    VERIFY_IS_TRUE(work.ReconnectDroppedDevices);
}


void BlePowerEventTests::TestUnknownEventQueuesNothing()
{
    if (SkipIfPowerEventsDisabled())
    {
        return;
    }

    // A later service may send an event this transport doesn't know about
    auto const work = MidiBlePowerEvents::WorkForPowerEvent(static_cast<MidiSystemPowerEvent>(99));

    VERIFY_IS_FALSE(work.Any());
}


void BlePowerEventTests::TestDuplicateResumedIsDoneOnce()
{
    if (SkipIfPowerEventsDisabled())
    {
        return;
    }

    MidiBlePowerEvents::PendingResumeWork pending{ };

    VERIFY_IS_FALSE(pending.HasWork());

    pending.Add(MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_Resumed));
    pending.Add(MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_Resumed));

    VERIFY_IS_TRUE(pending.HasWork());

    auto const first = pending.Take();

    VERIFY_IS_TRUE(first.ResynchronizeIncomingClocks);
    VERIFY_IS_TRUE(first.RestartStoppedDiscovery);
    VERIFY_IS_TRUE(first.ReconnectDroppedDevices);

    // Taking it leaves nothing behind, so the worker does not run it a second time
    VERIFY_IS_FALSE(pending.HasWork());
    VERIFY_IS_FALSE(pending.Take().Any());
}


void BlePowerEventTests::TestResumeSettledBeforeResumedIsHandledKeepsTheClockReset()
{
    if (SkipIfPowerEventsDisabled())
    {
        return;
    }

    // The worker can be busy in a slow connect attempt for longer than it takes ResumeSettled to
    // arrive. Merging must not lose the clock reset Resumed asked for.
    MidiBlePowerEvents::PendingResumeWork pending{ };

    pending.Add(MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_Resumed));
    pending.Add(MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_ResumeSettled));

    auto const work = pending.Take();

    VERIFY_IS_TRUE(work.ResynchronizeIncomingClocks);
    VERIFY_IS_TRUE(work.RestartStoppedDiscovery);
    VERIFY_IS_TRUE(work.ReconnectDroppedDevices);

    // A ResumeSettled on its own, after the Resumed work was taken, still leaves the clocks alone
    pending.Add(MidiBlePowerEvents::WorkForPowerEvent(MidiSystemPowerEvent_ResumeSettled));

    VERIFY_IS_FALSE(pending.Take().ResynchronizeIncomingClocks);
}
