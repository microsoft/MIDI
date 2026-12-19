// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The dock model. See DockLayout.h for what each operation does.

#include "pch.h"
#include "DockLayout.h"

#include <algorithm>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

namespace docking
{
    namespace
    {
        void CollectPanes(_In_ Node const& node, _Inout_ std::vector<PaneId>& out)
        {
            if (node.isGroup)
            {
                out.insert(out.end(), node.panes.begin(), node.panes.end());
                return;
            }

            for (auto const& child : node.children)
            {
                CollectPanes(*child, out);
            }
        }

        void CollectGroups(_In_ Node const& node, _Inout_ std::vector<Node const*>& out)
        {
            if (node.isGroup)
            {
                out.push_back(&node);
                return;
            }

            for (auto const& child : node.children)
            {
                CollectGroups(*child, out);
            }
        }

        Node* FindIn(_In_opt_ Node* node, _In_ NodeId id)
        {
            if (!node)
            {
                return nullptr;
            }

            if (node->id == id)
            {
                return node;
            }

            for (auto& child : node->children)
            {
                if (auto found = FindIn(child.get(), id))
                {
                    return found;
                }
            }

            return nullptr;
        }

        Node* ParentIn(_In_opt_ Node* node, _In_ NodeId id, _Out_opt_ size_t* index)
        {
            if (!node || node->isGroup)
            {
                return nullptr;
            }

            for (size_t i = 0; i < node->children.size(); i++)
            {
                if (node->children[i]->id == id)
                {
                    if (index)
                    {
                        *index = i;
                    }

                    return node;
                }

                if (auto found = ParentIn(node->children[i].get(), id, index))
                {
                    return found;
                }
            }

            return nullptr;
        }

        bool FindPaneIn(_In_opt_ Node const* node, _In_ PaneId const& pane, _Inout_ NodeId& group, _Inout_ size_t& index)
        {
            if (!node)
            {
                return false;
            }

            if (node->isGroup)
            {
                auto it = std::find(node->panes.begin(), node->panes.end(), pane);

                if (it == node->panes.end())
                {
                    return false;
                }

                group = node->id;
                index = static_cast<size_t>(it - node->panes.begin());
                return true;
            }

            for (auto const& child : node->children)
            {
                if (FindPaneIn(child.get(), pane, group, index))
                {
                    return true;
                }
            }

            return false;
        }

        double Sum(_In_ std::vector<double> const& values)
        {
            return std::accumulate(values.begin(), values.end(), 0.0);
        }

        // Weights are kept so they add up to the number of children, which keeps them readable
        // in a layout file (1, 1 rather than 0.000213, 0.000213).
        void ScaleWeights(_Inout_ std::vector<double>& weights)
        {
            double sum = Sum(weights);

            if (sum <= 0)
            {
                std::fill(weights.begin(), weights.end(), 1.0);
                return;
            }

            double scale = static_cast<double>(weights.size()) / sum;

            for (auto& w : weights)
            {
                w *= scale;
            }
        }

        std::unique_ptr<Node> TidyNode(_In_ std::unique_ptr<Node> node)
        {
            if (!node)
            {
                return nullptr;
            }

            if (node->isGroup)
            {
                if (node->panes.empty())
                {
                    return nullptr;
                }

                node->active = std::min(node->active, node->panes.size() - 1);
                node->children.clear();
                node->weights.clear();
                return node;
            }

            node->weights.resize(node->children.size(), 1.0);
            std::vector<std::unique_ptr<Node>> kids;
            std::vector<double> weights;

            for (size_t i = 0; i < node->children.size(); i++)
            {
                double weight = node->weights[i] > 0 ? node->weights[i] : 1.0;
                auto child = TidyNode(std::move(node->children[i]));

                if (!child)
                {
                    continue;
                }

                if (!child->isGroup && child->orientation == node->orientation)
                {
                    double sum = Sum(child->weights);

                    for (size_t j = 0; j < child->children.size(); j++)
                    {
                        kids.push_back(std::move(child->children[j]));
                        weights.push_back(weight * child->weights[j] / sum);
                    }
                }
                else
                {
                    kids.push_back(std::move(child));
                    weights.push_back(weight);
                }
            }

            if (kids.empty())
            {
                return nullptr;
            }

            if (kids.size() == 1)
            {
                return std::move(kids[0]);
            }

            node->children = std::move(kids);
            node->weights = std::move(weights);
            ScaleWeights(node->weights);
            node->panes.clear();
            return node;
        }
    }

    _Use_decl_annotations_
    Orientation OrientationFor(Side side)
    {
        return (side == Side::Left || side == Side::Right) ? Orientation::Horizontal : Orientation::Vertical;
    }

    _Use_decl_annotations_
    bool IsBefore(Side side)
    {
        return side == Side::Left || side == Side::Top;
    }

    // ------------------------------------------------------------------ Node, DockWindow

    std::unique_ptr<Node> Node::Clone() const
    {
        auto copy = std::make_unique<Node>();
        copy->id = id;
        copy->isGroup = isGroup;
        copy->panes = panes;
        copy->active = active;
        copy->orientation = orientation;
        copy->weights = weights;

        for (auto const& child : children)
        {
            copy->children.push_back(child->Clone());
        }

        return copy;
    }

    PaneId const* Node::ActivePane() const
    {
        if (!isGroup || panes.empty())
        {
            return nullptr;
        }

        return &panes[std::min(active, panes.size() - 1)];
    }

    bool DockWindow::HasSingleFloatingTab() const noexcept
    {
        return !isMain && collapsed.empty() && root && root->isGroup && root->panes.size() == 1;
    }

    _Use_decl_annotations_
    PaneId const& Layout::FilledPane(DockWindow const& window, bool fillSingleTab) const noexcept
    {
        if (window.filled.empty() && fillSingleTab && window.HasSingleFloatingTab())
        {
            auto const& pane = window.root->panes.front();
            if (!showSingleTab.contains(pane)) { return pane; }
        }
        return window.filled;
    }

    std::unique_ptr<DockWindow> DockWindow::Clone() const
    {
        auto copy = std::make_unique<DockWindow>();
        copy->id = id;
        copy->isMain = isMain;
        copy->name = name;
        copy->pinned = pinned;
        copy->placement = placement;
        copy->filled = filled;

        if (root)
        {
            copy->root = root->Clone();
        }

        for (auto const& c : collapsed)
        {
            CollapsedGroup cc;
            cc.group = c.group ? c.group->Clone() : nullptr;
            cc.edge = c.edge;
            cc.size = c.size;
            cc.beside = c.beside;
            cc.side = c.side;
            cc.share = c.share;
            copy->collapsed.push_back(std::move(cc));
        }

        return copy;
    }

