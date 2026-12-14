// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "PaneRegistrations.h"

#include <atomic>
#include <stdexcept>

namespace docking
{
    namespace
    {
        uint64_t NextNumber() noexcept
        {
            static std::atomic<uint64_t> s_last{ 0 };
            return ++s_last;
        }
    }

    _Use_decl_annotations_
    PaneRegistration PaneRegistrations::Register(PaneId const& pane)
    {
        if (Withdrawn(pane))
        {
            throw std::logic_error("A withdrawn pane can't be registered again until it's retired");
        }

        auto& entry = m_entries[pane];

        if (entry.lineage == 0)
        {
            entry.lineage = NextNumber();
        }

        entry.registration = NextNumber();
        return Current(pane);
    }

    _Use_decl_annotations_
    PaneRegistration PaneRegistrations::Current(PaneId const& pane) const
    {
        auto it = m_entries.find(pane);

        if (it == m_entries.end())
        {
            return {};
        }

        return PaneRegistration{ pane, it->second.registration, it->second.opening };
    }

    _Use_decl_annotations_
    uint64_t PaneRegistrations::Opening(PaneId const& pane) const noexcept
    {
        auto it = m_entries.find(pane);
        return it == m_entries.end() ? 0 : it->second.opening;
    }

    _Use_decl_annotations_
    uint64_t PaneRegistrations::Lineage(PaneId const& pane) const noexcept
    {
        auto it = m_entries.find(pane);
        return it == m_entries.end() ? 0 : it->second.lineage;
    }

    _Use_decl_annotations_
    bool PaneRegistrations::Matches(PaneRegistration const& handle) const noexcept
    {
        auto it = m_entries.find(handle.id);

        if (!handle || it == m_entries.end())
        {
            return false;
        }

        auto const& entry = it->second;
        bool current = entry.registration == handle.registration && entry.opening == handle.opening;
        bool withdrawing = entry.withdrawnBy && entry.withdrawnBy->registration == handle.registration && entry.withdrawnBy->opening == handle.opening;
        return current || withdrawing;
    }

    _Use_decl_annotations_
    StagedOpenings PaneRegistrations::Stage(Layout const& before, Layout const& after) const
    {
        StagedOpenings staged;

        for (auto const& pane : after.AllPanes())
        {
            if (m_entries.contains(pane) && !before.Contains(pane))
            {
                staged[pane] = NextNumber();
            }
        }

        return staged;
    }

    _Use_decl_annotations_
    void PaneRegistrations::Publish(StagedOpenings const& staged)
    {
        for (auto const& [pane, opening] : staged)
        {
            // An id removed while the commit was being prepared stays removed.
            if (auto it = m_entries.find(pane); it != m_entries.end())
            {
                it->second.opening = opening;

                // Withdrawn while this commit placed it: the withdrawing handle still names it, but
                // its content stays out of every host.
                if (it->second.withdrawnBy)
                {
                    it->second.withheld = true;
                }
            }
        }
    }

    _Use_decl_annotations_
    bool PaneRegistrations::Withdraw(PaneRegistration const& handle, bool openingInFlight) noexcept
    {
        auto it = m_entries.find(handle.id);

        if (it == m_entries.end() || !Matches(handle))
        {
            return false;
        }

        auto& entry = it->second;

        if (!entry.withdrawnBy)
        {
            entry.withdrawnBy = Withdrawal{ handle.registration, handle.opening };
        }

        if (openingInFlight)
        {
            entry.withheld = true;
        }

        return true;
    }

    _Use_decl_annotations_
    bool PaneRegistrations::Withdrawn(PaneId const& pane) const noexcept
    {
        auto it = m_entries.find(pane);
        return it != m_entries.end() && it->second.withdrawnBy.has_value();
    }

    _Use_decl_annotations_
    bool PaneRegistrations::Withheld(PaneId const& pane) const noexcept
    {
        auto it = m_entries.find(pane);
        return it != m_entries.end() && it->second.withheld;
    }

    _Use_decl_annotations_
    bool PaneRegistrations::StripWithdrawn(Layout& incoming, Layout const& current) const
    {
        bool changed = false;

        for (auto const& [pane, entry] : m_entries)
        {
            if (entry.withdrawnBy && !current.Contains(pane) && incoming.Contains(pane))
            {
                incoming.Forget(pane);
                changed = true;
            }
        }

        return changed;
    }

    _Use_decl_annotations_
    void PaneRegistrations::Remove(PaneId const& pane) noexcept
    {
        m_entries.erase(pane);
    }
}
