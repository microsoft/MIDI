// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Splitters between docked groups, and the room groups and splits need. See Splitters.h.

#include "pch.h"
#include "Splitters.h"

#include <cmath>

namespace docking
{
    _Use_decl_annotations_
    double SplitterHitWidth(double gap, double densityHitWidth, bool touch)
    {
        double hit = std::max(std::max(gap, 1.0), densityHitWidth);
        return touch ? std::max(hit, MinTouchSplitterHitWidth) : hit;
    }

    _Use_decl_annotations_
    bool SplitterBetween(std::vector<bool> const& fit, size_t index)
    {
        auto fits = [&](size_t i) { return i < fit.size() && fit[i]; };
        return index > 0 && !fits(index - 1) && !fits(index);
    }

    namespace
    {
        // In [0, MaxNodeMinimum]; a value that isn't a number (an infinity less another) is the most.
        double Bounded(_In_ double value) noexcept
        {
            if (value < 0)
            {
                return 0;
            }

            return value <= MaxNodeMinimum ? value : MaxNodeMinimum;
        }
    }

    _Use_decl_annotations_
    bool UsableContentMinimum(double value) noexcept
    {
        return std::isfinite(value) && value >= 0 && value <= MaxContentMinimumHeight;
    }

    _Use_decl_annotations_
    double GroupMinimumHeight(double genericMinimum, double chromeHeight, std::vector<double> const& contentMinimums) noexcept
    {
        double result = genericMinimum;

        for (double content : contentMinimums)
        {
            if (UsableContentMinimum(content))
            {
                result = std::max(result, chromeHeight + content);
            }
        }

        return Bounded(result);
    }

    _Use_decl_annotations_
    double NodeMinimum(Node const& node, bool vertical, double gap, std::function<double(Node const& group, bool vertical)> const& groupMinimum)
    {
        if (node.isGroup)
        {
            return Bounded(groupMinimum(node, vertical));
        }

        if (node.children.empty())
        {
            return 0;
        }

        bool along = (node.orientation == Orientation::Vertical) == vertical;
        double total = 0;

        for (auto const& child : node.children)
        {
            double m = NodeMinimum(*child, vertical, gap, groupMinimum);
            total = along ? total + m : std::max(total, m);
        }

        return Bounded(along ? total + std::max(gap, 1.0) * static_cast<double>(node.children.size() - 1) : total);
    }

    ContentRefitRequest::Asked ContentRefitRequest::Ask() noexcept
    {
        if (InReading())
        {
            return Asked::WhileReading;
        }

        m_waiting = true;
        return Asked::Waiting;
    }

    _Use_decl_annotations_
    bool ContentRefitRequest::Take(bool rebuilding) noexcept
    {
        if (!m_waiting || rebuilding)
        {
            return false;
        }

        m_waiting = false;
        return true;
    }
}
