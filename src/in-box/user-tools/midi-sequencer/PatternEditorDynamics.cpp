// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Dynamics in the pattern editor (design section 40): a ghost step drawn faint with a dashed edge
// and an accent drawn bold with an amber edge; the accent row under a drum pattern's lanes, whose
// marks make every lane louder on that step; Fill and Not fill badges; and the velocity strip under
// the steps, where a drag across draws the selected lane's velocities.

#include "pch.h"
#include "PatternEditor.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternTiming.h"

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;

namespace midisequencer
{
    namespace
    {
        // The same as the melodic accent row.
        constexpr Color AccentColor = FromRgb(0xE0B23C);

        constexpr float StripHeight = 88.0f;
        constexpr float StripPad = 10.0f;
        constexpr float Radius = 3.0f;
    }

    _Use_decl_annotations_
    void PatternEditor::DrawStepBody(canvas::CanvasDrawingSession const& ds, float x, float y, float w, float h, PatternStep const& step, float barTop)
    {
        auto const& colors = *m_palette;
        auto const level = LevelOf(step);
        auto const ghost = level == StepLevel::Ghost;

        // Bar height is velocity. The light theme's roll background is nearly transparent, so the
        // step's color is mixed with white there.
        auto const base = colors.Light ? FromRgb(0xFFFFFF) : colors.RollBackground;

        ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, Mix(m_color, ghost ? 0.16 : 0.42, base));

