// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "StageView.h"

#include "PerformanceStates.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    _Use_decl_annotations_
    StagePadLayout StagePadsFor(size_t count, double width, double height, double gap) noexcept
    {
        StagePadLayout layout{};

        if (count == 0 || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0)
        {
            return layout;
        }

        gap = std::isfinite(gap) ? std::clamp(gap, 0.0, 64.0) : StagePadGap;

        // The most columns worth trying: past this the pads are narrower than the minimum anyway.
        auto const widest = std::min<size_t>(count, static_cast<size_t>(std::max(1.0, std::floor((width + gap) / (MinimumStagePadWidth + gap)))));
        double bestScore{ -1.0 };

        for (size_t columns = 1; columns <= widest; ++columns)
        {
            auto const rows = (count + columns - 1) / columns;
            auto const cellWidth = (width - static_cast<double>(columns - 1) * gap) / static_cast<double>(columns);
            auto const cellHeight = (height - static_cast<double>(rows - 1) * gap) / static_cast<double>(rows);

            if (cellWidth < MinimumStagePadWidth || cellHeight < MinimumStagePadHeight)
            {
                continue;
            }

            // The biggest 4 by 3 pad that fits the cell.
            auto const score = std::min(cellWidth / 4.0, cellHeight / 3.0);

            if (score > bestScore)
            {
                bestScore = score;
                layout.Columns = columns;
                layout.Rows = rows;
                layout.PadWidth = cellWidth;
                layout.PadHeight = cellHeight;
            }
        }

        if (layout.Columns == 0)
        {
            // They don't all fit: as many columns as fit at the smallest width, and scroll.
            layout.Columns = widest;
            layout.Rows = (count + widest - 1) / widest;
            layout.PadWidth = std::max(MinimumStagePadWidth, (width - static_cast<double>(widest - 1) * gap) / static_cast<double>(widest));
            layout.PadHeight = std::max(MinimumStagePadHeight, layout.PadWidth * 0.75);
            layout.Scrolls = true;
        }

        layout.PadWidth = std::min(layout.PadWidth, MaximumStagePadWidth);
        layout.PadHeight = std::min(layout.PadHeight, MaximumStagePadHeight);

        // Near 4 by 3: never taller than wide, never more than twice as wide as tall.
        layout.PadHeight = std::min(layout.PadHeight, layout.PadWidth);
        layout.PadWidth = std::min(layout.PadWidth, layout.PadHeight * 2.0);

        if (!layout.Scrolls)
        {
            layout.Scrolls = static_cast<double>(layout.Rows) * layout.PadHeight + static_cast<double>(layout.Rows - 1) * gap > height + 0.5;
        }

        return layout;
    }

    _Use_decl_annotations_
    StageScenes StageScenesFrom(
        SceneThenView const& view,
        bool playing,
        std::vector<int32_t> const& pendingSlots,
        int32_t previousNow,
        size_t sceneCount) noexcept
    {
        auto const valid = [sceneCount](int32_t scene) noexcept
        {
            return scene >= 0 && static_cast<size_t>(scene) < sceneCount ? scene : -1;
        };

        StageScenes scenes{};
        auto const launched = valid(view.Scene);

        if (!playing)
        {
            // What Play carries on with.
            scenes.Now = launched;
            return scenes;
        }

        auto const waiting = launched >= 0 && std::find(pendingSlots.begin(), pendingSlots.end(), launched) != pendingSlots.end();

        if (waiting)
        {
            scenes.Starting = launched;
            auto const before = valid(previousNow);
            scenes.Now = before != launched ? before : -1;
        }
        else
        {
            scenes.Now = launched;
        }

        if (view.Counting)
        {
            scenes.Counting = true;
            scenes.Stops = view.Stops;
            scenes.Next = view.Stops ? -1 : valid(view.NextScene);
            scenes.BarsLeft = std::max<int64_t>(0, view.BarsLeft);
            scenes.Progress = std::isfinite(view.Progress) ? std::clamp(view.Progress, 0.0, 1.0) : 0.0;
        }

        return scenes;
    }

    _Use_decl_annotations_
    size_t StagePadAfterMove(size_t current, size_t count, size_t columns, StageMove move) noexcept
    {
        if (count == 0)
        {
            return 0;
        }

        columns = std::max<size_t>(1, columns);
        current = std::min(current, count - 1);

        switch (move)
        {
        case StageMove::Left:
            return current > 0 ? current - 1 : 0;

        case StageMove::Right:
            return current + 1 < count ? current + 1 : current;

        case StageMove::Up:
            return current >= columns ? current - columns : current;

        case StageMove::Down:
            if (current + columns < count)
            {
                return current + columns;
            }

            // A short last row: from the row above it, go to its last pad.
            return current / columns < (count - 1) / columns ? count - 1 : current;

        case StageMove::First:
            return 0;

        case StageMove::Last:
            return count - 1;

        default:
            return current;
        }
    }

    _Use_decl_annotations_
    size_t StagePadAfterMove(size_t current, size_t count, size_t columns, StageMove move, std::vector<bool> const& usable) noexcept
    {
        auto const on = [&usable](size_t pad) { return pad < usable.size() && usable[pad]; };

        if (count == 0)
        {
            return 0;
        }

        current = std::min(current, count - 1);

        if (move == StageMove::First || move == StageMove::Last)
        {
            for (size_t i = 0; i < count; ++i)
            {
                auto const pad = move == StageMove::First ? i : count - 1 - i;

                if (on(pad))
                {
                    return pad;
                }
            }

            return current;
        }

        auto to = current;

        for (size_t step = 0; step < count; ++step)
        {
            auto const next = StagePadAfterMove(to, count, columns, move);

            if (next == to)
            {
                break;
            }

            to = next;

            if (on(to))
            {
                return to;
            }
        }

        return current;
    }

    _Use_decl_annotations_
    std::vector<bool> ScenesWithSomethingToLaunch(Sequence const& sequence)
    {
        auto const count = sequence.Scenes.size();
        std::vector<bool> launches(count, false);

        for (size_t scene = 0; scene < count; ++scene)
        {
            launches[scene] = sequence.Scenes[scene].Then.Action != SceneThenAction::Nothing ||
                SceneRecallsState(sequence, static_cast<int32_t>(scene)) != nullptr;
        }

        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                auto const slots = std::min(track.Slots.size(), count);

                for (size_t scene = 0; scene < slots; ++scene)
                {
                    if (!launches[scene] && !track.Slots[scene].empty() && FindClip(sequence, track.Slots[scene]) != nullptr)
                    {
                        launches[scene] = true;
                    }
                }
            }

            return true;
        });

        return launches;
    }
}
