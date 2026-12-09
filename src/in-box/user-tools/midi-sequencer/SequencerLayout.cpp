// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerLayout.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>

namespace midisequencer
{
    namespace
    {
        constexpr std::wstring_view EditorPrefix{ L"pane.clipEditor:" };
        constexpr std::wstring_view SlotPrefix{ L"pane.clipEditorSlot:" };
        using EditorSlots = std::map<docking::PaneId, docking::PaneId>;

        bool IsEditorReference(_In_ std::wstring_view pane) noexcept
        {
            return pane.starts_with(EditorPrefix) || pane.starts_with(SlotPrefix);
        }

        docking::PaneId StoredReference(_In_ docking::PaneId const& pane, _In_ EditorSlots const& slots)
        {
            if (!IsEditorReference(pane))
            {
                return pane;
            }
            auto const found = slots.find(pane);
            return found != slots.end() ? found->second : docking::PaneId{};
        }

        void StoreEditorGroups(_Inout_ docking::Node& node, _Inout_ EditorSlots& slots)
        {
            if (!node.isGroup)
            {
                for (auto& child : node.children)
                {
                    StoreEditorGroups(*child, slots);
                }
                return;
            }

            if (std::none_of(node.panes.begin(), node.panes.end(), IsEditorReference))
            {
                return;
            }

            auto const active = node.panes.at(node.active);
            auto const slot = std::wstring{ SlotPrefix } + std::to_wstring(node.id);
            std::vector<docking::PaneId> panes{};
            bool addedSlot{ false };
            for (auto const& pane : node.panes)
            {
                if (IsEditorReference(pane))
                {
                    slots.emplace(pane, slot);
                    if (!addedSlot)
                    {
                        panes.push_back(slot);
                        addedSlot = true;
                    }
                }
                else
                {
                    panes.push_back(pane);
                }
            }
            auto const activePane = StoredReference(active, slots);
            auto const found = std::find(panes.begin(), panes.end(), activePane);
            node.active = static_cast<size_t>(found - panes.begin());
            node.panes = std::move(panes);
        }
    }

    _Use_decl_annotations_
    bool IsClipEditorLayoutSlot(std::wstring_view pane) noexcept
    {
        return pane.starts_with(SlotPrefix) && pane.size() > SlotPrefix.size();
    }

    _Use_decl_annotations_
    bool PlaceNewClipEditor(docking::Layout& layout, docking::PaneId const& pane)
    {
        if ((!pane.starts_with(EditorPrefix) || pane.size() == EditorPrefix.size()) && !IsClipEditorLayoutSlot(pane))
        {
            throw std::invalid_argument("A clip editor pane ID is required.");
        }
        if (layout.Contains(pane)) { return layout.Activate(pane); }

        auto const panes = layout.AllPanes();
        if (auto slot = std::find_if(panes.begin(), panes.end(), IsClipEditorLayoutSlot);
            pane.starts_with(EditorPrefix) && slot != panes.end())
        {
            auto const place = layout.Find(*slot).value();
            auto const group = layout.FindNode(place.group);
            group->panes.at(place.index) = pane;
            group->active = place.index;
            for (auto const& window : layout.Windows())
            {
                if (window->filled == *slot) { window->filled = pane; }
                for (auto& collapsed : window->collapsed)
                {
                    std::replace(collapsed.beside.begin(), collapsed.beside.end(), *slot, pane);
                }
            }
            layout.closedHints.erase(*slot);
            layout.closedHints.erase(pane);
            for (auto& [closedPane, hint] : layout.closedHints)
            {
                if (hint.nextTo == *slot) { hint.nextTo = pane; }
            }
            return true;
        }
        for (auto const& existing : panes)
        {
            if (existing.starts_with(EditorPrefix))
            {
                return layout.OpenBeside(pane, existing, docking::Side::Center);
            }
        }
        auto const main = layout.MainWindow()->id;
        if (auto const mixer = layout.Find(L"pane.mixer"); mixer && mixer->window == main)
        {
            return layout.OpenBeside(pane, L"pane.mixer", docking::Side::Center);
        }
        if (auto const arrangement = layout.Find(L"pane.arrangement"); arrangement && arrangement->window == main && !arrangement->collapsed)
        {
            return layout.OpenBeside(pane, L"pane.arrangement", docking::Side::Bottom);
        }
        if (!layout.Open(pane))
        {
            throw std::logic_error("The clip editor could not be placed in the main window.");
        }
        if (layout.Panes(main).size() > 1 && !layout.DockToEdge(pane, main, docking::Side::Bottom))
        {
            throw std::logic_error("The clip editor could not be placed at the bottom of the main window.");
        }
        return true;
    }

    _Use_decl_annotations_
    docking::WindowId FloatPaneSeparately(docking::Layout& layout, docking::PaneId const& pane)
    {
        auto const place = layout.Find(pane);
        if (!place) { return docking::NoWindow; }
        auto const window = layout.Window(place->window);
        if (!window) { return docking::NoWindow; }
        if (!window->isMain && !place->collapsed && layout.Panes(window->id).size() == 1)
        {
            return window->id;
        }

        auto const placement = window->placement;
        auto const pinned = !window->isMain && window->pinned;
        if (!layout.Close(pane)) { return docking::NoWindow; }
        auto const target = layout.AddFloatingWindow(docking::Layout::MakeGroup({ pane }), placement);
        layout.SetPinned(target, pinned);
        layout.closedHints.erase(pane);
        return target;
    }

    _Use_decl_annotations_
    docking::Layout MakeStoredSequencerLayout(docking::Layout const& layout)
    {
        if (!layout.IsTidy())
        {
            throw std::invalid_argument("Cannot store an invalid Sequencer layout.");
        }

        auto stored = layout;
        EditorSlots slots{};
        for (auto const& window : stored.Windows())
        {
            if (window->root)
            {
                StoreEditorGroups(*window->root, slots);
            }
            for (auto& collapsed : window->collapsed)
            {
                StoreEditorGroups(*collapsed.group, slots);
            }
        }

        for (auto const& window : stored.Windows())
        {
            window->filled = StoredReference(window->filled, slots);
            for (auto& collapsed : window->collapsed)
            {
                std::vector<docking::PaneId> beside{};
                for (auto const& pane : collapsed.beside)
                {
                    auto reference = StoredReference(pane, slots);
                    if (!reference.empty() && std::find(beside.begin(), beside.end(), reference) == beside.end())
                    {
                        beside.push_back(std::move(reference));
                    }
                }
                collapsed.beside = std::move(beside);
            }
        }

        for (auto entry = stored.closedHints.begin(); entry != stored.closedHints.end();)
        {
            if (IsEditorReference(entry->first))
            {
                entry = stored.closedHints.erase(entry);
            }
            else
            {
                entry->second.nextTo = StoredReference(entry->second.nextTo, slots);
                ++entry;
            }
        }
        return stored;
    }
}
