// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Splitters between docked groups: how wide they are to the pointer, and where there are none;
// and the least room a group or a split needs, which the splits keep for it. Plain C++, so the
// rules are tested without WinUI.

#pragma once

#include <functional>
#include <vector>

#include "DockLayout.h"

namespace docking
{
    // A finger or a pen needs at least this much to grab a splitter, whatever the density.
    constexpr double MinTouchSplitterHitWidth = 16;

    // How wide a splitter is to the pointer, in epx. A mouse gets the density's width (never less
    // than the gap it sits in); touch and pen get at least MinTouchSplitterHitWidth. The extra reaches
    // invisibly over the panes' edges, so the gap and the look don't change.
    double SplitterHitWidth(_In_ double gap, _In_ double densityHitWidth, _In_ bool touch);

    // Whether a split has a splitter before child `index` (between it and the one before). `fit`
    // marks the children sized by their content (bars, PaneSpec::bar): a splitter beside one would
    // change weights its Auto row or column doesn't use, so there's none; the gap stays.
    bool SplitterBetween(_In_ std::vector<bool> const& fit, _In_ size_t index);

    // The largest content minimum height a pane can report, in epx: far taller than any screen, and
    // small enough that adding tab rows, gaps, and every pane's in a split stays a finite number.
    constexpr double MaxContentMinimumHeight = 100000;

    // The most any group's or split's minimum can be, in epx, whatever it adds up to. ResolveSplit
    // adds a split's children's minimums together, so they must stay finite numbers.
    constexpr double MaxNodeMinimum = 10000000;

    // A height a pane reported for its content (PaneSpec::contentMinHeight) can be used when it's
    // a number from 0 to MaxContentMinimumHeight.
    bool UsableContentMinimum(_In_ double value) noexcept;

    // The least height a docked group needs. genericMinimum is what it needs from the density alone
    // (GroupMinHeight). chromeHeight is the tab row it shows, counted once (0 for a headerless pane
    // alone in its group). contentMinimums are its tabs' content heights: the group needs its tab
    // row plus the largest. Unusable values are skipped. Never less than genericMinimum, so with no
    // usable value it's genericMinimum exactly; never more than MaxNodeMinimum.
    double GroupMinimumHeight(_In_ double genericMinimum, _In_ double chromeHeight, _In_ std::vector<double> const& contentMinimums) noexcept;

    // The least room a node needs along one direction (vertical: its height). A group's comes from
    // groupMinimum. A split's children add up along the split, with the gap (at least 1) between
    // each two; across it, the largest child's. Never more than MaxNodeMinimum, and a value that
    // isn't a number counts as MaxNodeMinimum. The splits keep these for their children
    // (ResolveSplit): when there isn't room for them all, they shrink together.
    double NodeMinimum(_In_ Node const& node, _In_ bool vertical, _In_ double gap, _In_ std::function<double(Node const& group, bool vertical)> const& groupMinimum);

    // When the splits read their panes' content minimums again (DockManager::ContentMinimumChanged).
    // However many times it's asked, one reading is waiting at most. Asking while the minimums are
    // being read (from contentMinHeight itself) asks for nothing: that reading is current, and
    // asking again would read again forever. The waiting reading is taken only when nothing is
    // rebuilding; until then it waits, and the end of the rebuild checks it again.
    class ContentRefitRequest
    {
    public:
        enum class Asked
        {
            Waiting,       // a reading is waiting (it may have been already)
            WhileReading,  // asked during a reading: ignored
        };

        Asked Ask() noexcept;
        bool Waiting() const noexcept { return m_waiting; }

        // True when a reading was waiting and nothing is rebuilding: read and refit now. The
        // request is taken, so asking during the reading or after it waits for the next one.
        bool Take(_In_ bool rebuilding) noexcept;

        // Held for each read of a content minimum.
        class Reading
        {
        public:
            explicit Reading(_In_ ContentRefitRequest& request) noexcept : m_request(request) { ++m_request.m_reading; }
            ~Reading() { --m_request.m_reading; }
            Reading(Reading const&) = delete;
            Reading& operator=(Reading const&) = delete;

        private:
            ContentRefitRequest& m_request;
        };

        [[nodiscard]] Reading Read() noexcept { return Reading{ *this }; }
        bool InReading() const noexcept { return m_reading > 0; }

    private:
        bool m_waiting = false;
        size_t m_reading = 0;
    };
}
