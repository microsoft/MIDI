// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "DockLayout.h"

#include <algorithm>
#include <stdexcept>

namespace docking
{
    namespace
    {
        std::unique_ptr<Node> Extract(_Inout_ std::unique_ptr<Node>& source, _In_ std::set<PaneId> const& selected)
        {
            if (!source) { return nullptr; }
            if (source->isGroup)
            {
                std::vector<PaneId> moved;
                for (auto const& pane : source->panes)
                {
                    if (selected.contains(pane)) { moved.push_back(pane); }
                }
                if (moved.empty()) { return nullptr; }
                if (moved.size() == source->panes.size()) { return std::move(source); }
                auto const active = *source->ActivePane();
                auto result = Layout::MakeGroup(std::move(moved));
                std::erase_if(source->panes, [&](auto const& pane) { return selected.contains(pane); });
                for (auto node : { source.get(), result.get() })
                {
                    auto found = std::find(node->panes.begin(), node->panes.end(), active);
                    node->active = found == node->panes.end() ? std::min(source->active, node->panes.size() - 1) :
                        static_cast<size_t>(found - node->panes.begin());
                }
                return result;
            }

            std::vector<std::unique_ptr<Node>> children;
            std::vector<double> weights;
            for (size_t i = 0; i < source->children.size(); ++i)
            {
                if (auto child = Extract(source->children[i], selected))
                {
                    children.push_back(std::move(child));
                    weights.push_back(source->weights[i]);
                }
            }
            if (children.empty()) { return nullptr; }
            auto result = Layout::MakeSplit(source->orientation, std::move(children), std::move(weights));
            if (std::all_of(source->children.begin(), source->children.end(), [](auto const& child) { return !child; }))
            {
                result->id = source->id;
                source.reset();
            }
            else
            {
                for (size_t i = source->children.size(); i-- > 0;)
                {
                    if (!source->children[i])
                    {
                        source->children.erase(source->children.begin() + static_cast<ptrdiff_t>(i));
                        source->weights.erase(source->weights.begin() + static_cast<ptrdiff_t>(i));
                    }
                }
            }
            return result;
        }
    }

    _Use_decl_annotations_
    void Layout::ConfigureMoveUnits(std::map<PaneId, std::set<PaneId>> const& definitions)
    {
        std::set<PaneId> seen;
        for (auto const& [owner, eligible] : definitions)
        {
            if (owner.empty()) { throw std::invalid_argument("Move unit owner is empty"); }
            for (auto const& pane : eligible)
            {
                if (pane.empty() || definitions.contains(pane) || !seen.insert(pane).second)
                {
                    throw std::invalid_argument("Move units overlap");
                }
            }
        }
        m_moveUnitDefinitions = definitions;
        std::erase_if(moveUnits, [&](auto const& entry) { return !definitions.contains(entry.first); });
        for (auto const& [owner, eligible] : definitions)
        {
            auto const place = Find(owner);
            if (!place && !moveUnits.contains(owner)) { continue; }
            auto [entry, added] = moveUnits.try_emplace(owner);
            if (added && place && !Window(place->window)->isMain)
            {
                auto const panes = Panes(place->window);
                auto const host = Window(place->window);
                auto const groupCount = Groups(place->window).size() + host->collapsed.size();
                bool const intact = FindNode(place->group)->panes.size() == 1 && groupCount <= 2;
                if (intact && std::all_of(panes.begin(), panes.end(), [&](auto const& pane) { return pane == owner || eligible.contains(pane); }))
                {
                    for (auto const& pane : panes)
                    {
                        if (pane != owner) { entry->second.insert(pane); }
                    }
                }
            }
            std::erase_if(entry->second, [&](auto const& pane) { return !eligible.contains(pane); });
        }
        TrimMoveUnits();
    }

    _Use_decl_annotations_
    bool Layout::AttachToMoveUnit(PaneId const& owner, PaneId const& pane)
    {
        auto const definition = m_moveUnitDefinitions.find(owner);
        auto const home = Find(owner);
        auto const place = Find(pane);
        if (definition == m_moveUnitDefinitions.end() || !definition->second.contains(pane) ||
            !home || !place || home->window != place->window)
        {
            return false;
        }
        moveUnits[owner].insert(pane);
        return true;
    }

