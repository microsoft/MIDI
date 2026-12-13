// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Undo and redo for layout changes: a copy of the layout before each change. Layouts are small
// (a few dozen nodes), so copies are cheap and can't get out of step the way inverse operations
// can.

#pragma once

#include "DockLayout.h"

#include <deque>
#include <optional>

namespace docking
{
    class LayoutHistory
    {
    public:
        explicit LayoutHistory(_In_ size_t limit = 100) : m_limit(limit) {}

        // Call with the layout as it was, just before a change.
        void Push(_In_ Layout const& before)
        {
            m_undo.push_back(before);
            m_redo.clear();

            while (m_undo.size() > m_limit)
            {
                m_undo.pop_front();
            }
        }

        bool CanUndo() const { return !m_undo.empty(); }
        bool CanRedo() const { return !m_redo.empty(); }

        std::optional<Layout> Undo(_In_ Layout const& current)
        {
            if (m_undo.empty())
            {
                return std::nullopt;
            }

            m_redo.push_back(current);
            Layout previous = std::move(m_undo.back());
            m_undo.pop_back();
            return previous;
        }

        std::optional<Layout> Redo(_In_ Layout const& current)
        {
            if (m_redo.empty())
            {
                return std::nullopt;
            }

            m_undo.push_back(current);
            Layout next = std::move(m_redo.back());
            m_redo.pop_back();
            return next;
        }

        void Clear()
        {
            m_undo.clear();
            m_redo.clear();
        }

        // Takes a pane that no longer exists out of every remembered layout (see Layout::Forget),
        // keeping each step. True when any layout changed.
        bool Forget(_In_ PaneId const& pane)
        {
            bool changed = false;

            for (auto* steps : { &m_undo, &m_redo })
            {
                for (auto& layout : *steps)
                {
                    if (layout.Forget(pane))
                    {
                        changed = true;
                    }
                }
            }

            return changed;
        }

        // Reset window positions and sizes in every remembered layout (Layout::ResetWindowPlaces), so
        // undo and redo can't put a window back where it was forgotten. Every step stays.
        void ResetWindowPlaces(_In_ Placement const& main, _In_ std::function<Placement(PaneId const& sizing, size_t index)> const& place)
        {
            for (auto* steps : { &m_undo, &m_redo })
            {
                for (auto& layout : *steps)
                {
                    layout.ResetWindowPlaces(main, place);
                }
            }
        }

    private:
        size_t m_limit;
        std::deque<Layout> m_undo;
        std::deque<Layout> m_redo;
    };
}
