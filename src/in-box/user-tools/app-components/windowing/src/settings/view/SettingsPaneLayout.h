// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "DockLayout.h"
#include <algorithm>

namespace settingskit::ui
{
    inline docking::NodeId SettingsPageGroup(_In_ docking::Layout const& layout, _In_ docking::PaneId const& owner)
    {
        auto const home = layout.Find(owner);
        if (!home) { return docking::NoNode; }
        for (auto const group : layout.Groups(home->window))
        {
            if (group->id != home->group && std::any_of(group->panes.begin(), group->panes.end(),
                [&](auto const& pane) { return layout.IsMoveUnitMember(owner, pane); }))
            {
                return group->id;
            }
        }
        return docking::NoNode;
    }

    inline docking::NodeId CollapsedSettingsPageGroup(_In_ docking::Layout const& layout, _In_ docking::PaneId const& owner)
    {
        auto const home = layout.Find(owner);
        auto const host = home ? layout.Window(home->window) : nullptr;
        if (!host) { return docking::NoNode; }
        for (auto const& hidden : host->collapsed)
        {
            if (hidden.group && std::any_of(hidden.group->panes.begin(), hidden.group->panes.end(),
                [&](auto const& pane) { return layout.IsMoveUnitMember(owner, pane); }))
            {
                return hidden.group->id;
            }
        }
        return docking::NoNode;
    }

    inline bool PlaceSettingsPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& owner,
        _In_ docking::PaneId const& pane, _In_ double pageShare)
    {
        auto const home = layout.Find(owner);
        if (!home || layout.Contains(pane)) { return false; }
        if (home->collapsed && !layout.Expand(home->group)) { return false; }
        auto group = SettingsPageGroup(layout, owner);
        if (group == docking::NoNode)
        {
            // A visible page group wins. Otherwise a collapsed one comes back before a new one is made.
            auto const hidden = CollapsedSettingsPageGroup(layout, owner);
            if (hidden != docking::NoNode && layout.Expand(hidden)) { group = SettingsPageGroup(layout, owner); }
        }
        bool const placed = group == docking::NoNode ?
            layout.OpenBeside(pane, owner, docking::Side::Right, pageShare) : layout.AddTab(pane, group);
        if (!placed || !layout.AttachToMoveUnit(owner, pane)) { return false; }
        layout.closedHints.erase(pane);
        return true;
    }

    inline bool OpenSettingsPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& owner,
        _In_ docking::PaneId const& pane, _In_ double pageShare,
        _In_ std::function<bool(docking::Layout&, docking::PaneId const&)> const& placeOwner)
    {
        if (layout.Contains(pane)) { return layout.Activate(pane); }
        if (!layout.Contains(owner) && !layout.Open(owner, placeOwner)) { return false; }
        return PlaceSettingsPane(layout, owner, pane, pageShare);
    }

    // A page someone just closed, back beside the owner (PaneSpec::returnOnClose): only a page that
    // was torn off, while the owner is open and not collapsed. A page closed while attached stays
    // closed. The page group keeps showing the tab it showed.
    inline bool ReturnSettingsPane(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& owner,
        _In_ docking::PaneId const& pane, _In_ double pageShare)
    {
        auto const home = layout.Find(owner);
        if (!home || home->collapsed || layout.Contains(pane) || layout.IsMoveUnitMember(owner, pane)) { return false; }
        auto const group = SettingsPageGroup(layout, owner);
        auto const node = group == docking::NoNode ? nullptr : layout.FindNode(group);
        auto const shown = node && node->ActivePane() ? std::optional<docking::PaneId>(*node->ActivePane()) : std::nullopt;
        if (!PlaceSettingsPane(layout, owner, pane, pageShare)) { return false; }
        if (shown) { layout.Activate(*shown); }
        return true;
    }

    inline bool ShowSettingsPanes(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& owner,
        _In_ std::vector<docking::PaneId> const& wanted, _In_ docking::PaneId const& active, _In_ double pageShare)
    {
        if (!layout.Contains(owner)) { return false; }
        for (auto const& pane : wanted)
        {
            if (layout.Contains(pane)) { continue; }
            if (!PlaceSettingsPane(layout, owner, pane, pageShare))
            {
                return false;
            }
        }
        auto const unit = layout.moveUnits.find(owner);
        if (unit != layout.moveUnits.end())
        {
            auto const members = unit->second;
            for (auto const& pane : members)
            {
                if (std::find(wanted.begin(), wanted.end(), pane) == wanted.end()) { layout.Close(pane); }
            }
        }
        layout.Activate(active);
        return true;
    }
}
