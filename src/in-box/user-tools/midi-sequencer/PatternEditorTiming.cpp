// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Timing in the pattern editor (design section 39): lanes with a step size of their own, drawn by
// time so they line up with the other lanes; where a nudge moves a step, its flam or drag, and
// where its ratchet repeats play; a lane's push or pull in its header; and Ctrl+drag across a step
// to nudge it, with the value shown as it moves.

#include "pch.h"
#include "PatternEditor.h"
#include "SequencePatternTiming.h"

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;

namespace midisequencer
{
    namespace
    {
        // The push in a lane's header, left of M and S.
        constexpr float PushRightGap = 50.0f;
        constexpr float PushWidth = 34.0f;
        constexpr float PushHeight = 18.0f;
    }

    _Use_decl_annotations_
    float PatternEditor::XAtColumn(double column) const noexcept
    {
        column = std::clamp(column, 0.0, 60000.0);

        auto const whole = static_cast<uint16_t>(std::floor(column));
        auto const part = static_cast<float>(column - static_cast<double>(whole));
        auto const left = ColumnX(whole);
        return left + part * (ColumnX(static_cast<uint16_t>(whole + 1)) - left);
    }

    _Use_decl_annotations_
    double PatternEditor::LaneColumns(PatternLane const& lane) const noexcept
    {
        if (m_clip == nullptr)
        {
            return 1.0;
        }

        auto const& pattern = *m_clip->Pattern;
        return static_cast<double>(LaneStepTicks(pattern, lane)) / static_cast<double>(std::clamp<int64_t>(pattern.StepTicks, 1, TicksPerQuarterNote * 4));
    }

    _Use_decl_annotations_
    float PatternEditor::StepLeft(size_t lane, uint16_t step) const noexcept
    {
        if (m_clip == nullptr || lane >= m_clip->Pattern->Lanes.size() || !LaneHasOwnStepSize(*m_clip->Pattern, m_clip->Pattern->Lanes[lane]))
        {
            return ColumnX(step);
        }

        return XAtColumn(static_cast<double>(step) * LaneColumns(m_clip->Pattern->Lanes[lane]));
    }

    _Use_decl_annotations_
    float PatternEditor::StepWidth(size_t lane, uint16_t step) const noexcept
    {
        if (m_clip == nullptr || lane >= m_clip->Pattern->Lanes.size() || !LaneHasOwnStepSize(*m_clip->Pattern, m_clip->Pattern->Lanes[lane]))
        {
            return m_cellWidth;
        }

        auto const columns = LaneColumns(m_clip->Pattern->Lanes[lane]);
        auto const left = XAtColumn(static_cast<double>(step) * columns);
        auto const right = XAtColumn(static_cast<double>(step + 1) * columns);
        return std::max(4.0f, right - left - CellGap);
    }

