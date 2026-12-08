// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Splits refitted to their real size (FitSplit) outside a rebuild: when the split itself changes
// size, when a bar in it does (its content is taller at Touch than at Compact), and after an
// appearance change, once the new values have been laid out.

#include "pch.h"
#include "DockManager.h"
#include "DockControls.h"
#include "HostWindow.h"

namespace docking::ui
{
    _Use_decl_annotations_
    void DockManager::RefitSplit(NodeId split)
    {
        WindowId w = NoWindow;
        auto node = m_layout.FindNode(split, &w);
        auto host = Host(w);

        if (node && !node->isGroup && host && host->splits.contains(split) && host->splitMins.contains(split))
        {
            FitSplit(host->splits[split], *node, host->splitMins[split], m_appearance.paneSpacing, host->splitFit[split]);
        }
    }

    void DockManager::RefitAllSplits()
    {
        for (auto const& [id, host] : m_hosts)
        {
            std::vector<NodeId> splits;

            for (auto const& [split, grid] : host->splits)
            {
                splits.push_back(split);
            }

            for (auto split : splits)
            {
                RefitSplit(split);
            }
        }
    }
}
