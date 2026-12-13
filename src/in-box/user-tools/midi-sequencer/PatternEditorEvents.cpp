// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Event lanes in the pattern editor: a row for each of the pattern's event lanes, below the note
// lanes, then a row that adds one. A step is a cell with a bar as tall as its value. A click with
// Draw turns a step on at the middle of the range, a click with Erase turns it off, and a drag up
// or down on a step that's on sets its value. The window turns each finished gesture into one
// undo step, as it does for the note lanes.

#include "pch.h"
#include "PatternEditor.h"
#include "SequencePatternEvents.h"
#include "SequencePatternTiming.h"

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;

namespace midisequencer
{
    namespace
    {
        // The event rows have a color of their own, so they aren't mistaken for notes.
        constexpr Color EventColor = FromRgb(0x4FB6C6);
        constexpr float Radius = 3.0f;

        // A drag this far up or down goes from the bottom of the range to the top.
        constexpr float ValueDragPixels = 120.0f;

        constexpr double FullRange = 4294967295.0;
    }

    size_t PatternEditor::BaseRowCount() const noexcept
    {
        if (m_clip == nullptr)
        {
            return 0;
        }

        // Drums: a row for each lane, the accent row, and the row that adds a lane. Melodic: note,
        // accent, slide.
        return Melodic() ? 3 : m_clip->Pattern->Lanes.size() + 2;
    }

    size_t PatternEditor::EventLaneCount() const noexcept
    {
        return m_clip != nullptr ? m_clip->Pattern->EventLanes.size() : 0;
    }

    _Use_decl_annotations_
    double PatternEditor::EventLaneColumns(PatternEventLane const& lane) const noexcept
    {
        if (m_clip == nullptr)
        {
            return 1.0;
        }

        auto const& pattern = *m_clip->Pattern;
        return static_cast<double>(LaneStepTicks(pattern, lane)) / static_cast<double>(std::clamp<int64_t>(pattern.StepTicks, 1, TicksPerQuarterNote * 4));
    }

    _Use_decl_annotations_
    float PatternEditor::EventStepLeft(size_t lane, uint16_t step) const noexcept
    {
        if (m_clip == nullptr || lane >= EventLaneCount() || !LaneHasOwnStepSize(*m_clip->Pattern, m_clip->Pattern->EventLanes[lane]))
        {
            return ColumnX(step);
        }

        return XAtColumn(static_cast<double>(step) * EventLaneColumns(m_clip->Pattern->EventLanes[lane]));
    }

    _Use_decl_annotations_
    float PatternEditor::EventStepWidth(size_t lane, uint16_t step) const noexcept
    {
        if (m_clip == nullptr || lane >= EventLaneCount() || !LaneHasOwnStepSize(*m_clip->Pattern, m_clip->Pattern->EventLanes[lane]))
        {
            return m_cellWidth;
        }

        auto const columns = EventLaneColumns(m_clip->Pattern->EventLanes[lane]);
        auto const left = XAtColumn(static_cast<double>(step) * columns);
        auto const right = XAtColumn(static_cast<double>(step + 1) * columns);
        return std::max(4.0f, right - left - CellGap);
    }

