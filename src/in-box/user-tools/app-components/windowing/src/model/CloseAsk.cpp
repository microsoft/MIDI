// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CloseAsk.h"

namespace docking
{
    struct CloseAsker::State
    {
        std::multiset<PaneId> asking;
    };

    struct CloseAsker::Job
    {
        std::weak_ptr<State> state;
        std::vector<std::pair<PaneId, CloseQuestion>> panes;
        size_t next = 0;
        std::function<void(bool)> done;
        bool ended = false;
    };

    CloseAsker::CloseAsker() : m_state(std::make_shared<State>())
    {
    }

    CloseAsker::~CloseAsker() = default;

    _Use_decl_annotations_
    bool CloseAsker::Asking(PaneId const& pane) const
    {
        return m_state->asking.contains(pane);
    }

    _Use_decl_annotations_
    bool CloseAsker::Ask(std::vector<std::pair<PaneId, CloseQuestion>> panes, std::function<void(bool)> done)
    {
        std::erase_if(panes, [](auto const& p) { return !p.second; });

        for (auto const& [pane, question] : panes)
        {
            if (Asking(pane))
            {
                return false;
            }
        }

        if (panes.empty())
        {
            if (done)
            {
                done(true);
            }

            return true;
        }

        auto job = std::make_shared<Job>();
        job->state = m_state;
        job->panes = std::move(panes);
        job->done = std::move(done);

        for (auto const& [pane, question] : job->panes)
        {
            m_state->asking.insert(pane);
        }

        Next(job);
        return true;
    }

    _Use_decl_annotations_
    void CloseAsker::End(Job& job, bool mayClose)
    {
        if (job.ended)
        {
            return;
        }

        job.ended = true;

        if (auto state = job.state.lock())
        {
            for (auto const& [pane, question] : job.panes)
            {
                if (auto it = state->asking.find(pane); it != state->asking.end())
                {
                    state->asking.erase(it);
                }
            }

            auto done = std::move(job.done);

            if (done)
            {
                done(mayClose);
            }
        }
    }

    _Use_decl_annotations_
    void CloseAsker::Next(std::shared_ptr<Job> const& job)
    {
        // A question may answer before it returns; the loop takes those answers, so a long run of
        // panes with nothing to save doesn't nest a call per pane.
        while (job->next < job->panes.size())
        {
            if (job->state.expired())
            {
                return;
            }

            auto& [pane, question] = job->panes[job->next++];

            struct Turn
            {
                bool inside = true;
                bool answered = false;
                bool yes = false;
            };

            auto turn = std::make_shared<Turn>();
            CloseAnswer answer = [job, turn](bool yes)
            {
                if (turn->answered)
                {
                    return;
                }

                turn->answered = true;
                turn->yes = yes;

                if (turn->inside)
                {
                    return;
                }

                if (!yes)
                {
                    End(*job, false);
                }
                else
                {
                    Next(job);
                }
            };

            try
            {
                question(pane, answer);
            }
            catch (...)
            {
                End(*job, false);
                throw;
            }

            turn->inside = false;

            if (!turn->answered)
            {
                return;
            }

            if (!turn->yes)
            {
                End(*job, false);
                return;
            }
        }

        End(*job, true);
    }
}
