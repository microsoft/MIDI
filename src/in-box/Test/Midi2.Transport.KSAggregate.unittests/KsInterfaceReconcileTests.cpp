// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#include "pch.h"

#include "KsInterfaceReconcileTests.h"

using namespace WEX::Common;
using namespace WEX::Logging;

namespace
{
    // filter interface ids shaped like the ones the KS device watcher reports
    std::wstring const DeviceA{ L"\\\\?\\USB#VID_1234&PID_0001#A#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\GLOBAL" };
    std::wstring const DeviceB{ L"\\\\?\\USB#VID_1234&PID_0002#B#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\GLOBAL" };
    std::wstring const DeviceC{ L"\\\\?\\USB#VID_1234&PID_0003#C#{6994ad04-93ef-11d0-a3cc-00a0c9223196}\\GLOBAL" };

    bool PowerEventsEnabled()
    {
        if (!Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
        {
            Log::Comment(L"Feature_Servicing_MIDI2SystemPowerEvents is disabled. Skipping.");
            return false;
        }

        return true;
    }

    std::wstring ToUpper(_In_ std::wstring value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) { return static_cast<wchar_t>(::towupper(c)); });
        return value;
    }
}

void KsInterfaceReconcileTests::TestPlanRemovesOnlyInterfacesThatAreGone()
{
    if (!PowerEventsEnabled()) return;

    // B was unplugged while the PC was asleep, and the watcher never said so
    KsInterfaceReconcile::InterfaceIdSet const tracked{ DeviceA, DeviceB };
    KsInterfaceReconcile::InterfaceIdSet const present{ DeviceA };

    auto const plan = KsInterfaceReconcile::BuildPlan(tracked, present);

    VERIFY_ARE_EQUAL(static_cast<size_t>(1), plan.InterfacesToRemove.size());
    VERIFY_ARE_EQUAL(DeviceB, plan.InterfacesToRemove[0]);
    VERIFY_IS_TRUE(plan.InterfacesToAdd.empty());
}

void KsInterfaceReconcileTests::TestPlanAddsOnlyInterfacesNotTracked()
{
    if (!PowerEventsEnabled()) return;

    // C was plugged in while the PC was asleep
    KsInterfaceReconcile::InterfaceIdSet const tracked{ DeviceA };
    KsInterfaceReconcile::InterfaceIdSet const present{ DeviceA, DeviceC };

    auto const plan = KsInterfaceReconcile::BuildPlan(tracked, present);

    VERIFY_ARE_EQUAL(static_cast<size_t>(1), plan.InterfacesToAdd.size());
    VERIFY_ARE_EQUAL(DeviceC, plan.InterfacesToAdd[0]);
    VERIFY_IS_TRUE(plan.InterfacesToRemove.empty());
}

void KsInterfaceReconcileTests::TestPlanLeavesMatchingInterfacesAloneIgnoringCase()
{
    if (!PowerEventsEnabled()) return;

    // the endpoint names a filter in upper case, and the device query reports it in mixed case
    KsInterfaceReconcile::InterfaceIdSet const tracked{ ToUpper(DeviceA), ToUpper(DeviceB) };
    KsInterfaceReconcile::InterfaceIdSet const present{ DeviceA, DeviceB, L"" };

    auto const plan = KsInterfaceReconcile::BuildPlan(tracked, present);

    VERIFY_IS_TRUE(plan.IsEmpty());
}

void KsInterfaceReconcileTests::TestPlanIsEmptyOnceApplied()
{
    if (!PowerEventsEnabled()) return;

    KsInterfaceReconcile::InterfaceIdSet tracked{ DeviceA, DeviceB };
    KsInterfaceReconcile::InterfaceIdSet const present{ DeviceA, DeviceC };

    auto const first = KsInterfaceReconcile::BuildPlan(tracked, present);
    VERIFY_IS_FALSE(first.IsEmpty());

    for (auto const& id : first.InterfacesToRemove) { tracked.erase(id); }
    for (auto const& id : first.InterfacesToAdd) { tracked.insert(id); }

    // a duplicate resume event runs the comparison again, and there is nothing left to do
    auto const second = KsInterfaceReconcile::BuildPlan(tracked, present);
    VERIFY_IS_TRUE(second.IsEmpty());
}

void KsInterfaceReconcileTests::TestChangeLogReportsOnlyChangesAfterTheQuery()
{
    if (!PowerEventsEnabled()) return;

    KsInterfaceReconcile::InterfaceChangeLog log{ };

    // A arrived before the reconcile read the count, so the query's answer about it stands
    log.Record(DeviceA);
    auto const querySequence = log.Current();

    // while the query ran, the watcher added B and removed C. Recorded in upper case to show
    // the lookup ignores case like the rest of the comparison.
    log.Record(ToUpper(DeviceB));
    log.Record(DeviceC);

    VERIFY_IS_FALSE(log.ChangedSince(DeviceA, querySequence));
    VERIFY_IS_TRUE(log.ChangedSince(DeviceB, querySequence));
    VERIFY_IS_TRUE(log.ChangedSince(DeviceC, querySequence));

    // an interface the watcher never mentioned is decided by the query
    VERIFY_IS_FALSE(log.ChangedSince(L"\\\\?\\SWD#NEVER#SEEN", querySequence));

    // a later reconcile reads a newer count, and none of these are newer than it
    auto const nextQuerySequence = log.Current();
    VERIFY_IS_FALSE(log.ChangedSince(DeviceB, nextQuerySequence));
    VERIFY_IS_FALSE(log.ChangedSince(DeviceC, nextQuerySequence));
}
