// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// After the PC resumes, the KS and KS aggregate transports compare the KS filter interfaces they
// track with the ones present right now. A removal or arrival while the PC was asleep can be
// missed by the device watcher, which leaves an endpoint behind for a device that is gone, or
// no endpoint for a device that is there.
//
// Header only, with no KS, tracing or service dependency, so the tests can use it unchanged.
// Include windows.h first. Used by both the KS and the KS aggregate transports.

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace KsInterfaceReconcile
{
    // Device interface ids are compared without regard to case
    struct InterfaceIdLess
    {
        bool operator()(_In_ std::wstring const& a, _In_ std::wstring const& b) const noexcept
        {
            return CompareStringOrdinal(
                a.c_str(), static_cast<int>(a.size()),
                b.c_str(), static_cast<int>(b.size()),
                TRUE) == CSTR_LESS_THAN;
        }
    };

    using InterfaceIdSet = std::set<std::wstring, InterfaceIdLess>;

    struct Plan
    {
        // present now, and not tracked. These go through the transport's normal arrival path.
        std::vector<std::wstring> InterfacesToAdd{ };

        // tracked, and not present now. These go through the transport's normal removal path.
        std::vector<std::wstring> InterfacesToRemove{ };

        bool IsEmpty() const noexcept
        {
            return InterfacesToAdd.empty() && InterfacesToRemove.empty();
        }
    };

    // Counts the watcher's arrivals and removals, and remembers the count at each interface's
    // latest change. A reconcile reads Current() before it queries the present interfaces, then
    // skips any interface that ChangedSince() that count: the watcher's view of it is newer than
    // the query's. Not thread safe; the caller guards it with the lock its watcher handlers use.
    class InterfaceChangeLog
    {
    public:
        uint64_t Current() const noexcept
        {
            return m_sequence;
        }

        void Record(_In_ std::wstring const& interfaceId)
        {
            m_lastChange.insert_or_assign(interfaceId, ++m_sequence);
        }

        bool ChangedSince(_In_ std::wstring const& interfaceId, _In_ uint64_t const sequence) const
        {
            auto const change = m_lastChange.find(interfaceId);

            return change != m_lastChange.end() && change->second > sequence;
        }

    private:
        uint64_t m_sequence{ 0 };
        std::map<std::wstring, uint64_t, InterfaceIdLess> m_lastChange{ };
    };

    // Interfaces in both sets are left out of the plan, so an endpoint an app has open through
    // sleep is never torn down or created again. Empty ids are ignored.
    inline Plan BuildPlan(
        _In_ InterfaceIdSet const& trackedInterfaces,
        _In_ InterfaceIdSet const& presentInterfaces)
    {
        Plan plan{ };

        for (auto const& id : presentInterfaces)
        {
            if (!id.empty() && trackedInterfaces.find(id) == trackedInterfaces.end())
            {
                plan.InterfacesToAdd.push_back(id);
            }
        }

        for (auto const& id : trackedInterfaces)
        {
            if (!id.empty() && presentInterfaces.find(id) == presentInterfaces.end())
            {
                plan.InterfacesToRemove.push_back(id);
            }
        }

        return plan;
    }
}