    _Use_decl_annotations_
    std::optional<uint16_t> PatternEditor::OwnSizeStepAt(size_t lane, float x) const noexcept
    {
        if (m_clip == nullptr || lane >= m_clip->Pattern->Lanes.size())
        {
            return std::nullopt;
        }

        auto const count = LaneStepCount(*m_clip->Pattern, m_clip->Pattern->Lanes[lane]);

        for (uint16_t step = 0; step < count; ++step)
        {
            auto const left = StepLeft(lane, step) - CellGap / 2.0f;

            if (x >= left && x < left + StepWidth(lane, step) + CellGap)
            {
                return step;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    int32_t PatternEditor::PlayingStep(PatternLane const& lane) const noexcept
    {
        if (m_clip == nullptr || m_playTick < 0)
        {
            return -1;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const perPass = LaneStepsPerPass(pattern, lane);
        auto const local = std::min<uint64_t>(static_cast<uint64_t>(m_playTick / LaneStepTicks(pattern, lane)), perPass - 1);
        auto const global = m_playPass * perPass + local;
        return static_cast<int32_t>(global % LaneStepCount(pattern, lane));
    }

    _Use_decl_annotations_
    uint16_t PatternEditor::StepAtSameTime(size_t fromLane, size_t toLane, uint16_t step) const noexcept
    {
        if (m_clip == nullptr || fromLane >= m_clip->Pattern->Lanes.size() || toLane >= m_clip->Pattern->Lanes.size())
        {
            return step;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const tick = static_cast<double>(step) * static_cast<double>(LaneStepTicks(pattern, pattern.Lanes[fromLane]));
        auto const to = std::round(tick / static_cast<double>(LaneStepTicks(pattern, pattern.Lanes[toLane])));
        return static_cast<uint16_t>(std::clamp(to, 0.0, 65535.0));
    }

    _Use_decl_annotations_
    void PatternEditor::DrawOwnSizeLane(canvas::CanvasDrawingSession const& ds, size_t laneIndex, float top)
    {
        auto const& pattern = *m_clip->Pattern;
        auto const& lane = pattern.Lanes[laneIndex];
        auto const laneSteps = LaneStepCount(pattern, lane);
        auto const playing = PlayingStep(lane);

        // The timing marks measure a nudge against this lane's steps.
        struct Restore
        {
            int64_t& Ticks;
            ~Restore() { Ticks = 0; }
        } restore{ m_cellStepTicks };

        m_cellStepTicks = LaneStepTicks(pattern, lane);

        auto cells = CellsLayer(ds);

        for (uint16_t step = 0; step < laneSteps; ++step)
        {
            auto const x = StepLeft(laneIndex, step);

            if (x > m_width)
            {
                break;
            }

            auto const selected = m_selectedLane == laneIndex && m_selectedStep == step;
            DrawCell(ds, x, top, StepWidth(laneIndex, step), LaneHeight, FindStep(lane, step), false, selected, playing == step, {});
        }

        // Past the lane's end, up to the last column, nothing plays.
        auto const end = XAtColumn(static_cast<double>(laneSteps) * LaneColumns(lane));
        auto const last = ColumnX(static_cast<uint16_t>(m_columns - 1)) + m_cellWidth;

        if (end + CellGap < last)
        {
            DrawCell(ds, end, top, last - end, LaneHeight, nullptr, true, false, false, {});
        }

        cells.Close();
    }

    _Use_decl_annotations_
    void PatternEditor::DrawTimingMarks(
        canvas::CanvasDrawingSession const& ds,
        float x,
        float y,
        float w,
        float h,
        PatternStep const& step,
        bool selected,
        Color ink)
    {
        auto const usable = std::max(4.0f, w - 10.0f);

        // A dash for each ratchet repeat, where it plays: closer together as they speed up.
        if (step.Ratchet > 1)
        {
            for (uint8_t r = 0; r < step.Ratchet; ++r)
            {
                auto const start = static_cast<float>(RatchetPosition(step.Timing, r, step.Ratchet));
                auto const end = static_cast<float>(RatchetPosition(step.Timing, static_cast<uint8_t>(r + 1), step.Ratchet));
                ds.FillRectangle(x + 5.0f + start * usable + 1.0f, y + h - 6.0f, std::max(1.0f, (end - start) * usable - 2.0f), 2.0f, ink);
            }
        }

        // A dot for each grace hit of a flam or a drag.
        if (step.Grace != StepGrace::None)
        {
            auto const dots = step.Grace == StepGrace::Drag ? 2 : 1;

            for (int32_t i = 0; i < dots; ++i)
            {
                ds.FillCircle(x + 5.0f + static_cast<float>(i) * 5.0f, y + h - (step.Ratchet > 1 ? 12.0f : 7.0f), 1.6f, ink);
            }
        }

        // Nudged early or late: a line along the bottom from the step's middle to where it plays,
        // with a mark there. Half a step either way reaches the cell's edges.
        auto const nudge = m_gesture == Gesture::Nudge && selected ? m_dragNudge : static_cast<int32_t>(step.Nudge);

        if (nudge != 0 && m_clip != nullptr)
        {
            auto const stepTicks = m_cellStepTicks > 0 ? m_cellStepTicks : std::max<int64_t>(1, m_clip->Pattern->StepTicks);
            auto const fraction = std::clamp(static_cast<float>(nudge) / static_cast<float>(stepTicks), -0.5f, 0.5f);
            auto const middle = x + w / 2.0f;
            auto const at = std::clamp(middle + fraction * (w - 4.0f), x + 2.0f, x + w - 2.0f);

            ds.DrawLine(middle, y + h - 2.0f, at, y + h - 2.0f, ink, 1.0f);
            ds.FillRectangle(at - 1.0f, y + h - 10.0f, 2.0f, 9.0f, ink);
        }
    }

    _Use_decl_annotations_
    bool PatternEditor::HitsLanePush(Point point, float top, float height) const noexcept
    {
        auto const right = LaneHeaderWidth - 12.0f;
        auto const left = right - PushRightGap - PushWidth;
        auto const y = top + (height - PushHeight) / 2.0f;
        return point.X >= left && point.X < left + PushWidth && point.Y >= y && point.Y < y + PushHeight;
    }

    _Use_decl_annotations_
    void PatternEditor::DrawLanePush(canvas::CanvasDrawingSession const& ds, float top, float height, PatternLane const& lane)
    {
        if (!m_strings.LanePush)
        {
            return;
        }

        auto const& colors = *m_palette;
        auto const right = LaneHeaderWidth - 12.0f;
        auto const left = right - PushRightGap - PushWidth;
        auto const y = top + (height - PushHeight) / 2.0f;
        auto const on = lane.Push != 0;

        ds.FillRoundedRectangle(left, y, PushWidth, PushHeight, 3.0f, 3.0f, on ? WithAlpha(colors.Accent, 0.3) : colors.EmptySlotFill);
        ds.DrawRoundedRectangle(left + 0.5f, y + 0.5f, PushWidth - 1.0f, PushHeight - 1.0f, 3.0f, 3.0f, colors.StrokeStrong, 1.0f);
        ds.DrawText(winrt::hstring{ m_strings.LanePush(lane) }, left, y, PushWidth, PushHeight, on ? colors.Text : colors.Text3, m_letterText);
    }

    _Use_decl_annotations_
    void PatternEditor::DrawNudgeValue(canvas::CanvasDrawingSession const& ds)
    {
        if (m_gesture != Gesture::Nudge || m_clip == nullptr || !m_strings.NudgeValue || !HasSelection())
        {
            return;
        }

        auto const& colors = *m_palette;
        auto const row = Melodic() ? size_t{ 0 } : m_selectedLane;
        auto const middle = StepLeft(m_selectedLane, m_selectedStep) + StepWidth(m_selectedLane, m_selectedStep) / 2.0f;

        constexpr float Width = 132.0f;
        constexpr float Height = 20.0f;

        auto const left = std::clamp(middle - Width / 2.0f, LaneHeaderWidth, std::max(LaneHeaderWidth, m_width - Width - 4.0f));
        auto const top = std::max(GridTop(), RowTop(row) - Height - 2.0f);

        ds.FillRoundedRectangle(left, top, Width, Height, 4.0f, 4.0f, colors.LauncherBackground);
        ds.DrawRoundedRectangle(left + 0.5f, top + 0.5f, Width - 1.0f, Height - 1.0f, 4.0f, 4.0f, colors.Accent, 1.0f);
        ds.DrawText(winrt::hstring{ m_strings.NudgeValue(m_dragNudge) }, left, top, Width, Height, colors.Text, m_centerText);
    }

    _Use_decl_annotations_
    bool PatternEditor::BeginNudge(Point point)
    {
        if (m_clip == nullptr)
        {
            return false;
        }

        auto const hit = HitTest(point);
        auto const& pattern = *m_clip->Pattern;

        if (hit.Target != PatternTarget::Step || hit.Lane >= pattern.Lanes.size())
        {
            return false;
        }

        auto const step = FindStep(pattern.Lanes[hit.Lane], hit.Step);

        if (step == nullptr)
        {
            return false;
        }

        Select(hit.Lane, hit.Step);

        m_pressHit = hit;
        m_pressPoint = point;
        m_gesture = Gesture::Nudge;
        m_startNudge = step->Nudge;
        m_dragNudge = step->Nudge;
        m_nudgeStepTicks = LaneStepTicks(pattern, pattern.Lanes[hit.Lane]);
        return true;
    }

    _Use_decl_annotations_
    bool PatternEditor::MoveNudge(Point point) noexcept
    {
        // Across a whole cell is a whole step's worth, held to half a step either way.
        auto const across = std::max(4.0f, StepWidth(m_pressHit.Lane, m_pressHit.Step) + CellGap);
        auto const ticks = static_cast<double>(point.X - m_pressPoint.X) / static_cast<double>(across) * static_cast<double>(m_nudgeStepTicks);
        auto const reach = static_cast<int32_t>(std::min<int64_t>(m_nudgeStepTicks / 2, INT16_MAX));
        auto const value = std::clamp(m_startNudge + static_cast<int32_t>(std::lround(ticks)), -reach, reach);

        if (value == m_dragNudge)
        {
            return false;
        }

        m_dragNudge = value;
        return true;
    }

    std::optional<PatternEdit> PatternEditor::FinishNudge()
    {
        m_gesture = Gesture::None;

        if (m_clip == nullptr || m_dragNudge == m_startNudge)
        {
            return std::nullopt;
        }

        PatternEdit edit{};
        edit.After = *m_clip->Pattern;

        if (m_pressHit.Lane >= edit.After.Lanes.size())
        {
            return std::nullopt;
        }

        auto const step = FindStep(edit.After.Lanes[m_pressHit.Lane], m_pressHit.Step);

        if (step == nullptr)
        {
            return std::nullopt;
        }

        step->Nudge = static_cast<int16_t>(m_dragNudge);
        edit.Name = m_strings.UndoNudge;
        return edit;
    }

    _Use_decl_annotations_
    Point PatternEditor::LaneMenuPoint(size_t lane) const noexcept
    {
        auto const row = Melodic() ? size_t{ 0 } : lane;
        return Point{ LaneHeaderWidth / 2.0f, std::max(GridTop(), RowTop(row) + LaneHeight / 2.0f) };
    }
}