        {
            auto layer = ds.CreateLayer(1.0f, Rect{ x, barTop, w, y + h - barTop });
            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, Mix(m_color, ghost ? 0.4 : 0.85, base));
            layer.Close();
        }

        if (ghost)
        {
            canvasGeometry::CanvasStrokeStyle dashed{};
            dashed.CustomDashStyle({ 3.0f, 2.0f });
            ds.DrawRoundedRectangle(Rect{ x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f }, Radius, Radius, WithAlpha(m_color, 0.85), 1.0f, dashed);
        }
        else if (level == StepLevel::Accent)
        {
            ds.DrawRoundedRectangle(x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, Radius, Radius, AccentColor, 2.5f);
            ds.FillRoundedRectangle(x + w / 2.0f - 5.0f, y + 3.0f, 10.0f, 3.0f, 1.5f, 1.5f, AccentColor);
        }
        else
        {
            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, WithAlpha(m_color, 0.9), 1.0f);
        }
    }

    _Use_decl_annotations_
    winrt::hstring PatternEditor::FillBadge(PatternStep const& step) const
    {
        return step.Condition == StepCondition::Fill ? m_strings.BadgeFill : m_strings.BadgeNotFill;
    }

    _Use_decl_annotations_
    void PatternEditor::DrawAccentRow(canvas::CanvasDrawingSession const& ds, float top, uint64_t global)
    {
        if (m_clip == nullptr || Melodic() || top > GridBottom() || top + SmallRowHeight < GridTop())
        {
            return;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const stepCount = std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps);
        auto const playing = global == UINT64_MAX ? -1 : static_cast<int32_t>(global % stepCount);

        DrawLaneHeader(ds, top, SmallRowHeight, AccentColor, std::wstring{ m_strings.AccentRow }, {}, nullptr);

        auto cells = CellsLayer(ds);

        for (uint16_t column = 0; column < m_columns; ++column)
        {
            if (column >= stepCount)
            {
                DrawCell(ds, ColumnX(column), top, m_cellWidth, SmallRowHeight, nullptr, true, false, false, {});
            }
            else
            {
                DrawFlagCell(ds, ColumnX(column), top, m_cellWidth, SmallRowHeight, AccentRowHas(pattern, column), AccentColor, false, playing == column);
            }
        }

        cells.Close();
    }

    _Use_decl_annotations_
    PatternHit PatternEditor::AccentRowHit(Point point) const noexcept
    {
        PatternHit hit{};

        if (m_clip == nullptr || point.X < LaneHeaderWidth - CellGap / 2.0f)
        {
            return hit;
        }

        auto const stepCount = std::min<uint16_t>(m_columns, std::clamp<uint16_t>(m_clip->Pattern->StepCount, 1, MaximumPatternSteps));

        for (uint16_t column = 0; column < stepCount; ++column)
        {
            auto const x = ColumnX(column);
            auto const next = column + 1 < m_columns ? ColumnX(static_cast<uint16_t>(column + 1)) : x + m_cellWidth + CellGap;

            if (point.X >= x - CellGap / 2.0f && point.X < next - CellGap / 2.0f)
            {
                hit.Target = PatternTarget::AccentRow;
                hit.Step = column;
                return hit;
            }
        }

        return hit;
    }

    _Use_decl_annotations_
    uint16_t PatternEditor::PatternStepAt(size_t lane, uint16_t step) const noexcept
    {
        if (m_clip == nullptr || lane >= m_clip->Pattern->Lanes.size())
        {
            return step;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const tick = static_cast<int64_t>(step) * LaneStepTicks(pattern, pattern.Lanes[lane]);
        auto const at = tick / std::max<int64_t>(1, pattern.StepTicks);
        return static_cast<uint16_t>(std::clamp<int64_t>(at, 0, std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps) - 1));
    }

    float PatternEditor::VelocityStripHeight() const noexcept
    {
        return m_showVelocity && m_clip != nullptr ? StripHeight : 0.0f;
    }

    float PatternEditor::VelocityStripTop() const noexcept
    {
        return std::max(GridTop(), m_height - FooterHeight - VelocityStripHeight());
    }

    size_t PatternEditor::StripLane() const noexcept
    {
        if (m_clip == nullptr || m_clip->Pattern->Lanes.empty())
        {
            return SIZE_MAX;
        }

        return !Melodic() && HasSelection() ? m_selectedLane : 0;
    }

    _Use_decl_annotations_
    void PatternEditor::DrawVelocityStrip(canvas::CanvasDrawingSession const& ds)
    {
        auto const height = VelocityStripHeight();
        auto const laneIndex = m_gesture == Gesture::DrawVelocity ? m_stripLane : StripLane();

        if (height <= 0.0f || laneIndex >= m_clip->Pattern->Lanes.size())
        {
            return;
        }

        auto const& colors = *m_palette;
        auto const& pattern = *m_clip->Pattern;
        auto const& lane = pattern.Lanes[laneIndex];
        auto const top = VelocityStripTop();
        auto const barsTop = top + StripPad;
        auto const barsBottom = top + height - StripPad;
        auto const base = colors.Light ? FromRgb(0xFFFFFF) : colors.RollBackground;

        ds.FillRectangle(0, top, m_width, height, colors.RollBackground);
        ds.FillRectangle(0, top, m_width, 1.0f, colors.Divider);

        if (m_strings.VelocityTitle)
        {
            ds.DrawText(winrt::hstring{ m_strings.VelocityTitle(lane) }, 16.0f, top + 8.0f, LaneHeaderWidth - 28.0f, 18.0f, colors.Text2, m_laneTitle);
        }

        ds.DrawText(m_strings.VelocityHint, 16.0f, top + 28.0f, LaneHeaderWidth - 28.0f, 16.0f, colors.Text3, m_laneSub);

        auto const left = LaneHeaderWidth - 6.0f;
        auto layer = ds.CreateLayer(1.0f, Rect{ left, top, std::max(0.0f, m_width - left), height });
        auto const count = LaneStepCount(pattern, lane);

        for (uint16_t index = 0; index < count; ++index)
        {
            auto const x = StepLeft(laneIndex, index);
            auto const w = StepWidth(laneIndex, index);

            if (x > m_width)
            {
                break;
            }

            ds.FillRoundedRectangle(x, barsTop, w, barsBottom - barsTop, 2.0f, 2.0f, colors.EmptySlotFill);

            auto const step = FindStep(lane, index);

            if (step != nullptr)
            {
                auto velocity = step->Velocity;

                for (auto const& [drawn, value] : m_drawnVelocities)
                {
                    if (drawn == index && m_gesture == Gesture::DrawVelocity)
                    {
                        velocity = value;
                    }
                }

                auto const level = LevelOf(*step);
                auto const bar = std::max(2.0f, (barsBottom - barsTop) * static_cast<float>(velocity) / 65535.0f);
                ds.FillRoundedRectangle(x, barsBottom - bar, w, bar, 2.0f, 2.0f, Mix(m_color, level == StepLevel::Ghost ? 0.4 : 0.85, base));

                if (level == StepLevel::Accent)
                {
                    ds.DrawRoundedRectangle(x + 0.75f, barsBottom - bar + 0.75f, w - 1.5f, bar - 1.5f, 2.0f, 2.0f, AccentColor, 1.5f);
                }
            }

            if (m_selectedLane == laneIndex && m_selectedStep == index && HasSelection())
            {
                ds.DrawRoundedRectangle(x - 1.0f, barsTop - 1.0f, w + 2.0f, barsBottom - barsTop + 2.0f, 3.0f, 3.0f, colors.Accent, 1.5f);
            }
        }

        layer.Close();
    }

    _Use_decl_annotations_
    bool PatternEditor::CanDrawVelocityAt(Point point) const noexcept
    {
        if (!m_clip) { return false; }
        auto const top = VelocityStripTop();
        return VelocityStripHeight() > 0.0f && point.Y >= top && point.Y < top + VelocityStripHeight() &&
            point.X >= LaneHeaderWidth - CellGap / 2.0f && StripLane() != SIZE_MAX;
    }

    _Use_decl_annotations_
    std::optional<bool> PatternEditor::PressDynamics(Point point, PatternHit const& hit, bool rightButton)
    {
        if (m_clip == nullptr)
        {
            return std::nullopt;
        }

        auto const stripTop = VelocityStripTop();

        if (VelocityStripHeight() > 0.0f && point.Y >= stripTop && point.Y < stripTop + VelocityStripHeight())
        {
            auto const lane = StripLane();

            if (rightButton || !CanDrawVelocityAt(point))
            {
                return false;
            }

            m_gesture = Gesture::DrawVelocity;
            m_stripLane = lane;
            m_drawnVelocities.clear();
            m_lastDraw = point;
            MoveVelocityDraw(point);
            return true;
        }

        if (hit.Target == PatternTarget::AccentRow)
        {
            if (rightButton)
            {
                return false;
            }

            m_pressHit = hit;
            m_pressPoint = point;
            m_gesture = Gesture::AccentRow;
            return true;
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool PatternEditor::MoveVelocityDraw(Point point)
    {
        if (m_clip == nullptr || m_stripLane >= m_clip->Pattern->Lanes.size())
        {
            return false;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const& lane = pattern.Lanes[m_stripLane];
        auto const top = VelocityStripTop() + StripPad;
        auto const bottom = VelocityStripTop() + VelocityStripHeight() - StripPad;
        auto const from = m_lastDraw;
        m_lastDraw = point;

        auto const valueAt = [top, bottom](float y)
        {
            auto const fraction = std::clamp((bottom - y) / std::max(1.0f, bottom - top), 0.0f, 1.0f);
            return static_cast<uint16_t>(std::clamp(std::lround(fraction * 65535.0f), 1L, 65535L));
        };

        // Every step the pointer went past since the last move, so a quick drag misses none.
        auto const low = std::min(from.X, point.X);
        auto const high = std::max(from.X, point.X);
        auto changed = false;

        for (uint16_t index = 0; index < LaneStepCount(pattern, lane); ++index)
        {
            auto const x = StepLeft(m_stripLane, index);
            auto const w = StepWidth(m_stripLane, index);
            auto const middle = x + w / 2.0f;
            auto const under = point.X >= x - CellGap / 2.0f && point.X < x + w + CellGap / 2.0f;

            if ((!under && (middle < low || middle > high)) || FindStep(lane, index) == nullptr)
            {
                continue;
            }

            auto const y = under || high - low < 1.0f ? point.Y : from.Y + (point.Y - from.Y) * (middle - from.X) / (point.X - from.X);
            auto const value = valueAt(y);

            auto const found = std::find_if(m_drawnVelocities.begin(), m_drawnVelocities.end(), [index](auto const& drawn) { return drawn.first == index; });

            if (found != m_drawnVelocities.end())
            {
                found->second = value;
            }
            else
            {
                m_drawnVelocities.emplace_back(index, value);
            }

            changed = true;
        }

        return changed;
    }

    std::optional<PatternEdit> PatternEditor::FinishDynamics()
    {
        auto const gesture = m_gesture;
        m_gesture = Gesture::None;

        auto drawn = std::move(m_drawnVelocities);
        m_drawnVelocities.clear();

        if (m_clip == nullptr)
        {
            return std::nullopt;
        }

        PatternEdit edit{};
        edit.After = *m_clip->Pattern;

        if (gesture == Gesture::AccentRow)
        {
            if (!ToggleAccentRow(edit.After, m_pressHit.Step))
            {
                return std::nullopt;
            }

            edit.Name = m_strings.UndoAccentRow;
            return edit;
        }

        if (!SetLaneVelocities(edit.After, m_stripLane, drawn))
        {
            return std::nullopt;
        }

        edit.Name = m_strings.UndoDrawVelocity;
        return edit;
    }
}