    _Use_decl_annotations_
    bool Layout::IsMoveUnitMember(PaneId const& owner, PaneId const& pane) const
    {
        auto const found = moveUnits.find(owner);
        return found != moveUnits.end() && found->second.contains(pane);
    }

    _Use_decl_annotations_
    std::vector<PaneId> Layout::MovingPanes(std::vector<PaneId> const& selection) const
    {
        std::set<PaneId> selected(selection.begin(), selection.end());
        for (auto const& owner : selection)
        {
            if (auto unit = moveUnits.find(owner); unit != moveUnits.end())
            {
                for (auto const& pane : unit->second)
                {
                    if (Contains(pane)) { selected.insert(pane); }
                }
            }
        }
        return { selected.begin(), selected.end() };
    }

    _Use_decl_annotations_
    bool Layout::DragMovesWholeWindow(PaneId const& pane, bool wholeGroup) const
    {
        auto const place = Find(pane);
        if (!place) { return false; }
        auto const window = Window(place->window);
        if (window->isMain) { return false; }
        auto const selection = wholeGroup ? FindNode(place->group)->panes : std::vector<PaneId>{ pane };
        if (UsesMoveUnit(selection))
        {
            return MovingPanes(selection).size() == Panes(place->window).size();
        }
        return wholeGroup ? window->root && window->root->id == place->group : Panes(place->window).size() == 1;
    }

    _Use_decl_annotations_
    NodeId Layout::AttachedGroup(PaneId const& owner) const
    {
        auto const home = Find(owner);
        if (home)
        {
            for (auto group : Groups(home->window))
            {
                if (std::any_of(group->panes.begin(), group->panes.end(),
                    [&](auto const& pane) { return IsMoveUnitMember(owner, pane); }))
                {
                    return group->id;
                }
            }
        }
        return NoNode;
    }

    void Layout::TrimMoveUnits()
    {
        for (auto& [owner, members] : moveUnits)
        {
            auto const home = Find(owner);
            std::erase_if(members, [&](auto const& pane)
            {
                auto const place = Find(pane);
                return home && place && home->window != place->window;
            });
        }
    }

    _Use_decl_annotations_
    bool Layout::MoveUnitsAreValid(std::wstring* problem) const
    {
        std::set<PaneId> seen;
        for (auto const& [owner, members] : moveUnits)
        {
            auto const home = Find(owner);
            if (owner.empty())
            {
                if (problem) { *problem = L"move unit owner is empty"; }
                return false;
            }
            for (auto const& pane : members)
            {
                auto const place = Find(pane);
                if (pane.empty() || moveUnits.contains(pane) || !seen.insert(pane).second ||
                    (home && place && home->window != place->window))
                {
                    if (problem) { *problem = L"move unit members overlap or have different hosts"; }
                    return false;
                }
            }
        }
        return true;
    }

    _Use_decl_annotations_
    PaneId Layout::SoleMoveUnitOwner(NodeId group, std::set<PaneId> const& moving) const
    {
        auto const target = FindNode(group);
        PaneId result;
        if (!target) { return result; }
        for (auto const& [owner, members] : moveUnits)
        {
            if (std::any_of(target->panes.begin(), target->panes.end(), [&](auto const& pane)
                { return !moving.contains(pane) && (pane == owner || members.contains(pane)); }))
            {
                // Mixed targets must not choose one of several independent units.
                if (!result.empty()) { return {}; }
                result = owner;
            }
        }
        return result;
    }

    _Use_decl_annotations_
    void Layout::JoinMoveUnit(PaneId const& pane, PaneId const& owner)
    {
        for (auto& unit : moveUnits) { unit.second.erase(pane); }
        if (!owner.empty()) { AttachToMoveUnit(owner, pane); }
    }