    // ------------------------------------------------------------------ Layout: construction

    Layout::Layout()
    {
        auto main = std::make_unique<docking::DockWindow>();
        main->id = m_nextWindow++;
        main->isMain = true;
        m_windows.push_back(std::move(main));
    }

    _Use_decl_annotations_
    Layout::Layout(Layout const& other)
    {
        *this = other;
    }

    _Use_decl_annotations_
    Layout& Layout::operator=(Layout const& other)
    {
        if (this == &other)
        {
            return *this;
        }

        name = other.name;
        outside = other.outside;
        closedHints = other.closedHints;
        showSingleTab = other.showSingleTab;
        moveUnits = other.moveUnits;
        lastFloating = other.lastFloating;
        m_moveUnitDefinitions = other.m_moveUnitDefinitions;
        m_nextNode = other.m_nextNode;
        m_nextWindow = other.m_nextWindow;
        m_windows.clear();

        for (auto const& window : other.m_windows)
        {
            m_windows.push_back(window->Clone());
        }

        return *this;
    }

    _Use_decl_annotations_
    std::unique_ptr<Node> Layout::MakeGroup(std::vector<PaneId> panes, size_t active)
    {
        auto node = std::make_unique<Node>();
        node->isGroup = true;
        node->panes = std::move(panes);
        node->active = active;
        return node;
    }

    _Use_decl_annotations_
    std::unique_ptr<Node> Layout::MakeSplit(Orientation orientation, std::vector<std::unique_ptr<Node>> children, std::vector<double> weights)
    {
        auto node = std::make_unique<Node>();
        node->isGroup = false;
        node->orientation = orientation;
        weights.resize(children.size(), 1.0);
        node->children = std::move(children);
        node->weights = std::move(weights);
        return node;
    }

    _Use_decl_annotations_
    void Layout::AssignIds(Node& node)
    {
        if (node.id == NoNode)
        {
            node.id = m_nextNode++;
        }
        else
        {
            m_nextNode = std::max(m_nextNode, node.id + 1);
        }

        for (auto& child : node.children)
        {
            AssignIds(*child);
        }
    }

    _Use_decl_annotations_
    void Layout::SetMainRoot(std::unique_ptr<Node> root)
    {
        if (root)
        {
            AssignIds(*root);
        }

        MainWindow()->root = std::move(root);
        Tidy();
    }

    _Use_decl_annotations_
    WindowId Layout::AddFloatingWindow(std::unique_ptr<Node> root, Placement const& placement, std::wstring windowName)
    {
        if (!root)
        {
            return NoWindow;
        }

        AssignIds(*root);
        auto window = std::make_unique<docking::DockWindow>();
        window->id = m_nextWindow++;
        window->placement = placement;
        window->name = std::move(windowName);
        window->root = std::move(root);
        WindowId id = window->id;
        m_windows.push_back(std::move(window));
        Tidy();
        return Window(id) ? id : NoWindow;
    }

    // ------------------------------------------------------------------ Layout: queries

