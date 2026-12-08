// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Asking panes whether they may close (PaneSpec::mayClose, model\CloseAsk.h) before any close the
// user starts.

#include "pch.h"
#include "DockManager.h"

namespace docking::ui
{
    _Use_decl_annotations_
    std::vector<std::pair<PaneId, CloseQuestion>> DockManager::CloseQuestions(std::vector<PaneId> const& panes) const
    {
        std::vector<std::pair<PaneId, CloseQuestion>> out;

        for (auto const& p : panes)
        {
            auto spec = Pane(p);
            out.emplace_back(p, spec ? CloseQuestion(spec->mayClose) : CloseQuestion{});
        }

        return out;
    }

    _Use_decl_annotations_
    bool DockManager::AskPanesMayClose(std::vector<PaneId> const& panes, std::function<void(bool)> done)
    {
        return m_closeAsker.Ask(CloseQuestions(panes), std::move(done));
    }

    _Use_decl_annotations_
    bool DockManager::AskPanesMayClose(std::function<void(bool)> done)
    {
        std::vector<PaneId> panes;

        if (auto main = m_layout.MainWindow())
        {
            panes = m_layout.Panes(main->id);
        }

        for (auto const& w : m_layout.Windows())
        {
            if (!w->isMain)
            {
                auto more = m_layout.Panes(w->id);
                panes.insert(panes.end(), more.begin(), more.end());
            }
        }

        return AskPanesMayClose(panes, std::move(done));
    }

    _Use_decl_annotations_
    void DockManager::CloseAfterAsking(std::vector<PaneId> const& panes, std::function<void()> close)
    {
        AskPanesMayClose(panes, [close = std::move(close)](bool yes)
            {
                if (yes)
                {
                    close();
                }
            });
    }
}
