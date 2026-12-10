// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Splits refitted to their real size (FitSplit) outside a rebuild: when the split itself changes
// size, when a bar in it does (its content is taller at Touch than at Compact), after an
// appearance change, once the new values have been laid out, and when a pane's content minimum
// changes (PaneSpec::contentMinHeight, ContentMinimumChanged). Also the minimums the splits keep,
// which Build and that refit both take from here.

#include "pch.h"
#include "DockManager.h"
#include "DockControls.h"
#include "DockTrace.h"
#include "HostWindow.h"
#include "Splitters.h"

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

    _Use_decl_annotations_
    double DockManager::MinAlong(Node const& node, bool vertical)
    {
        return NodeMinimum(node, vertical, m_appearance.paneSpacing, [this](Node const& group, bool v) { return GroupMinAlong(group, v); });
    }

    _Use_decl_annotations_
    double DockManager::GroupMinAlong(Node const& group, bool vertical)
    {
        // A group can't be made shorter than its tab row plus room for its content at the content's
        // density (a pane's own density counts), so Touch content isn't cut in half; or 60 epx across.
        if (!vertical)
        {
            return 60.0;
        }

        auto content = m_sizes;

        for (auto const& p : group.panes)
        {
            auto s = SizesFor(m_shown.ResolvePane(p).density);

            if (s.toolbarHeight > content.toolbarHeight)
            {
                content = s;
            }
        }

        double generic = GroupMinHeight(m_sizes, content);
        std::vector<double> contentMinimums;

        for (auto const& p : group.panes)
        {
            if (auto m = ContentMinimum(p))
            {
                contentMinimums.push_back(*m);
            }
        }

        if (contentMinimums.empty())
        {
            return generic;
        }

        // The tab row the group shows, once: none for a headerless pane alone (as Build lays it out).
        auto spec = group.panes.size() == 1 ? Pane(group.panes.front()) : nullptr;
        bool headerless = spec && spec->headerless && !m_layout.IsCollapsed(group.id);
        return GroupMinimumHeight(generic, headerless ? 0.0 : m_sizes.tabHeight, contentMinimums);
    }

    _Use_decl_annotations_
    std::vector<double> DockManager::SplitMinimums(Node const& split)
    {
        bool horizontal = split.orientation == Orientation::Horizontal;
        std::vector<double> mins;

        for (auto const& child : split.children)
        {
            mins.push_back(MinAlong(*child, !horizontal));
        }

        return mins;
    }

    _Use_decl_annotations_
    std::optional<double> DockManager::ContentMinimum(PaneId const& pane)
    {
        auto spec = Pane(pane);

        if (!spec || !spec->contentMinHeight)
        {
            return std::nullopt;
        }

        // A copy: the call could register the pane again and replace its spec.
        auto read = spec->contentMinHeight;
        std::wstring problem;
        double value = 0;

        try
        {
            auto reading = m_contentRefit.Read();
            value = CallApp(read);

            if (!UsableContentMinimum(value))
            {
                problem = std::format(L"Pane {} gave a content minimum height that isn't a number from 0 to {} ({}); its group uses the generic minimum.", pane, MaxContentMinimumHeight, value);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            problem = std::format(L"Pane {}'s content minimum height failed (0x{:08X}); its group uses the generic minimum.", pane, static_cast<uint32_t>(wil::ResultFromCaughtException()));
        }

        if (problem.empty())
        {
            m_badContentMinimums.erase(pane);
            return value;
        }

        // Once until the pane gives a usable value again, not at every rebuild. Not reported here:
        // the caller is in the middle of the layout's nodes.
        if (m_badContentMinimums.insert(pane).second)
        {
            KeepContentProblem(std::move(problem));
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void DockManager::ContentMinimumChanged(PaneId const& pane) noexcept
    {
        // Off the UI thread nothing of the manager's can be touched, DockOptions::reportError
        // included (it's the app's, on the UI thread): the call is only logged.
        bool onThread = false;

        try
        {
            onThread = m_queue && m_queue.HasThreadAccess();
        }
        CATCH_LOG();

        if (!onThread)
        {
            LOG_HR_MSG(RPC_E_WRONG_THREAD, "DockManager::ContentMinimumChanged was called off the manager's UI thread; it was ignored.");
            return;
        }

        try
        {
            // Not registered, or retired: nothing of it is in a window.
            if (!Pane(pane))
            {
                return;
            }

            // From contentMinHeight: the reading running now is current, and asking again would
            // read again forever. Reported, once for each pane, when nothing is busy.
            if (m_contentRefit.Ask() == ContentRefitRequest::Asked::WhileReading)
            {
                if (m_contentReentriesReported.insert(pane).second)
                {
                    KeepContentProblem(std::format(L"Pane {} called ContentMinimumChanged from its contentMinHeight; that call was ignored. Call it when the height changes, not while it's read.", pane));
                }

                return;
            }

            NoteMaybeIdle();

            if (!m_idleCheckPosted)
            {
                ReportError(std::format(L"ContentMinimumChanged for pane {} couldn't queue a reading on the dispatcher; the splits keep the content minimums they have until the next rebuild.", pane));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportError(L"ContentMinimumChanged couldn't queue a reading; the splits keep the content minimums they have until the next rebuild.");
        }
    }

    _Use_decl_annotations_
    void DockManager::KeepContentProblem(std::wstring text) noexcept
    {
        try
        {
            // Traced now, so it's in the trace even if the manager goes before it's reported.
            Trace(text);
            m_contentProblems.push_back(std::move(text));
        }
        CATCH_LOG();

        // Only posts the check; it reports once nothing is busy (see CallWaiter).
        NoteMaybeIdle();
    }

    void DockManager::ReportContentProblems()
    {
        auto problems = std::move(m_contentProblems);
        m_contentProblems.clear();
        std::weak_ptr<bool> alive = m_alive;

        for (auto const& text : problems)
        {
            if (!m_options.reportError)
            {
                return;
            }

            // A copy: reportError may set the options again.
            auto report = m_options.reportError;

            try
            {
                CallApp(report, text);
            }
            CATCH_LOG();

            // reportError may have destroyed the manager.
            if (!alive.lock())
            {
                return;
            }
        }
    }

    void DockManager::RefitContentMinimums()
    {
        // Every docked split in every window; the hosts may change while the minimums are read.
        std::vector<std::pair<WindowId, NodeId>> splits;

        for (auto const& [id, host] : m_hosts)
        {
            for (auto const& [split, grid] : host->splits)
            {
                splits.emplace_back(id, split);
            }
        }

        std::weak_ptr<bool> alive = m_alive;

        for (auto const& [w, split] : splits)
        {
            WindowId at = NoWindow;
            auto node = m_layout.FindNode(split, &at);
            auto host = Host(w);

            if (!node || node->isGroup || at != w || !host || !host->splitMins.contains(split))
            {
                continue;
            }

            auto mins = SplitMinimums(*node);

            if (!alive.lock())
            {
                return;
            }

            // Only a split whose minimums changed is laid out again, so a pane that reports the same
            // height from a resize doesn't start another one.
            host = Host(w);

            if (host && host->splitMins.contains(split) && host->splitMins[split] != mins)
            {
                host->splitMins.insert_or_assign(split, std::move(mins));
                RefitSplit(split);
            }
        }
    }
}