    _Use_decl_annotations_
    DockWindow* Layout::Window(WindowId id)
    {
        for (auto& window : m_windows)
        {
            if (window->id == id)
            {
                return window.get();
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    DockWindow const* Layout::Window(WindowId id) const
    {
        return const_cast<Layout*>(this)->Window(id);
    }

    DockWindow* Layout::MainWindow()
    {
        return m_windows.front().get();
    }

    DockWindow const* Layout::MainWindow() const
    {
        return m_windows.front().get();
    }

    _Use_decl_annotations_
    std::optional<PanePlace> Layout::Find(PaneId const& pane) const
    {
        for (auto const& window : m_windows)
        {
            NodeId group = NoNode;
            size_t index = 0;

            if (FindPaneIn(window->root.get(), pane, group, index))
            {
                return PanePlace{ window->id, group, index };
            }

            for (auto const& c : window->collapsed)
            {
                if (FindPaneIn(c.group.get(), pane, group, index))
                {
                    return PanePlace{ window->id, group, index, true };
                }
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool Layout::IsCollapsed(NodeId group) const
    {
        return Collapsed(group) != nullptr;
    }

    _Use_decl_annotations_
    CollapsedGroup const* Layout::Collapsed(NodeId group, WindowId* window) const
    {
        for (auto const& w : m_windows)
        {
            for (auto const& c : w->collapsed)
            {
                if (c.group && c.group->id == group)
                {
                    if (window)
                    {
                        *window = w->id;
                    }

                    return &c;
                }
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    Side Layout::NearestEdge(NodeId group) const
    {
        // The group's share of the window, as a rectangle in a unit square.
        struct Box { double x, y, w, h; };
        std::function<bool(Node const&, Box, Box&)> locate = [&](Node const& node, Box box, Box& out) -> bool
        {
            if (node.id == group)
            {
                out = box;
                return true;
            }

            if (node.isGroup)
            {
                return false;
            }

            double total = Sum(node.weights);
            double at = 0;

            for (size_t i = 0; i < node.children.size(); i++)
            {
                double part = node.weights[i] / total;
                Box child = node.orientation == Orientation::Horizontal
                    ? Box{ box.x + box.w * at, box.y, box.w * part, box.h }
                    : Box{ box.x, box.y + box.h * at, box.w, box.h * part };
                at += part;

                if (locate(*node.children[i], child, out))
                {
                    return true;
                }
            }

            return false;
        };

        for (auto const& w : m_windows)
        {
            Box box{};

            if (w->root && locate(*w->root, Box{ 0, 0, 1, 1 }, box))
            {
                // Of the closest edges, the one the group runs along the most. A group running the
                // whole width (or height) of the window goes to the top or bottom (left or right).
                bool wide = box.x < 1e-9 && box.x + box.w > 1 - 1e-9;
                bool tall = box.y < 1e-9 && box.y + box.h > 1 - 1e-9;
                struct Edge { double distance; double along; Side side; };
                std::vector<Edge> edges;

                if (!wide || tall)
                {
                    edges.push_back({ box.x, box.h, Side::Left });
                    edges.push_back({ 1 - (box.x + box.w), box.h, Side::Right });
                }

                if (!tall || wide)
                {
                    edges.push_back({ 1 - (box.y + box.h), box.w, Side::Bottom });
                    edges.push_back({ box.y, box.w, Side::Top });
                }

                auto best = edges.front();

                for (auto const& e : edges)
                {
                    if (e.distance < best.distance - 1e-9 || (std::abs(e.distance - best.distance) <= 1e-9 && e.along > best.along + 1e-9))
                    {
                        best = e;
                    }
                }

                return best.side;
            }
        }

        return Side::Left;
    }

    _Use_decl_annotations_
    Node* Layout::FindNode(NodeId id, WindowId* window)
    {
        if (id == NoNode)
        {
            return nullptr;
        }

        for (auto& w : m_windows)
        {
            if (auto found = FindIn(w->root.get(), id))
            {
                if (window)
                {
                    *window = w->id;
                }

                return found;
            }

            for (auto& c : w->collapsed)
            {
                if (c.group && c.group->id == id)
                {
                    if (window)
                    {
                        *window = w->id;
                    }

                    return c.group.get();
                }
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    Node const* Layout::FindNode(NodeId id, WindowId* window) const
    {
        return const_cast<Layout*>(this)->FindNode(id, window);
    }

    _Use_decl_annotations_
    Node* Layout::Parent(NodeId id, size_t* index)
    {
        for (auto& w : m_windows)
        {
            if (auto found = ParentIn(w->root.get(), id, index))
            {
                return found;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::vector<Node const*> Layout::Groups(WindowId window) const
    {
        std::vector<Node const*> out;
        auto w = Window(window);

        if (w && w->root)
        {
            CollectGroups(*w->root, out);
        }

        return out;
    }

    _Use_decl_annotations_
    std::vector<PaneId> Layout::Panes(WindowId window) const
    {
        std::vector<PaneId> out;
        auto w = Window(window);

        if (w && w->root)
        {
            CollectPanes(*w->root, out);
        }

        if (w)
        {
            for (auto const& c : w->collapsed)
            {
                CollectPanes(*c.group, out);
            }
        }

        return out;
    }

    _Use_decl_annotations_
    std::wstring Layout::PaneSetNameFor(WindowId window, std::vector<PaneSetName> const& names) const
    {
        auto w = Window(window);

        if (!w || w->isMain || !w->name.empty() || names.empty())
        {
            return {};
        }

        auto const list = Panes(window);
        std::set<PaneId> const panes(list.begin(), list.end());

        for (auto const& named : names)
        {
            if (!named.panes.empty() && named.panes == panes)
            {
                return named.name;
            }
        }

        return {};
    }

    std::vector<PaneId> Layout::AllPanes() const
    {
        std::vector<PaneId> out;

        for (auto const& w : m_windows)
        {
            auto panes = Panes(w->id);
            out.insert(out.end(), panes.begin(), panes.end());
        }

        return out;
    }

    // ------------------------------------------------------------------ Layout: take and insert

    _Use_decl_annotations_
    std::unique_ptr<Node> Layout::TakePane(PaneId const& pane)
    {
        auto place = Find(pane);

        if (!place)
        {
            return nullptr;
        }

        auto group = FindNode(place->group);
        PaneId active = group->ActivePane() ? *group->ActivePane() : PaneId{};
        group->panes.erase(group->panes.begin() + static_cast<ptrdiff_t>(place->index));

        if (!group->panes.empty())
        {
            auto it = std::find(group->panes.begin(), group->panes.end(), active);
            group->active = it != group->panes.end() ? static_cast<size_t>(it - group->panes.begin()) : std::min(place->index, group->panes.size() - 1);
        }

        auto result = MakeGroup({ pane });
        AssignIds(*result);
        return result;
    }

    _Use_decl_annotations_
    std::unique_ptr<Node> Layout::TakeGroup(NodeId groupId)
    {
        size_t index = 0;

        if (auto parent = Parent(groupId, &index))
        {
            auto node = std::move(parent->children[index]);
            parent->children.erase(parent->children.begin() + static_cast<ptrdiff_t>(index));
            parent->weights.erase(parent->weights.begin() + static_cast<ptrdiff_t>(index));
            return node;
        }

        for (auto& w : m_windows)
        {
            if (w->root && w->root->id == groupId)
            {
                return std::move(w->root);
            }

            for (auto it = w->collapsed.begin(); it != w->collapsed.end(); ++it)
            {
                if (it->group && it->group->id == groupId)
                {
                    auto node = std::move(it->group);
                    w->collapsed.erase(it);
                    return node;
                }
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::unique_ptr<Node> Layout::TakeWindowRoot(WindowId window)
    {
        auto w = Window(window);
        return w ? std::move(w->root) : nullptr;
    }

    _Use_decl_annotations_
    bool Layout::InsertAt(std::unique_ptr<Node> payload, NodeId targetGroup, Side side)
    {
        WindowId windowId = NoWindow;
        auto target = FindNode(targetGroup, &windowId);

        // The target may be a split when a collapsed group docks back beside part of the tree.
        if (!payload || !target || IsCollapsed(targetGroup) || (side == Side::Center && !target->isGroup))
        {
            return false;
        }

        AssignIds(*payload);

        if (side == Side::Center)
        {
            std::vector<PaneId> panes;
            CollectPanes(*payload, panes);
            std::vector<Node const*> groups;
            CollectGroups(*payload, groups);
            PaneId show = !groups.empty() && groups.front()->ActivePane() ? *groups.front()->ActivePane() : panes.front();
            target->panes.insert(target->panes.end(), panes.begin(), panes.end());
            auto it = std::find(target->panes.begin(), target->panes.end(), show);
            target->active = static_cast<size_t>(it - target->panes.begin());
            return true;
        }

        auto orientation = OrientationFor(side);
        bool before = IsBefore(side);
        size_t index = 0;
        auto parent = Parent(targetGroup, &index);

        if (parent && parent->orientation == orientation)
        {
            double half = parent->weights[index] / 2;
            parent->weights[index] = half;
            size_t at = before ? index : index + 1;
            parent->children.insert(parent->children.begin() + static_cast<ptrdiff_t>(at), std::move(payload));
            parent->weights.insert(parent->weights.begin() + static_cast<ptrdiff_t>(at), half);
            return true;
        }

        std::unique_ptr<Node>& slot = parent ? parent->children[index] : Window(windowId)->root;
        auto old = std::move(slot);
        std::vector<std::unique_ptr<Node>> kids;

        if (before)
        {
            kids.push_back(std::move(payload));
            kids.push_back(std::move(old));
        }
        else
        {
            kids.push_back(std::move(old));
            kids.push_back(std::move(payload));
        }

        slot = MakeSplit(orientation, std::move(kids), { 1, 1 });
        AssignIds(*slot);
        return true;
    }

    _Use_decl_annotations_
    bool Layout::InsertAtEdge(std::unique_ptr<Node> payload, WindowId windowId, Side side)
    {
        auto window = Window(windowId);

        if (!payload || !window || side == Side::Center)
        {
            return false;
        }

        AssignIds(*payload);

        if (!window->root)
        {
            window->root = std::move(payload);
            return true;
        }

        auto orientation = OrientationFor(side);
        bool before = IsBefore(side);
        auto& root = window->root;

        // A new piece along an edge gets about a quarter of the window.
        if (!root->isGroup && root->orientation == orientation)
        {
            double weight = Sum(root->weights) / 3;
            size_t at = before ? 0 : root->children.size();
            root->children.insert(root->children.begin() + static_cast<ptrdiff_t>(at), std::move(payload));
            root->weights.insert(root->weights.begin() + static_cast<ptrdiff_t>(at), weight);
            return true;
        }

        auto old = std::move(root);
        std::vector<std::unique_ptr<Node>> kids;
        std::vector<double> weights;

        if (before)
        {
            kids.push_back(std::move(payload));
            kids.push_back(std::move(old));
            weights = { 1, 3 };
        }
        else
        {
            kids.push_back(std::move(old));
            kids.push_back(std::move(payload));
            weights = { 3, 1 };
        }

        root = MakeSplit(orientation, std::move(kids), std::move(weights));
        AssignIds(*root);
        return true;
    }

    void Layout::Tidy()
    {
        for (auto& window : m_windows)
        {
            window->root = TidyNode(std::move(window->root));

            for (auto& c : window->collapsed)
            {
                c.group = TidyNode(std::move(c.group));
            }

            std::erase_if(window->collapsed, [](CollapsedGroup const& c) { return !c.group; });

            // A floating window always shows something docked.
            if (!window->isMain && !window->root && !window->collapsed.empty())
            {
                auto groups = std::move(window->collapsed);
                window->collapsed.clear();
                window->root = std::move(groups.front().group);

                for (size_t i = 1; i < groups.size(); i++)
                {
                    InsertAtEdge(std::move(groups[i].group), window->id, groups[i].edge);
                }

                window->root = TidyNode(std::move(window->root));
            }

            if (!window->filled.empty())
            {
                auto place = Find(window->filled);

                if (!place || place->window != window->id || place->collapsed)
                {
                    window->filled.clear();
                }
            }
        }

        std::erase_if(m_windows, [](auto const& w) { return !w->isMain && !w->root; });
        TrimMoveUnits();
    }

    // ------------------------------------------------------------------ Layout: operations

    _Use_decl_annotations_
    bool Layout::Dock(PaneId const& pane, NodeId targetGroup, Side side)
    {
        if (UsesMoveUnit({ pane }))
        {
            return MoveSelection({ pane }, targetGroup, NoWindow, side, nullptr) != NoWindow;
        }
        auto place = Find(pane);
        auto target = FindNode(targetGroup);

        if (!place || !target || !target->isGroup || IsCollapsed(targetGroup))
        {
            return false;
        }

        if (place->group == targetGroup && (side == Side::Center || target->panes.size() == 1))
        {
            return false;
        }

        closedHints.erase(pane);
        auto payload = TakePane(pane);
        InsertAt(std::move(payload), targetGroup, side);
        Activate(pane);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::DockGroup(NodeId sourceGroup, NodeId targetGroup, Side side)
    {
        auto source = FindNode(sourceGroup);
        auto target = FindNode(targetGroup);

        if (sourceGroup == targetGroup || !source || !source->isGroup || !target || !target->isGroup || IsCollapsed(targetGroup))
        {
            return false;
        }

        if (UsesMoveUnit(source->panes))
        {
            return MoveSelection(source->panes, targetGroup, NoWindow, side, nullptr) != NoWindow;
        }
        auto payload = TakeGroup(sourceGroup);
        InsertAt(std::move(payload), targetGroup, side);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::DockWindowInto(WindowId source, NodeId targetGroup, Side side)
    {
        auto window = Window(source);
        WindowId targetWindow = NoWindow;
        auto target = FindNode(targetGroup, &targetWindow);

        if (!window || window->isMain || !window->root || !target || !target->isGroup || targetWindow == source || IsCollapsed(targetGroup))
        {
            return false;
        }

        if (UsesMoveUnit(Panes(source)))
        {
            return MoveSelection(Panes(source), targetGroup, NoWindow, side, nullptr) != NoWindow;
        }
        auto payload = TakeWindowRoot(source);
        InsertAt(std::move(payload), targetGroup, side);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::DockToEdge(PaneId const& pane, WindowId target, Side side)
    {
        if (UsesMoveUnit({ pane }))
        {
            return side != Side::Center && MoveSelection({ pane }, NoNode, target, side, nullptr) != NoWindow;
        }
        auto place = Find(pane);
        auto window = Window(target);

        if (!place || !window || side == Side::Center)
        {
            return false;
        }

        if (place->window == target && Panes(target).size() == 1)
        {
            return false;
        }

        closedHints.erase(pane);
        auto payload = TakePane(pane);
        InsertAtEdge(std::move(payload), target, side);
        Activate(pane);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::DockGroupToEdge(NodeId sourceGroup, WindowId target, Side side)
    {
        auto source = FindNode(sourceGroup);
        auto window = Window(target);

        if (!source || !source->isGroup || !window || side == Side::Center || (window->root && window->root->id == sourceGroup))
        {
            return false;
        }

        if (UsesMoveUnit(source->panes))
        {
            return MoveSelection(source->panes, NoNode, target, side, nullptr) != NoWindow;
        }
        auto payload = TakeGroup(sourceGroup);
        InsertAtEdge(std::move(payload), target, side);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::DockWindowToEdge(WindowId source, WindowId target, Side side)
    {
        auto from = Window(source);

        if (source == target || !from || from->isMain || !from->root || !Window(target) || side == Side::Center)
        {
            return false;
        }

        if (UsesMoveUnit(Panes(source)))
        {
            return MoveSelection(Panes(source), NoNode, target, side, nullptr) != NoWindow;
        }
        auto payload = TakeWindowRoot(source);
        InsertAtEdge(std::move(payload), target, side);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    WindowId Layout::Float(PaneId const& pane, Placement const& placement)
    {
        if (UsesMoveUnit({ pane }))
        {
            return MoveSelection({ pane }, NoNode, NoWindow, Side::Center, &placement);
        }
        auto place = Find(pane);

        if (!place)
        {
            return NoWindow;
        }

        auto window = Window(place->window);

        if (!window->isMain && Panes(window->id).size() == 1)
        {
            window->placement = placement;
            return window->id;
        }

        closedHints.erase(pane);
        auto payload = TakePane(pane);
        Tidy();
        return AddFloatingWindow(std::move(payload), placement);
    }

    _Use_decl_annotations_
    WindowId Layout::FloatGroup(NodeId groupId, Placement const& placement)
    {
        WindowId windowId = NoWindow;
        auto group = FindNode(groupId, &windowId);

        if (!group || !group->isGroup)
        {
            return NoWindow;
        }

        if (UsesMoveUnit(group->panes))
        {
            return MoveSelection(group->panes, NoNode, NoWindow, Side::Center, &placement);
        }
        auto window = Window(windowId);

        if (!window->isMain && window->root.get() == group)
        {
            window->placement = placement;
            return window->id;
        }

        auto payload = TakeGroup(groupId);
        Tidy();
        return AddFloatingWindow(std::move(payload), placement);
    }

    _Use_decl_annotations_
    void Layout::RememberFloating(Layout const& before)
    {
        for (auto const& [pane, placement] : before.lastFloating)
        {
            lastFloating[pane] = placement;
        }

        for (auto const& window : before.m_windows)
        {
            if (window->isMain || window->placement.bounds.Empty())
            {
                continue;
            }

            for (auto const& pane : before.Panes(window->id))
            {
                auto now = Find(pane);

                if (!now || now->window != window->id)
                {
                    lastFloating[pane] = window->placement;
                }
            }
        }
    }

    _Use_decl_annotations_
    PaneId Layout::SizingPane(std::vector<PaneId> const& panes) const
    {
        if (panes.size() == 1)
        {
            return panes.front();
        }

        for (auto const& pane : panes)
        {
            auto const unit = moveUnits.find(pane);

            if (unit != moveUnits.end() && std::ranges::all_of(panes, [&](PaneId const& other)
                {
                    return other == pane || unit->second.contains(other);
                }))
            {
                return pane;
            }
        }

        return {};
    }

    _Use_decl_annotations_
    void Layout::ResetWindowPlaces(Placement const& main, std::function<Placement(PaneId const&, size_t)> const& place)
    {
        lastFloating.clear();
        size_t index = 0;
        std::map<WindowId, Placement> open;

        for (auto& window : m_windows)
        {
            window->placement = window->isMain ? main : place(SizingPane(Panes(window->id)), index++);
            window->placement.maximized = false;

            if (!window->isMain)
            {
                open[window->id] = window->placement;
            }
        }

        // The panes closed from each window that's gone, in the order closedHints has them. A hint
        // with no window of its own (from a file) is a window by itself.
        std::vector<std::pair<WindowId, std::vector<PaneId>>> closed;

        for (auto& [pane, hint] : closedHints)
        {
            if (!hint.floating)
            {
                continue;
            }

            WindowId const from = hint.window;

            if (auto const still = open.find(from); still != open.end())
            {
                hint.floating->placement = still->second;
                continue;
            }

            auto const same = std::ranges::find_if(closed, [from](auto const& entry)
                {
                    return from != NoWindow && entry.first == from;
                });

            if (same != closed.end())
            {
                same->second.push_back(pane);
            }
            else
            {
                closed.push_back({ from, { pane } });
            }
        }

        for (auto const& entry : closed)
        {
            Placement placement = place(SizingPane(entry.second), index++);
            placement.maximized = false;

            for (auto const& pane : entry.second)
            {
                closedHints[pane].floating->placement = placement;
            }
        }
    }

    _Use_decl_annotations_
    void Layout::RecordClosedHint(PaneId const& pane)
    {
        auto place = Find(pane);

        if (!place)
        {
            return;
        }

        ClosedHint hint;
        hint.window = place->window;
        if (auto window = Window(place->window); window && !window->isMain)
        {
            hint.floating = ClosedFloatingWindow{ window->placement, window->name, window->pinned };
            for (auto& [closedPane, remembered] : closedHints)
            {
                if (remembered.window == hint.window)
                {
                    remembered.floating = hint.floating;
                }
            }
        }
        auto group = FindNode(place->group);

        if (group->panes.size() > 1)
        {
            size_t other = place->index > 0 ? place->index - 1 : 1;
            hint.nextTo = group->panes[other];
            hint.side = Side::Center;
        }
        else
        {
            size_t index = 0;

            if (auto parent = Parent(place->group, &index))
            {
                size_t sibling = index > 0 ? index - 1 : 1;
                std::vector<PaneId> panes;
                CollectPanes(*parent->children[sibling], panes);
                hint.nextTo = panes.front();
                bool siblingBefore = sibling < index;

                if (parent->orientation == Orientation::Horizontal)
                {
                    hint.side = siblingBefore ? Side::Right : Side::Left;
                }
                else
                {
                    hint.side = siblingBefore ? Side::Bottom : Side::Top;
                }
            }
        }

        closedHints[pane] = hint;
    }

    _Use_decl_annotations_
    bool Layout::Close(PaneId const& pane)
    {
        if (!Contains(pane))
        {
            return false;
        }

        RecordClosedHint(pane);
        TakePane(pane);
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Forget(PaneId const& pane)
    {
        bool changed = showSingleTab.erase(pane) != 0;
        changed = lastFloating.erase(pane) != 0 || changed;
        changed = moveUnits.erase(pane) != 0 || changed;
        changed = m_moveUnitDefinitions.erase(pane) != 0 || changed;
        for (auto& [owner, members] : moveUnits)
        {
            changed = members.erase(pane) != 0 || changed;
        }
        for (auto& [owner, eligible] : m_moveUnitDefinitions)
        {
            changed = eligible.erase(pane) != 0 || changed;
        }

        if (Contains(pane))
        {
            TakePane(pane);
            Tidy();
            changed = true;
        }

        if (closedHints.erase(pane) > 0)
        {
            changed = true;
        }

        for (auto& [closedPane, hint] : closedHints)
        {
            if (hint.nextTo == pane)
            {
                // The rest of the hint (its window, a floating window's placement) still applies.
                hint.nextTo.clear();
                changed = true;
            }
        }

        for (auto& window : m_windows)
        {
            for (auto& c : window->collapsed)
            {
                if (std::erase(c.beside, pane) > 0)
                {
                    changed = true;
                }
            }
        }

        return changed;
    }

    _Use_decl_annotations_
    bool Layout::CloseWindow(WindowId windowId)
    {
        auto window = Window(windowId);

        if (!window || window->isMain)
        {
            return false;
        }

        for (auto const& pane : Panes(windowId))
        {
            RecordClosedHint(pane);
        }

        window->root.reset();
        window->collapsed.clear();
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    void Layout::SetClosedHint(PaneId const& pane, ClosedHint const& hint)
    {
        if (pane.empty() || hint.window == (std::numeric_limits<WindowId>::max)())
        {
            throw std::invalid_argument("Invalid closed pane hint");
        }
        closedHints[pane] = hint;
        m_nextWindow = std::max(m_nextWindow, hint.window + 1);
    }

    _Use_decl_annotations_
    bool Layout::AddTab(PaneId const& pane, NodeId groupId)
    {
        auto group = FindNode(groupId);

        if (!group || !group->isGroup || Contains(pane))
        {
            return false;
        }

        group->panes.push_back(pane);
        group->active = group->panes.size() - 1;
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Open(PaneId const& pane, std::function<bool(Layout&, PaneId const&)> const& fallback, bool preferDefaultPlace)
    {
        if (Contains(pane))
        {
            return Activate(pane);
        }

        bool opened = false;
        if (preferDefaultPlace)
        {
            if (!fallback) { throw std::invalid_argument("Opening requires a default placement"); }
            if (!fallback(*this, pane)) { return false; }
            Tidy();
            opened = Contains(pane);
            if (opened) { closedHints.erase(pane); }
        }
        else
        {
            opened = OpenRemembered(pane, fallback);
        }
        if (opened && m_moveUnitDefinitions.contains(pane))
        {
            ConfigureMoveUnits(m_moveUnitDefinitions);
        }
        return opened;
    }

    _Use_decl_annotations_
    bool Layout::OpenRemembered(PaneId const& pane, std::function<bool(Layout&, PaneId const&)> const& fallback)
    {
        for (auto const& [owner, members] : moveUnits)
        {
            auto const home = Find(owner);
            if (!home || !members.contains(pane)) { continue; }
            auto const saved = closedHints.find(pane);
            auto const neighbor = saved == closedHints.end() ? std::optional<PanePlace>{} : Find(saved->second.nextTo);
            bool const validNeighbor = neighbor && neighbor->window == home->window &&
                (saved->second.nextTo == owner || members.contains(saved->second.nextTo));
            if (!validNeighbor)
            {
                closedHints.erase(pane);
                if (fallback && fallback(*this, pane))
                {
                    Tidy();
                    return Contains(pane);
                }
                auto const group = AttachedGroup(owner);
                if (group != NoNode) { return AddTab(pane, group); }
                // OpenBeside detaches a closed unit pane as an explicit dock would, but this return belongs to the unit.
                return OpenBeside(pane, owner, Side::Right) && AttachToMoveUnit(owner, pane);
            }
            break;
        }
        auto hintIt = closedHints.find(pane);

        if (hintIt != closedHints.end())
        {
            ClosedHint hint = hintIt->second;
            closedHints.erase(hintIt);

            if (!hint.nextTo.empty())
            {
                if (auto place = Find(hint.nextTo))
                {
                    if (hint.side == Side::Center || place->collapsed)
                    {
                        return AddTab(pane, place->group);
                    }

                    InsertAt(MakeGroup({ pane }), place->group, hint.side);
                    Tidy();
                    return true;
                }
            }
            auto window = Window(hint.window);
            if (window && !window->root)
            {
                window->root = MakeGroup({ pane });
                AssignIds(*window->root);
                return true;
            }
            if (hint.floating)
            {
                if (window && !window->isMain)
                {
                    return AddTab(pane, Groups(window->id).front()->id);
                }
                if (!window)
                {
                    auto const restored = AddFloatingWindow(MakeGroup({ pane }), hint.floating->placement, hint.floating->name);
                    SetPinned(restored, hint.floating->pinned);
                    for (auto& [closedPane, remembered] : closedHints)
                    {
                        if (hint.window != NoWindow && remembered.window == hint.window)
                        {
                            remembered.window = restored;
                        }
                    }
                    return restored != NoWindow;
                }
            }
        }

        if (fallback && fallback(*this, pane))
        {
            Tidy();
            return Contains(pane);
        }

        auto main = MainWindow();

        if (!main->root)
        {
            main->root = MakeGroup({ pane });
            AssignIds(*main->root);
            return true;
        }

        return AddTab(pane, Groups(main->id).front()->id);
    }

    _Use_decl_annotations_
    bool Layout::OpenBeside(PaneId const& pane, PaneId const& target, Side side, double share, std::function<bool(Layout&, PaneId const&)> const& fallback)
    {
        auto there = pane == target ? std::optional<PanePlace>{} : Find(target);

        if (!there)
        {
            return Contains(pane) ? Activate(pane) : Open(pane, fallback);
        }

        auto place = Find(pane);

        if (place && place->group == there->group && (side == Side::Center || there->collapsed))
        {
            return Activate(pane);
        }

        if (place && UsesMoveUnit({ pane }))
        {
            if (there->collapsed) { return false; }
            return MoveSelection({ pane }, there->group, NoWindow, side, nullptr, share) != NoWindow;
        }
        closedHints.erase(pane);
        // A closed move-unit pane at an explicit target follows the move rules.
        bool const closedUnit = !place && UsesMoveUnit({ pane });
        PaneId joinOwner;
        if (closedUnit && (side == Side::Center || there->collapsed))
        {
            joinOwner = SoleMoveUnitOwner(there->group, { pane });
        }
        auto payload = place ? TakePane(pane) : MakeGroup({ pane });

        if (there->collapsed)
        {
            auto group = FindNode(there->group);
            group->panes.push_back(pane);
            group->active = group->panes.size() - 1;
            if (closedUnit) { JoinMoveUnit(pane, joinOwner); }
            Tidy();
            return true;
        }

        Node* moved = payload.get();
        InsertAt(std::move(payload), there->group, side);

        // InsertAt split the target's space in half, with the target next to the new group.
        if (side != Side::Center && share > 0 && share < 1)
        {
            size_t index = 0;

            if (auto parent = Parent(moved->id, &index))
            {
                size_t other = IsBefore(side) ? index + 1 : index - 1;
                double pair = parent->weights[index] + parent->weights[other];
                parent->weights[index] = pair * share;
                parent->weights[other] = pair - parent->weights[index];
            }
        }

        Activate(pane);
        if (closedUnit) { JoinMoveUnit(pane, joinOwner); }
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Activate(PaneId const& pane)
    {
        auto place = Find(pane);

        if (!place)
        {
            return false;
        }

        FindNode(place->group)->active = place->index;
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Reorder(NodeId groupId, size_t from, size_t to)
    {
        auto group = FindNode(groupId);

        if (!group || !group->isGroup || from >= group->panes.size() || to >= group->panes.size() || from == to)
        {
            return false;
        }

        PaneId active = *group->ActivePane();
        PaneId moving = group->panes[from];
        group->panes.erase(group->panes.begin() + static_cast<ptrdiff_t>(from));
        group->panes.insert(group->panes.begin() + static_cast<ptrdiff_t>(to), moving);
        group->active = static_cast<size_t>(std::find(group->panes.begin(), group->panes.end(), active) - group->panes.begin());
        return true;
    }

    _Use_decl_annotations_
    bool Layout::SetWeights(NodeId splitId, std::vector<double> weights)
    {
        auto split = FindNode(splitId);

        if (!split || split->isGroup || weights.size() != split->children.size())
        {
            return false;
        }

        if (std::any_of(weights.begin(), weights.end(), [](double w) { return !(w > 0); }))
        {
            return false;
        }

        ScaleWeights(weights);
        split->weights = std::move(weights);
        return true;
    }

    _Use_decl_annotations_
    bool Layout::MoveSplitter(NodeId splitId, size_t index, double delta, double minFraction)
    {
        auto split = FindNode(splitId);

        if (!split || split->isGroup || index == 0 || index >= split->children.size())
        {
            return false;
        }

        double total = Sum(split->weights);
        double a = split->weights[index - 1] / total;
        double b = split->weights[index] / total;
        double lo = minFraction - a;
        double hi = b - minFraction;

        if (lo > hi)
        {
            return false;
        }

        delta = std::clamp(delta, lo, hi);

        if (std::abs(delta) < 1e-9)
        {
            return false;
        }

        split->weights[index - 1] = (a + delta) * total;
        split->weights[index] = (b - delta) * total;
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Fill(PaneId const& pane, bool fillSingleTab)
    {
        auto place = Find(pane);

        if (!place || place->collapsed)
        {
            return false;
        }

        Activate(pane);
        auto window = Window(place->window);
        if (fillSingleTab && window->HasSingleFloatingTab())
        {
            showSingleTab.erase(pane);
            window->filled.clear();
        }
        else
        {
            window->filled = pane;
        }
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Unfill(WindowId windowId, bool fillSingleTab)
    {
        auto window = Window(windowId);

        if (!window || FilledPane(*window, fillSingleTab).empty())
        {
            return false;
        }

        if (fillSingleTab && window->HasSingleFloatingTab()) { showSingleTab.insert(window->root->panes.front()); }
        window->filled.clear();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::SetPinned(WindowId windowId, bool pinned)
    {
        auto window = Window(windowId);

        if (!window || window->pinned == pinned)
        {
            return false;
        }

        window->pinned = pinned;
        return true;
    }

    _Use_decl_annotations_
    bool Layout::SetName(WindowId windowId, std::wstring windowName)
    {
        auto window = Window(windowId);

        if (!window)
        {
            return false;
        }

        window->name = std::move(windowName);
        return true;
    }

    _Use_decl_annotations_
    bool Layout::SetPlacement(WindowId windowId, Placement const& placement)
    {
        auto window = Window(windowId);

        if (!window)
        {
            return false;
        }

        window->placement = placement;
        return true;
    }

    // ------------------------------------------------------------------ Layout: collapsing

    _Use_decl_annotations_
    bool Layout::Collapse(NodeId groupId, Side edge)
    {
        WindowId windowId = NoWindow;
        auto group = FindNode(groupId, &windowId);

        if (!group || !group->isGroup || edge == Side::Center || IsCollapsed(groupId))
        {
            return false;
        }

        auto window = Window(windowId);

        if (!window->isMain && window->root.get() == group)
        {
            return false;
        }

        CollapsedGroup c;
        c.edge = edge;
        c.side = edge;
        size_t index = 0;

        if (auto parent = Parent(groupId, &index))
        {
            size_t sibling = index > 0 ? index - 1 : 1;
            CollectPanes(*parent->children[sibling], c.beside);
            c.share = parent->weights[index] / Sum(parent->weights);
            bool siblingBefore = sibling < index;
            c.side = parent->orientation == Orientation::Horizontal
                ? (siblingBefore ? Side::Right : Side::Left)
                : (siblingBefore ? Side::Bottom : Side::Top);
        }

        if (window->filled.size() && std::find(group->panes.begin(), group->panes.end(), window->filled) != group->panes.end())
        {
            window->filled.clear();
        }

        c.group = TakeGroup(groupId);
        window->collapsed.push_back(std::move(c));
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::Expand(NodeId groupId)
    {
        WindowId windowId = NoWindow;

        if (!Collapsed(groupId, &windowId))
        {
            return false;
        }

        auto window = Window(windowId);
        auto it = std::find_if(window->collapsed.begin(), window->collapsed.end(), [&](CollapsedGroup const& c) { return c.group->id == groupId; });
        CollapsedGroup c = std::move(*it);
        window->collapsed.erase(it);

        // The smallest part of the tree that still holds every pane it was beside.
        Node const* anchor = nullptr;

        if (window->root && !c.beside.empty())
        {
            std::vector<std::vector<Node const*>> paths;
            std::function<bool(Node const&, PaneId const&, std::vector<Node const*>&)> pathTo = [&](Node const& node, PaneId const& pane, std::vector<Node const*>& path) -> bool
            {
                path.push_back(&node);

                if (node.isGroup ? std::find(node.panes.begin(), node.panes.end(), pane) != node.panes.end() : false)
                {
                    return true;
                }

                for (auto const& child : node.children)
                {
                    if (pathTo(*child, pane, path))
                    {
                        return true;
                    }
                }

                path.pop_back();
                return false;
            };

            for (auto const& pane : c.beside)
            {
                std::vector<Node const*> path;

                if (pathTo(*window->root, pane, path))
                {
                    paths.push_back(std::move(path));
                }
            }

            for (size_t depth = 0; !paths.empty(); depth++)
            {
                bool same = std::all_of(paths.begin(), paths.end(), [&](auto const& p) { return depth < p.size() && p[depth] == paths.front()[depth]; });

                if (!same)
                {
                    break;
                }

                anchor = paths.front()[depth];
            }
        }

        NodeId placed = c.group->id;

        if (!window->root)
        {
            window->root = std::move(c.group);
        }
        else if (anchor && c.side != Side::Center)
        {
            NodeId anchorId = anchor->id;
            InsertAt(std::move(c.group), anchorId, c.side);
            size_t index = 0;
            auto parent = Parent(placed, &index);

            // Give it back the share of the split it had; InsertAt took its room from the anchor.
            if (parent && parent->orientation == OrientationFor(c.side) && c.share > 0)
            {
                size_t anchorIndex = 0;

                if (Parent(anchorId, &anchorIndex) == parent)
                {
                    parent->weights[anchorIndex] += parent->weights[index];
                }

                double share = std::clamp(c.share, 0.05, 0.95);
                double others = Sum(parent->weights) - parent->weights[index];
                parent->weights[index] = share * others / (1 - share);
                ScaleWeights(parent->weights);
            }
        }
        else
        {
            InsertAtEdge(std::move(c.group), windowId, c.edge);
        }

        Tidy();
        return true;
    }

    _Use_decl_annotations_
    bool Layout::SetCollapsedSize(NodeId groupId, double size)
    {
        for (auto& w : m_windows)
        {
            for (auto& c : w->collapsed)
            {
                if (c.group->id == groupId)
                {
                    if (!(size > 0) || c.size == size)
                    {
                        return false;
                    }

                    c.size = size;
                    return true;
                }
            }
        }

        return false;
    }

    _Use_decl_annotations_
    bool Layout::AddCollapsed(WindowId windowId, CollapsedGroup collapsed)
    {
        auto window = Window(windowId);

        if (!window || !collapsed.group || !collapsed.group->isGroup || collapsed.edge == Side::Center)
        {
            return false;
        }

        AssignIds(*collapsed.group);
        window->collapsed.push_back(std::move(collapsed));
        Tidy();
        return true;
    }

    _Use_decl_annotations_
    std::vector<PaneId> Layout::Reconcile(std::vector<PaneId> const& known)
    {
        std::set<PaneId> knownSet(known.begin(), known.end());
        std::set<PaneId> seen;
        std::erase_if(closedHints, [&](auto const& entry) { return !knownSet.contains(entry.first); });
        std::erase_if(showSingleTab, [&](PaneId const& pane) { return !knownSet.contains(pane); });
        std::erase_if(lastFloating, [&](auto const& entry) { return !knownSet.contains(entry.first); });
        std::erase_if(moveUnits, [&](auto const& entry) { return !knownSet.contains(entry.first); });
        std::erase_if(m_moveUnitDefinitions, [&](auto const& entry) { return !knownSet.contains(entry.first); });
        for (auto& [owner, members] : moveUnits)
        {
            std::erase_if(members, [&](auto const& pane) { return !knownSet.contains(pane); });
        }
        for (auto& [owner, eligible] : m_moveUnitDefinitions)
        {
            std::erase_if(eligible, [&](auto const& pane) { return !knownSet.contains(pane); });
        }

        std::function<void(Node&)> prune = [&](Node& node)
        {
            if (node.isGroup)
            {
                PaneId active = node.ActivePane() ? *node.ActivePane() : PaneId{};
                std::erase_if(node.panes, [&](PaneId const& p) { return !knownSet.contains(p) || !seen.insert(p).second; });
                auto it = std::find(node.panes.begin(), node.panes.end(), active);
                node.active = it != node.panes.end() ? static_cast<size_t>(it - node.panes.begin()) : 0;
                return;
            }

            for (auto& child : node.children)
            {
                prune(*child);
            }
        };

        for (auto& window : m_windows)
        {
            if (window->root)
            {
                prune(*window->root);
            }

            for (auto& c : window->collapsed)
            {
                prune(*c.group);
            }
        }

        Tidy();
        std::vector<PaneId> missing;

        for (auto const& pane : known)
        {
            if (!seen.contains(pane))
            {
                missing.push_back(pane);
            }
        }

        return missing;
    }

    _Use_decl_annotations_
    bool Layout::IsTidy(std::wstring* problem) const
    {
        std::set<PaneId> panes;
        std::set<NodeId> ids;
        std::wstring why;

        std::function<bool(Node const&, Node const*)> check = [&](Node const& node, Node const* parent) -> bool
        {
            if (node.id == NoNode || !ids.insert(node.id).second)
            {
                why = L"node id missing or repeated";
                return false;
            }

            if (node.isGroup)
            {
                if (node.panes.empty())
                {
                    why = L"empty group";
                    return false;
                }

                if (node.active >= node.panes.size())
                {
                    why = L"active tab out of range";
                    return false;
                }

                for (auto const& p : node.panes)
                {
                    if (!panes.insert(p).second)
                    {
                        why = L"pane in two places: " + p;
                        return false;
                    }
                }

                return true;
            }

            if (node.children.size() < 2)
            {
                why = L"split with fewer than two children";
                return false;
            }

            if (node.weights.size() != node.children.size() || std::any_of(node.weights.begin(), node.weights.end(), [](double w) { return !(w > 0); }))
            {
                why = L"bad weights";
                return false;
            }

            if (parent && !parent->isGroup && parent->orientation == node.orientation)
            {
                why = L"split inside a split of the same direction";
                return false;
            }

            for (auto const& child : node.children)
            {
                if (!check(*child, &node))
                {
                    return false;
                }
            }

            return true;
        };

        bool ok = true;

        if (m_windows.empty() || !m_windows.front()->isMain)
        {
            why = L"no main window first";
            ok = false;
        }

        for (auto const& window : m_windows)
        {
            if (!ok)
            {
                break;
            }

            if (!window->isMain && !window->root)
            {
                why = L"empty floating window";
                ok = false;
            }
            else if (window->root)
            {
                ok = check(*window->root, nullptr);
            }

            for (auto const& c : window->collapsed)
            {
                if (!ok)
                {
                    break;
                }

                if (!c.group || !c.group->isGroup || c.edge == Side::Center)
                {
                    why = L"bad collapsed group";
                    ok = false;
                }
                else
                {
                    ok = check(*c.group, nullptr);
                }
            }
        }

        if (ok)
        {
            ok = MoveUnitsAreValid(&why);
        }
        if (!ok && problem)
        {
            *problem = why;
        }

        return ok;
    }

    _Use_decl_annotations_
    std::vector<PaneId> ReturnClosedPanes(Layout& layout, std::vector<std::pair<PaneId, ReturnOffer>> const& offers)
    {
        std::vector<PaneId> back;

        for (auto const& [pane, offer] : offers)
        {
            if (!offer || layout.Contains(pane))
            {
                continue;
            }

            Layout attempt = layout;

            if (offer(attempt, pane) && attempt.Contains(pane))
            {
                layout = std::move(attempt);
                back.push_back(pane);
            }
        }

        return back;
    }
}