    _Use_decl_annotations_
    std::optional<uint16_t> PatternEditor::EventStepAt(size_t lane, float x) const noexcept
    {
        if (m_clip == nullptr || lane >= EventLaneCount())
        {
            return std::nullopt;
        }

        auto const count = LaneStepCount(*m_clip->Pattern, m_clip->Pattern->EventLanes[lane]);

        for (uint16_t step = 0; step < count; ++step)
        {
            auto const left = EventStepLeft(lane, step) - CellGap / 2.0f;

            if (x >= left && x < left + EventStepWidth(lane, step) + CellGap)
            {
                return step;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    int32_t PatternEditor::PlayingEventStep(PatternEventLane const& lane) const noexcept
    {
        if (m_clip == nullptr || m_playTick < 0)
        {
            return -1;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const perPass = std::max<uint64_t>(1, LaneStepsPerPass(pattern, lane));
        auto const local = std::min<uint64_t>(static_cast<uint64_t>(m_playTick / LaneStepTicks(pattern, lane)), perPass - 1);
        auto const global = m_playPass * perPass + local;
        return static_cast<int32_t>(global % LaneStepCount(pattern, lane));
    }

    // ---------------------------------------------------------------- selecting

    bool PatternEditor::HasEventSelection() const noexcept
    {
        return m_clip != nullptr && m_selectedEventLane < m_clip->Pattern->EventLanes.size();
    }

    _Use_decl_annotations_
    void PatternEditor::SelectEvent(size_t lane, uint16_t step) noexcept
    {
        m_selectedLane = SIZE_MAX;
        m_selectedEventLane = lane;
        m_selectedEventStep = step;
    }

    _Use_decl_annotations_
    bool PatternEditor::MoveEventSelection(int32_t steps, int32_t lanes) noexcept
    {
        if (!HasEventSelection())
        {
            return false;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const lane = static_cast<size_t>(std::clamp<int64_t>(static_cast<int64_t>(m_selectedEventLane) + lanes, 0, static_cast<int64_t>(pattern.EventLanes.size()) - 1));
        auto const laneSteps = LaneStepCount(pattern, pattern.EventLanes[lane]);
        auto const step = static_cast<uint16_t>(std::clamp<int32_t>(static_cast<int32_t>(m_selectedEventStep) + steps, 0, laneSteps - 1));

        if (lane == m_selectedEventLane && step == m_selectedEventStep)
        {
            return false;
        }

        SelectEvent(lane, step);
        EnsureEventVisible();
        return true;
    }

    bool PatternEditor::EnterEventLanes() noexcept
    {
        if (m_clip == nullptr || m_clip->Pattern->EventLanes.empty())
        {
            return false;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const laneSteps = LaneStepCount(pattern, pattern.EventLanes.front());
        auto const step = HasSelection() ? std::min<uint16_t>(m_selectedStep, static_cast<uint16_t>(laneSteps - 1)) : uint16_t{ 0 };

        SelectEvent(0, step);
        EnsureEventVisible();
        return true;
    }

    bool PatternEditor::LeaveEventLanes() noexcept
    {
        if (!HasEventSelection() || m_clip->Pattern->Lanes.empty())
        {
            return false;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const lane = Melodic() ? size_t{ 0 } : pattern.Lanes.size() - 1;
        auto const laneSteps = LaneStepCount(pattern, pattern.Lanes[lane]);
        auto const step = std::min<uint16_t>(m_selectedEventStep, static_cast<uint16_t>(laneSteps - 1));

        Select(lane, step);
        EnsureVisible(Melodic() ? 0 : lane);
        return true;
    }

    void PatternEditor::EnsureEventVisible() noexcept
    {
        if (!HasEventSelection())
        {
            return;
        }

        auto const row = BaseRowCount() + m_selectedEventLane;
        auto const top = RowTop(row);
        auto const bottom = top + RowHeight(row);

        if (top < GridTop())
        {
            m_scrollY -= GridTop() - top + 4.0f;
        }
        else if (bottom > GridBottom())
        {
            m_scrollY += bottom - GridBottom() + 4.0f;
        }

        auto const left = EventStepLeft(m_selectedEventLane, m_selectedEventStep);
        auto const right = left + EventStepWidth(m_selectedEventLane, m_selectedEventStep);

        if (left < LaneHeaderWidth)
        {
            m_scrollX -= LaneHeaderWidth - left + 4.0f;
        }
        else if (right > m_width - 14.0f)
        {
            m_scrollX += right - (m_width - 14.0f) + 4.0f;
        }

        ClampScroll();
    }

    std::optional<size_t> PatternEditor::PressedEventLaneName() const noexcept
    {
        return m_gesture == Gesture::EventLanePress ? std::optional<size_t>{ m_pressHit.Lane } : std::nullopt;
    }

    _Use_decl_annotations_
    Point PatternEditor::EventLaneMenuPoint(size_t lane) const noexcept
    {
        return Point{ LaneHeaderWidth / 2.0f, std::max(GridTop(), RowTop(BaseRowCount() + lane) + LaneHeight / 2.0f) };
    }

    // ---------------------------------------------------------------- drawing

    _Use_decl_annotations_
    void PatternEditor::DrawEventRows(canvas::CanvasDrawingSession const& ds)
    {
        if (m_clip == nullptr || m_palette == nullptr)
        {
            return;
        }

        auto const& colors = *m_palette;
        auto const& pattern = *m_clip->Pattern;
        auto const base = BaseRowCount();

        for (size_t i = 0; i < pattern.EventLanes.size(); ++i)
        {
            auto const top = RowTop(base + i);

            if (top > GridBottom() || top + LaneHeight < GridTop())
            {
                continue;
            }

            auto const& lane = pattern.EventLanes[i];
            auto const laneSteps = LaneStepCount(pattern, lane);
            auto const playing = PlayingEventStep(lane);

            DrawEventLaneHeader(ds, top, lane);

            auto cells = CellsLayer(ds);

            for (uint16_t step = 0; step < laneSteps; ++step)
            {
                auto const x = EventStepLeft(i, step);

                if (x > m_width)
                {
                    break;
                }

                auto const selected = m_selectedEventLane == i && m_selectedEventStep == step;
                DrawEventCell(ds, x, top, EventStepWidth(i, step), LaneHeight, lane, FindEventStep(lane, step), selected, playing == step);
            }

            // Past the lane's end, up to the last column, nothing plays.
            auto const last = ColumnX(static_cast<uint16_t>(m_columns - 1)) + m_cellWidth;
            auto const end = LaneHasOwnStepSize(pattern, lane) ? XAtColumn(static_cast<double>(laneSteps) * EventLaneColumns(lane)) : ColumnX(laneSteps);

            if (end + CellGap < last)
            {
                DrawCell(ds, end, top, last - end, LaneHeight, nullptr, true, false, false, {});
            }

            cells.Close();
        }

        auto const addTop = RowTop(base + pattern.EventLanes.size());

        if (pattern.EventLanes.size() < MaximumPatternEventLanes && addTop <= GridBottom() && addTop + SmallRowHeight >= GridTop())
        {
            canvasGeometry::CanvasStrokeStyle dashed{};
            dashed.CustomDashStyle({ 3.0f, 2.0f });

            Rect const box{ 12.0f, addTop, LaneHeaderWidth - 24.0f, SmallRowHeight };
            ds.DrawRoundedRectangle(box, 4.0f, 4.0f, colors.EmptySlotStroke, 1.0f, dashed);
            ds.DrawText(winrt::hstring{ L"+  " + std::wstring{ m_strings.AddEventLane } }, box, colors.Text, m_centerText);
        }
    }

    _Use_decl_annotations_
    void PatternEditor::DrawEventLaneHeader(canvas::CanvasDrawingSession const& ds, float top, PatternEventLane const& lane)
    {
        auto const& colors = *m_palette;
        auto const left = 12.0f;
        auto const right = LaneHeaderWidth - 12.0f;

        ds.FillRoundedRectangle(left, top, right - left, LaneHeight, 4.0f, 4.0f, colors.LauncherBackground);
        ds.DrawRoundedRectangle(left + 0.5f, top + 0.5f, right - left - 1.0f, LaneHeight - 1.0f, 4.0f, 4.0f, colors.Divider, 1.0f);
        ds.FillRoundedRectangle(left + 5.0f, top + 6.0f, 3.0f, std::max(2.0f, LaneHeight - 12.0f), 1.5f, 1.5f, EventColor);

        auto const textLeft = left + 15.0f;
        auto const textWidth = std::max(1.0f, right - 52.0f - textLeft);
        auto const name = m_strings.EventLaneName ? m_strings.EventLaneName(lane) : lane.Name;
        auto const detail = m_strings.EventLaneDetail ? m_strings.EventLaneDetail(lane, LaneStepCount(*m_clip->Pattern, lane)) : std::wstring{};

        ds.DrawText(winrt::hstring{ name }, textLeft, top + 4.0f, textWidth, 18.0f, colors.Text, m_laneTitle);
        ds.DrawText(winrt::hstring{ detail }, textLeft, top + 22.0f, textWidth, 16.0f, colors.Text3, m_laneSub);

        // M, the way the note lanes draw it.
        auto const x = right - 46.0f;
        auto const y = top + (LaneHeight - 18.0f) / 2.0f;

        ds.FillRoundedRectangle(x, y, 18.0f, 18.0f, 3.0f, 3.0f, lane.Muted ? colors.Mute : colors.EmptySlotFill);
        ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, 17.0f, 17.0f, 3.0f, 3.0f, colors.StrokeStrong, 1.0f);
        ds.DrawText(m_strings.MuteLetter, x, y, 18.0f, 18.0f, lane.Muted ? FromRgb(0x1A1A1A) : colors.Text2, m_letterText);
    }

    _Use_decl_annotations_
    void PatternEditor::DrawEventCell(
        canvas::CanvasDrawingSession const& ds,
        float x,
        float y,
        float w,
        float h,
        PatternEventLane const& lane,
        PatternEventStep const* step,
        bool selected,
        bool playing)
    {
        auto const& colors = *m_palette;

        if (step == nullptr)
        {
            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, colors.EmptySlotFill);
            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, colors.EmptySlotStroke, 1.0f);
        }
        else
        {
            // Bar height is the value, from the bottom of the range to the top.
            auto const value = m_gesture == Gesture::EventValue && selected ? m_eventDragValue : step->Value;
            auto const fraction = std::clamp(static_cast<float>(static_cast<double>(value) / FullRange), 0.04f, 1.0f);
            auto const barTop = y + h * (1.0f - fraction);
            auto const base = colors.Light ? FromRgb(0xFFFFFF) : colors.RollBackground;

            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, Mix(EventColor, 0.42, base));

            {
                auto layer = ds.CreateLayer(1.0f, Rect{ x, barTop, w, y + h - barTop });
                ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, Mix(EventColor, 0.85, base));
                layer.Close();
            }

            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, WithAlpha(EventColor, 0.9), 1.0f);

            auto const ink = colors.Light ? FromRgb(0x1A1A1A) : Rgba(255, 255, 255);

            // Top left: the value, in the target's own units.
            if (w >= 26.0f && m_strings.EventValue)
            {
                ds.DrawText(winrt::hstring{ m_strings.EventValue(lane, value) }, x + 3.0f, y + 2.0f, std::max(1.0f, w - 5.0f), 14.0f, ink, m_badgeText);
            }

            // Bottom left: the chance. Right, under the value: when it plays.
            if (step->Chance < 100 && w >= 20.0f)
            {
                ds.DrawText(winrt::hstring{ std::format(L"{}%", step->Chance) }, x + 3.0f, y + h - 13.0f, std::max(1.0f, w - 5.0f), 12.0f, ink, m_badgeText);
            }

            if (step->Condition != StepCondition::Always)
            {
                winrt::hstring condition{};

                switch (step->Condition)
                {
                case StepCondition::Every: condition = winrt::hstring{ std::format(L"{}:{}", step->Of, step->Every) }; break;
                case StepCondition::FirstPass: condition = m_strings.BadgeFirst; break;
                case StepCondition::Fill: condition = m_strings.BadgeFill; break;
                case StepCondition::NotFill: condition = m_strings.BadgeNotFill; break;
                default: condition = m_strings.BadgeNotFirst; break;
                }

                ds.DrawText(condition, x + 2.0f, y + 13.0f, std::max(1.0f, w - 5.0f), 12.0f, ink, m_badgeRight);
            }

            // Nudged early or late: a line along the bottom from the step's middle to where it
            // plays, with a mark there. Half a step either way reaches the cell's edges.
            if (step->Nudge != 0 && m_clip != nullptr)
            {
                auto const stepTicks = LaneStepTicks(*m_clip->Pattern, lane);
                auto const nudged = std::clamp(static_cast<float>(step->Nudge) / static_cast<float>(stepTicks), -0.5f, 0.5f);
                auto const middle = x + w / 2.0f;
                auto const at = std::clamp(middle + nudged * (w - 4.0f), x + 2.0f, x + w - 2.0f);

                ds.DrawLine(middle, y + h - 2.0f, at, y + h - 2.0f, ink, 1.0f);
                ds.FillRectangle(at - 1.0f, y + h - 10.0f, 2.0f, 9.0f, ink);
            }
        }

        if (playing)
        {
            ds.DrawRoundedRectangle(x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, Radius + 1.0f, Radius + 1.0f, WithAlpha(colors.Text, 0.85), 1.2f);
        }

        if (selected)
        {
            ds.DrawRoundedRectangle(x - 1.5f, y - 1.5f, w + 3.0f, h + 3.0f, Radius + 1.5f, Radius + 1.5f, colors.Accent, 2.0f);
        }
    }

    // ---------------------------------------------------------------- pointing

    _Use_decl_annotations_
    PatternHit PatternEditor::EventRowHit(Point point, size_t eventRow) const noexcept
    {
        PatternHit hit{};

        if (m_clip == nullptr)
        {
            return hit;
        }

        auto const& pattern = *m_clip->Pattern;

        // The row after the lanes adds one.
        if (eventRow >= pattern.EventLanes.size())
        {
            if (point.X >= 12.0f && point.X < LaneHeaderWidth - 12.0f && pattern.EventLanes.size() < MaximumPatternEventLanes)
            {
                hit.Target = PatternTarget::AddEventLane;
            }

            return hit;
        }

        hit.Lane = eventRow;

        if (point.X < LaneHeaderWidth - 8.0f)
        {
            if (point.X < 12.0f)
            {
                return hit;
            }

            auto const top = RowTop(BaseRowCount() + eventRow);
            auto const right = LaneHeaderWidth - 12.0f;
            auto const y = top + (LaneHeight - 18.0f) / 2.0f;

            if (point.Y >= y && point.Y < y + 18.0f && point.X >= right - 46.0f && point.X < right - 28.0f)
            {
                hit.Target = PatternTarget::EventLaneMute;
                return hit;
            }

            hit.Target = PatternTarget::EventLaneName;
            return hit;
        }

        // A step scrolled away under the lanes' names isn't there to click.
        if (point.X < LaneHeaderWidth - CellGap / 2.0f)
        {
            return hit;
        }

        if (auto const step = EventStepAt(eventRow, point.X); step.has_value())
        {
            hit.Step = *step;
            hit.Target = PatternTarget::EventStep;
        }

        return hit;
    }

    _Use_decl_annotations_
    std::optional<bool> PatternEditor::PressEvents(Point point, PatternHit const& hit, bool rightButton)
    {
        if (m_clip == nullptr)
        {
            return std::nullopt;
        }

        // The name: let go where it was pressed, it's a click, which opens the lane's menu.
        if (hit.Target == PatternTarget::EventLaneName && !rightButton)
        {
            m_pressHit = hit;
            m_pressPoint = point;
            m_gesture = Gesture::EventLanePress;
            return true;
        }

        if (hit.Target != PatternTarget::EventStep || hit.Lane >= m_clip->Pattern->EventLanes.size())
        {
            return std::nullopt;
        }

        SelectEvent(hit.Lane, hit.Step);

        if (rightButton)
        {
            return true;
        }

        auto const& lane = m_clip->Pattern->EventLanes[hit.Lane];
        auto const step = FindEventStep(lane, hit.Step);

        m_pressHit = hit;
        m_pressPoint = point;
        m_gesture = Gesture::EventStep;
        m_pressedOn = step != nullptr;
        m_eventStartValue = step != nullptr ? step->Value : DefaultEventValue(lane.Target);
        m_eventDragValue = m_eventStartValue;
        return true;
    }

    _Use_decl_annotations_
    bool PatternEditor::MoveEvents(Point point)
    {
        if (m_clip == nullptr || !m_pressedOn || m_tool == PatternTool::Erase || m_pressHit.Lane >= m_clip->Pattern->EventLanes.size())
        {
            return false;
        }

        auto const rise = m_pressPoint.Y - point.Y;

        if (m_gesture == Gesture::EventStep && std::abs(rise) < 4.0f)
        {
            return false;
        }

        m_gesture = Gesture::EventValue;

        auto const target = m_clip->Pattern->EventLanes[m_pressHit.Lane].Target;
        auto const raw = std::clamp(static_cast<double>(m_eventStartValue) + static_cast<double>(rise) * FullRange / ValueDragPixels, 0.0, FullRange);
        auto value = static_cast<uint32_t>(std::llround(raw));

        // A program is one of 128, kept scaled up from its 7 bits, so a drag moves it a number at a time.
        if (target == LaneTarget::Program)
        {
            value = ScaleUp(ScaleDown(value, 32, 7), 7, 32);
        }

        if (value == m_eventDragValue)
        {
            return false;
        }

        m_eventDragValue = value;
        return true;
    }

    std::optional<PatternEdit> PatternEditor::FinishEvents()
    {
        auto const gesture = m_gesture;
        m_gesture = Gesture::None;

        if (m_clip == nullptr)
        {
            return std::nullopt;
        }

        PatternEdit edit{};
        edit.After = *m_clip->Pattern;

        if (m_pressHit.Lane >= edit.After.EventLanes.size())
        {
            return std::nullopt;
        }

        auto& lane = edit.After.EventLanes[m_pressHit.Lane];

        if (gesture == Gesture::EventValue)
        {
            auto const step = FindEventStep(lane, m_pressHit.Step);

            if (step == nullptr || step->Value == m_eventDragValue)
            {
                return std::nullopt;
            }

            step->Value = m_eventDragValue;
            edit.Name = m_strings.UndoEventValue;
            return edit;
        }

        // Draw only ever turns a step on, and Erase only ever turns one off, so a click to look at
        // a step never takes it away. Select changes nothing.
        auto const turnOn = m_tool == PatternTool::Draw && !m_pressedOn;
        auto const turnOff = m_tool == PatternTool::Erase && m_pressedOn;

        if (!turnOn && !turnOff)
        {
            return std::nullopt;
        }

        SetEventStepOn(lane, m_pressHit.Step, turnOn, DefaultEventValue(lane.Target));
        edit.Name = m_strings.UndoEventSteps;
        return edit;
    }
}
