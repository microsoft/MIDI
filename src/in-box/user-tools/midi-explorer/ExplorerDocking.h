// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "DockLayout.h"

namespace midiexplorer
{
    inline constexpr wchar_t ExplorerPaneId[] = L"pane.explorer";
    inline constexpr wchar_t BuilderPaneId[] = L"pane.cibuilder";

    inline docking::Layout DefaultExplorerLayout()
    {
        docking::Layout layout{};
        layout.SetMainRoot(docking::Layout::MakeGroup({ ExplorerPaneId }));
        return layout;
    }

    // Layout::Open tries the place the user closed first. Only the first open needs a home.
    inline bool PlaceBuilder(_Inout_ docking::Layout& layout, _In_ docking::PaneId const& pane)
    {
        if (pane != BuilderPaneId) { return false; }
        if (layout.Contains(pane)) { return layout.Activate(pane); }

        auto const last = layout.lastFloating.find(pane);
        auto const place = last == layout.lastFloating.end() ? docking::Placement{} : last->second;
        // Don't open the Builder behind an always-on-top Explorer. A saved pin takes precedence.
        auto const pin = last == layout.lastFloating.end() && layout.MainWindow()->pinned;
        auto const window = layout.AddFloatingWindow(docking::Layout::MakeGroup({ pane }), place);
        if (window == docking::NoWindow) { return false; }
        if (pin) { layout.SetPinned(window, true); }
        return true;
    }

    inline bool ExplorerInMainWindow(_In_ docking::Layout const& layout)
    {
        auto const pages = layout.Find(ExplorerPaneId);
        auto const main = layout.MainWindow();
        return pages && main && pages->window == main->id && !pages->collapsed;
    }

    inline bool RestoreExplorerLayout(_Inout_ docking::Layout& layout)
    {
        layout.Reconcile({ ExplorerPaneId, BuilderPaneId });
        return ExplorerInMainWindow(layout) && layout.IsTidy();
    }
}
