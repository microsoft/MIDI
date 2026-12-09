// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "DockTransition.h"

namespace docking
{
    _Use_decl_annotations_
    PaneTransition const* DockTransition::Find(PaneId const& pane) const noexcept
    {
        for (auto const& p : panes)
        {
            if (p.pane == pane)
            {
                return &p;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    bool IsPaneShown(Layout const& layout, PaneId const& slidOut, PaneId const& pane)
    {
        auto place = layout.Find(pane);

        if (!place)
        {
            return false;
        }

        auto group = layout.FindNode(place->group);

        if (!group || !group->ActivePane() || *group->ActivePane() != pane)
        {
            return false;
        }

        if (place->collapsed)
        {
            auto slid = slidOut.empty() ? std::nullopt : layout.Find(slidOut);
            return slid && slid->collapsed && slid->group == place->group;
        }

        auto window = layout.Window(place->window);

        if (!window || !window->root)
        {
            return false;
        }

        if (!window->filled.empty())
        {
            if (auto filled = layout.Find(window->filled))
            {
                return filled->group == place->group;
            }
        }

        return true;
    }

    _Use_decl_annotations_
    PaneId SlidOutAfter(Layout const& after, PaneId const& slidOut)
    {
        auto place = slidOut.empty() ? std::nullopt : after.Find(slidOut);
        return place && place->collapsed ? slidOut : PaneId{};
    }

    _Use_decl_annotations_
    void DescribeDockTransition(DockTransition& transition, std::vector<WindowId> const& hosts, std::function<bool(PaneId const&)> const& attached, bool placeExisting)
    {
        auto& t = transition;
        bool closing = t.kind == DockTransitionKind::MainClose;
        t.rebuild = t.kind != DockTransitionKind::Activate;
        t.panes.clear();
        t.hostsAdded.clear();
        t.hostsRemoved.clear();
        t.hostsPlaced.clear();

        std::vector<PaneId> all = t.before.AllPanes();

        for (auto const& p : t.after.AllPanes())
        {
            if (std::find(all.begin(), all.end(), p) == all.end())
            {
                all.push_back(p);
            }
        }

        for (auto const& p : all)
        {
            if (!t.retired.empty() && p == t.retired)
            {
                continue;
            }

            PaneTransition pane;
            pane.pane = p;

            if (auto from = t.before.Find(p))
            {
                pane.from = from->window;
            }

            if (auto to = closing ? std::nullopt : t.after.Find(p))
            {
                pane.to = to->window;
            }

            pane.shownBefore = attached ? attached(p) : IsPaneShown(t.before, t.slidOutBefore, p);
            pane.shownAfter = !closing && IsPaneShown(t.after, t.slidOutAfter, p);
            bool affected = pane.HostChanges() || (t.rebuild ? (pane.shownBefore || pane.shownAfter) : pane.shownBefore != pane.shownAfter);

            if (affected)
            {
                t.panes.push_back(std::move(pane));
            }
        }

        for (auto id : hosts)
        {
            if (closing || !t.after.Window(id))
            {
                t.hostsRemoved.push_back(id);
            }
        }

        if (closing)
        {
            return;
        }

        for (auto const& w : t.after.Windows())
        {
            if (std::find(hosts.begin(), hosts.end(), w->id) == hosts.end())
            {
                t.hostsAdded.push_back(w->id);
            }
            else if (placeExisting && !w->placement.bounds.Empty())
            {
                t.hostsPlaced.push_back(w->id);
            }
        }
    }

    _Use_decl_annotations_
    bool DockTransitionGate::Run(DockTransitionAsk const& ask, DockTransitionFinished const& finished,
        std::function<DockTransition()> const& describe, std::function<void()> const& prepare,
        std::function<void()> const& apply, bool canRefuse)
    {
        if ((!ask && !finished) || (m_running && !canRefuse))
        {
            if (prepare)
            {
                prepare();
            }

            if (apply)
            {
                apply();
            }

            return true;
        }

        if (m_running)
        {
            return false;
        }

        struct Reset
        {
            bool& running;
            ~Reset() { running = false; }
        } reset{ m_running };

        m_running = true;
        DockTransition transition = describe ? describe() : DockTransition{};
        transition.canRefuse = canRefuse;

        if (ask && !ask(transition) && canRefuse)
        {
            return false;
        }

        // A finish that throws while the work's own error is on its way out is reported, and the
        // work's error propagates.
        auto failed = [&](DockTransitionOutcome outcome)
            {
                if (!finished)
                {
                    return;
                }

                try
                {
                    finished(transition, outcome);
                }
                catch (...)
                {
                    if (m_suppressed)
                    {
                        m_suppressed();
                    }
                }
            };

        try
        {
            if (prepare)
            {
                prepare();
            }
        }
        catch (...)
        {
            failed(DockTransitionOutcome::RolledBack);
            throw;
        }

        try
        {
            if (apply)
            {
                apply();
            }
        }
        catch (...)
        {
            failed(DockTransitionOutcome::Incomplete);
            throw;
        }

        if (finished)
        {
            finished(transition, DockTransitionOutcome::Completed);
        }

        return true;
    }
}
