// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Which registration of a pane id, and which opening of it, a handle names, so an app can retire
// exactly the pane it created and never a later one with the same id. Plain C++, so the rules are
// testable without WinUI; DockManager keeps one of these beside its pane specs.

#pragma once

#include "DockLayout.h"

#include <cstdint>
#include <map>
#include <optional>

namespace docking
{
    // One registration of a pane and its current opening. The numbers come from one process-wide
    // counter: never 0 and never reused, so a handle from another manager, an earlier registration,
    // or an earlier opening never matches.
    struct PaneRegistration
    {
        PaneId id;

        // New on every registration of the id.
        uint64_t registration = 0;

        // New each time a layout commit places the pane when it wasn't placed before; 0 until then.
        // Moving or closing it doesn't change it.
        uint64_t opening = 0;

        explicit operator bool() const noexcept { return registration != 0; }
        bool operator==(PaneRegistration const&) const = default;
    };

    // Openings a commit makes, kept until the commit can no longer roll back.
    using StagedOpenings = std::map<PaneId, uint64_t>;

    class PaneRegistrations
    {
    public:
        // A new registration of the id. Throws std::logic_error for a withdrawn id: it can't be
        // replaced until it's retired.
        PaneRegistration Register(_In_ PaneId const& pane);

        // The current handle; empty when the id isn't registered.
        PaneRegistration Current(_In_ PaneId const& pane) const;

        // The id's current opening number; 0 when it isn't registered or hasn't been placed.
        uint64_t Opening(_In_ PaneId const& pane) const noexcept;

        // The id's lineage: new when the id is registered while it isn't (the first time, or after
        // Remove), and kept when a registered id is registered again (a spec update). 0 when it
        // isn't registered. With the opening, it names one pane even before it's placed, so a step
        // made for a pane never acts on a later registration of its id.
        uint64_t Lineage(_In_ PaneId const& pane) const noexcept;

        // Whether the handle names the current registration and opening, or is the handle that
        // withdrew the registration.
        bool Matches(_In_ PaneRegistration const& handle) const noexcept;

        // New openings for the registered panes `after` places and `before` doesn't. Nothing is
        // current until Publish.
        StagedOpenings Stage(_In_ Layout const& before, _In_ Layout const& after) const;
        void Publish(_In_ StagedOpenings const& staged);

        // Marks a matching handle's registration withdrawn: it stays registered, but it can't be
        // placed again or registered again until it's removed. False when the handle doesn't match.
        // openingInFlight: a commit that's still running places the pane when it wasn't placed, so
        // the withdrawal also withholds its content.
        bool Withdraw(_In_ PaneRegistration const& handle, _In_ bool openingInFlight = false) noexcept;
        bool Withdrawn(_In_ PaneId const& pane) const noexcept;

        // A withdrawn pane that a commit placed anyway (it was withdrawn while that commit ran):
        // its cached content must never be handed to a host. It stays withheld until it's removed.
        bool Withheld(_In_ PaneId const& pane) const noexcept;

        // Takes each withdrawn pane `current` doesn't place out of `incoming` (Layout::Forget), so no
        // commit can bring it back. True when anything was taken out.
        bool StripWithdrawn(_Inout_ Layout& incoming, _In_ Layout const& current) const;

        // Forgets the id: its numbers and its withdrawal.
        void Remove(_In_ PaneId const& pane) noexcept;

    private:
        // The numbers of the handle that withdrew a registration; the id is the entry's key.
        struct Withdrawal
        {
            uint64_t registration = 0;
            uint64_t opening = 0;
        };

        struct Entry
        {
            uint64_t lineage = 0;
            uint64_t registration = 0;
            uint64_t opening = 0;
            std::optional<Withdrawal> withdrawnBy;
            bool withheld = false;
        };

        std::map<PaneId, Entry> m_entries;
    };
}