    _Use_decl_annotations_
    bool Layout::UsesMoveUnit(std::vector<PaneId> const& selection) const
    {
        for (auto const& pane : selection)
        {
            if (moveUnits.contains(pane)) { return true; }
            for (auto const& [owner, members] : moveUnits)
            {
                if (members.contains(pane)) { return true; }
            }
            for (auto const& [owner, eligible] : m_moveUnitDefinitions)
            {
                if (eligible.contains(pane)) { return true; }
            }
        }
        return false;
    }

    _Use_decl_annotations_
    WindowId Layout::MoveSelection(std::vector<PaneId> const& selection, NodeId targetGroup,
        WindowId targetWindow, Side side, Placement const* floating, double share)
    {
        if (selection.empty()) { return NoWindow; }
        auto const moving = MovingPanes(selection);
        std::set<PaneId> selected(moving.begin(), moving.end());
        auto const first = Find(selection.front());
        if (!first) { return NoWindow; }
        auto const sourceId = first->window;
        for (auto const& pane : moving)
        {
            auto const place = Find(pane);
            if (!place || place->window != sourceId) { return NoWindow; }
        }
        auto source = Window(sourceId);
        auto const all = Panes(sourceId);
        bool const entireWindow = selected.size() == all.size();
        PaneId attachOwner;
        if (floating)
        {
            if (!source->isMain && entireWindow)
            {
                source->placement = *floating;
                return sourceId;
            }
        }
        else if (targetGroup != NoNode)
        {
            auto target = FindNode(targetGroup, &targetWindow);
            if (!target || !target->isGroup || IsCollapsed(targetGroup) ||
                std::all_of(target->panes.begin(), target->panes.end(), [&](auto const& pane) { return selected.contains(pane); }))
            {
                return NoWindow;
            }
            if (side == Side::Center)
            {
                if (std::all_of(moving.begin(), moving.end(), [&](auto const& pane)
                    { return std::find(target->panes.begin(), target->panes.end(), pane) != target->panes.end(); }))
                {
                    return NoWindow;
                }
                attachOwner = SoleMoveUnitOwner(targetGroup, selected);
            }
        }
        else if (!Window(targetWindow) || side == Side::Center || (targetWindow == sourceId && entireWindow))
        {
            return NoWindow;
        }

        auto payload = Extract(source->root, selected);
        std::vector<CollapsedGroup> collapsed;
        for (auto& old : source->collapsed)
        {
            if (auto group = Extract(old.group, selected))
            {
                CollapsedGroup part;
                part.group = std::move(group);
                part.edge = old.edge;
                part.size = old.size;
                part.beside = old.beside;
                part.side = old.side;
                part.share = old.share;
                collapsed.push_back(std::move(part));
            }
        }
        if (!payload)
        {
            payload = std::move(collapsed.front().group);
            collapsed.erase(collapsed.begin());
        }
        AssignIds(*payload);
        for (auto& [owner, members] : moveUnits)
        {
            if (!selected.contains(owner))
            {
                std::erase_if(members, [&](auto const& pane) { return selected.contains(pane); });
            }
        }
        for (auto const& pane : selected) { closedHints.erase(pane); }
        if (floating)
        {
            targetWindow = AddFloatingWindow(std::move(payload), *floating);
        }
        else if (targetGroup != NoNode)
        {
            auto const movedId = payload->id;
            InsertAt(std::move(payload), targetGroup, side);
            if (side != Side::Center && share > 0 && share < 1)
            {
                size_t index = 0;
                if (auto parent = Parent(movedId, &index))
                {
                    size_t const other = IsBefore(side) ? index + 1 : index - 1;
                    double const pair = parent->weights[index] + parent->weights[other];
                    parent->weights[index] = pair * share;
                    parent->weights[other] = pair * (1 - share);
                }
            }
        }
        else
        {
            InsertAtEdge(std::move(payload), targetWindow, side);
        }
        auto destination = Window(targetWindow);
        for (auto& part : collapsed)
        {
            AssignIds(*part.group);
            destination->collapsed.push_back(std::move(part));
        }
        if (!attachOwner.empty())
        {
            for (auto const& pane : selected) { AttachToMoveUnit(attachOwner, pane); }
        }
        Tidy();
        return targetWindow;
    }
}
