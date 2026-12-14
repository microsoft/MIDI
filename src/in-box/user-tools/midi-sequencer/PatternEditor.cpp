// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MiddleC.h"
#include "PatternEditor.h"
#include "ClipEditorTabs.h"
#include "NoteSpelling.h"
#include "SequencePatternTiming.h"

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t TextFont[] = L"Segoe UI Variable Text";

        // The accent and slide rows, as the comp draws them.
        constexpr Color AccentColor = FromRgb(0xE0B23C);
        constexpr Color SlideColor = FromRgb(0x9C8CFF);

        // A drag this far up or down goes from silent to full velocity.
        constexpr float VelocityDragPixels = 120.0f;

        canvasText::CanvasTextFormat MakeFormat(
            float size,
            uint16_t weight,
            canvasText::CanvasHorizontalAlignment horizontal = canvasText::CanvasHorizontalAlignment::Left,
            canvasText::CanvasVerticalAlignment vertical = canvasText::CanvasVerticalAlignment::Center)
        {
            canvasText::CanvasTextFormat format{};
            format.FontFamily(TextFont);
            format.FontSize(size);
            format.FontWeight(winrt::Windows::UI::Text::FontWeight{ weight });
            format.WordWrapping(canvasText::CanvasWordWrapping::NoWrap);
            format.TrimmingGranularity(canvasText::CanvasTextTrimmingGranularity::Character);
            format.TrimmingSign(canvasText::CanvasTrimmingSign::Ellipsis);
            format.HorizontalAlignment(horizontal);
            format.VerticalAlignment(vertical);
            return format;
        }

        // "E1", with C3 = 60 like the rest of the family. The number is in the inspector.
        std::wstring ShortNoteName(uint8_t number)
        {
            return std::format(L"{}{}", PlainNoteName(number % 12), midiapp::middlec::NoteOctave(number));
        }
    }

    void PatternEditor::EnsureFormats()
    {
        if (m_titleText != nullptr)
        {
            return;
        }

        using canvasText::CanvasHorizontalAlignment;
        using canvasText::CanvasVerticalAlignment;

        m_titleText = MakeFormat(12.0f, 600);
        m_numberText = MakeFormat(10.0f, 400, CanvasHorizontalAlignment::Center);
        m_laneTitle = MakeFormat(12.0f, 600);
        m_laneSub = MakeFormat(10.5f, 400);
        m_badgeText = MakeFormat(9.0f, 600, CanvasHorizontalAlignment::Left, CanvasVerticalAlignment::Top);
        m_badgeRight = MakeFormat(9.0f, 600, CanvasHorizontalAlignment::Right, CanvasVerticalAlignment::Top);
        m_letterText = MakeFormat(10.0f, 600, CanvasHorizontalAlignment::Center);
        m_footerText = MakeFormat(11.0f, 400);
        m_footerCenter = MakeFormat(11.0f, 400, CanvasHorizontalAlignment::Center);
        m_footerRightText = MakeFormat(11.0f, 400, CanvasHorizontalAlignment::Right);
        m_centerText = MakeFormat(12.0f, 400, CanvasHorizontalAlignment::Center);
    }

    _Use_decl_annotations_
    void PatternEditor::SetClip(Clip const* clip, Color color)
    {
        // Compared by id: the pointer can be left dangling when the clip list grows.
        auto const changed = clip == nullptr || clip->Id != m_clipId;
        ClipEditorView selectedEvent{};
        selectedEvent.PatternPicked = PatternPick::EventLane;
        selectedEvent.PatternLaneId = SelectedEventLaneId();
        selectedEvent.Step = m_selectedEventStep;

        m_clip = clip != nullptr && clip->Pattern.has_value() ? clip : nullptr;
        m_clipId = m_clip != nullptr ? m_clip->Id : std::wstring{};
        m_color = color;

        if (changed)
        {
            m_selectedLane = SIZE_MAX;
            m_selectedEventLane = SIZE_MAX;
            m_gesture = Gesture::None;
            m_scrollY = 0;
            m_scrollX = 0;
            m_playTick = -1;
        }

        if (m_clip != nullptr && m_selectedLane != SIZE_MAX && m_selectedLane >= m_clip->Pattern->Lanes.size())
        {
            m_selectedLane = SIZE_MAX;
        }

        m_selectedEventLane = !changed && m_clip != nullptr ?
            FindSavedPatternPick(*m_clip->Pattern, selectedEvent).Lane : SIZE_MAX;
        m_eventLaneIds.clear();
        if (m_clip != nullptr)
        {
            for (auto const& lane : m_clip->Pattern->EventLanes) { m_eventLaneIds.push_back(lane.Id); }
        }
    }

    _Use_decl_annotations_
    void PatternEditor::SetFooter(std::wstring left, std::wstring middle, std::wstring right)
    {
        m_footerLeft = std::move(left);
        m_footerMiddle = std::move(middle);
        m_footerRight = std::move(right);
    }

    _Use_decl_annotations_
    void PatternEditor::SetPlayhead(int64_t tick, uint64_t pass) noexcept
    {
        m_playTick = tick;
        m_playPass = pass;
    }

    bool PatternEditor::Melodic() const noexcept
    {
        return m_clip != nullptr && m_clip->Pattern->Mode == PatternMode::Melodic;
    }

    uint16_t PatternEditor::Columns() const noexcept
    {
        if (m_clip == nullptr)
        {
            return 16;
        }

        auto const& pattern = *m_clip->Pattern;
        auto columns = std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps);

        for (auto const& lane : pattern.Lanes)
        {
            // A lane with a step size of its own takes as many of the pattern's columns as its
            // steps last.
            auto const own = std::ceil(static_cast<double>(LaneStepCount(pattern, lane)) * LaneColumns(lane) - 0.001);
            columns = std::max(columns, static_cast<uint16_t>(std::clamp(own, 1.0, 256.0)));
        }

        for (auto const& lane : pattern.EventLanes)
        {
            auto const own = std::ceil(static_cast<double>(LaneStepCount(pattern, lane)) * EventLaneColumns(lane) - 0.001);
            columns = std::max(columns, static_cast<uint16_t>(std::clamp(own, 1.0, 256.0)));
        }

        return columns;
    }

    size_t PatternEditor::RowCount() const noexcept
    {
        if (m_clip == nullptr)
        {
            return 0;
        }

        // The note rows, then a row for each event lane and the row that adds one.
        return BaseRowCount() + EventLaneCount() + 1;
    }

    _Use_decl_annotations_
    float PatternEditor::RowHeight(size_t row) const noexcept
    {
        if (m_clip == nullptr)
        {
            return LaneHeight;
        }

        if (row >= BaseRowCount())
        {
            return row < BaseRowCount() + EventLaneCount() ? LaneHeight : SmallRowHeight;
        }

        if (Melodic())
        {
            return row == 0 ? LaneHeight : SmallRowHeight;
        }

        return row < m_clip->Pattern->Lanes.size() ? LaneHeight : SmallRowHeight;
    }

    _Use_decl_annotations_
    float PatternEditor::RowTop(size_t row) const noexcept
    {
        auto top = GridTop() + 8.0f - m_scrollY;

        for (size_t i = 0; i < row; ++i)
        {
            top += RowHeight(i) + RowGap;
        }

        return top;
    }

    float PatternEditor::ContentHeight() const noexcept
    {
        auto height = 16.0f;

        for (size_t i = 0; i < RowCount(); ++i)
        {
            height += RowHeight(i) + RowGap;
        }

        return height;
    }

    void PatternEditor::ComputeColumns() noexcept
    {
        m_columns = Columns();

        auto const count = static_cast<float>(m_columns);
        auto const groups = static_cast<float>((m_columns + 3) / 4);
        auto const gaps = (count - 1.0f) * CellGap + std::max(0.0f, groups - 1.0f) * (GroupGap - CellGap);
        auto const available = m_width - LaneHeaderWidth - 14.0f;

        m_cellWidth = std::clamp((available - gaps) / count, 10.0f, 56.0f);
    }

    _Use_decl_annotations_
    float PatternEditor::ColumnX(uint16_t column) const noexcept
    {
        return LaneHeaderWidth - m_scrollX + static_cast<float>(column) * (m_cellWidth + CellGap) + static_cast<float>(column / 4) * (GroupGap - CellGap);
    }

    float PatternEditor::ContentWidth() const noexcept
    {
        // Cells shrink to fit the width until they reach their smallest. Past that, the grid
        // scrolls across.
        return ColumnX(static_cast<uint16_t>(m_columns - 1)) + m_scrollX + m_cellWidth + 14.0f;
    }

    void PatternEditor::ClampScroll() noexcept
    {
        auto const visible = GridBottom() - GridTop();
        m_scrollY = std::clamp(m_scrollY, 0.0f, std::max(0.0f, ContentHeight() - visible));
        m_scrollX = std::clamp(m_scrollX, 0.0f, std::max(0.0f, ContentWidth() - m_width));
    }

    PatternScroll PatternEditor::Across() const noexcept
    {
        return PatternScroll{ m_scrollX, std::max(0.0f, ContentWidth() - m_width), std::max(1.0f, m_width - LaneHeaderWidth) };
    }

    PatternScroll PatternEditor::Down() const noexcept
    {
        auto const visible = std::max(1.0f, GridBottom() - GridTop());
        return PatternScroll{ m_scrollY, std::max(0.0f, ContentHeight() - visible), visible };
    }

    _Use_decl_annotations_
    bool PatternEditor::ScrollTo(float x, float y) noexcept
    {
        auto const before = std::make_pair(m_scrollX, m_scrollY);
        m_scrollX = x;
        m_scrollY = y;
        ClampScroll();
        return before != std::make_pair(m_scrollX, m_scrollY);
    }

    _Use_decl_annotations_
    void PatternEditor::EnsureVisible(size_t row) noexcept
    {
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

        // The selected step too, when the grid is wider than the editor.
        if (HasSelection())
        {
            auto const left = StepLeft(m_selectedLane, m_selectedStep);
            auto const right = left + StepWidth(m_selectedLane, m_selectedStep);

            if (left < LaneHeaderWidth)
            {
                m_scrollX -= LaneHeaderWidth - left + 4.0f;
            }
            else if (right > m_width - 14.0f)
            {
                m_scrollX += right - (m_width - 14.0f) + 4.0f;
            }
        }

        ClampScroll();
    }

    uint64_t PatternEditor::PlayingGlobalStep() const noexcept
    {
        if (m_clip == nullptr || m_playTick < 0)
        {
            return UINT64_MAX;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const stepCount = static_cast<uint64_t>(std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps));
        auto const local = static_cast<uint64_t>(m_playTick / std::max<int64_t>(1, pattern.StepTicks));

        return m_playPass * stepCount + std::min(local, stepCount - 1);
    }

    bool PatternEditor::HasSelection() const noexcept
    {
        return m_clip != nullptr && m_selectedLane < m_clip->Pattern->Lanes.size();
    }

    _Use_decl_annotations_
    void PatternEditor::Select(size_t lane, uint16_t step) noexcept
    {
        m_selectedLane = lane;
        m_selectedStep = step;
        m_selectedEventLane = SIZE_MAX;

        // A melodic step turned on next gets the note of the one picked.
        if (Melodic() && lane < m_clip->Pattern->Lanes.size())
        {
            if (auto const existing = FindStep(m_clip->Pattern->Lanes[lane], step); existing != nullptr)
            {
                m_nextNote = existing->Note;
            }
        }
    }

    _Use_decl_annotations_
    bool PatternEditor::MoveSelection(int32_t steps, int32_t lanes) noexcept
    {
        if (!HasSelection())
        {
            return false;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const lane = static_cast<size_t>(std::clamp<int64_t>(static_cast<int64_t>(m_selectedLane) + lanes, 0, static_cast<int64_t>(pattern.Lanes.size()) - 1));
        auto const laneSteps = LaneStepCount(pattern, pattern.Lanes[lane]);
        auto const from = lane != m_selectedLane ? StepAtSameTime(m_selectedLane, lane, m_selectedStep) : m_selectedStep;
        auto const step = static_cast<uint16_t>(std::clamp<int32_t>(static_cast<int32_t>(from) + steps, 0, laneSteps - 1));

        if (lane == m_selectedLane && step == m_selectedStep)
        {
            return false;
        }

        Select(lane, step);
        EnsureVisible(Melodic() ? 0 : lane);
        return true;
    }

    // ---------------------------------------------------------------- drawing

    _Use_decl_annotations_
    void PatternEditor::Draw(canvas::CanvasDrawingSession const& ds, float width, float height)
    {
        m_width = width;
        m_height = height;

        if (m_palette == nullptr)
        {
            return;
        }

        EnsureFormats();

        auto const& colors = *m_palette;
        ds.FillRectangle(0, 0, width, height, colors.RollBackground);

        if (m_clip == nullptr)
        {
            return;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const melodic = Melodic();

        ComputeColumns();
        ClampScroll();

        auto const stepCount = std::clamp<uint16_t>(pattern.StepCount, 1, MaximumPatternSteps);
        auto const global = PlayingGlobalStep();

        // The title, and where it's playing.
        ds.DrawText(melodic ? m_strings.MelodicSteps : m_strings.DrumLanes, 16.0f, 0, LaneHeaderWidth, TitleHeight, colors.Text2, m_titleText);

        if (global != UINT64_MAX && m_strings.Playing)
        {
            ds.DrawText(winrt::hstring{ m_strings.Playing(global / stepCount + 1, global % stepCount + 1) },
                LaneHeaderWidth, 0, std::max(1.0f, width - LaneHeaderWidth - 14.0f), TitleHeight, colors.Text3, m_footerRightText);
        }

        // Step numbers. Steps past the clip's own length (in a longer lane) are dimmer. Steps
        // scrolled away to the left stay out of the lanes' names.
        {
            auto numbers = ds.CreateLayer(1.0f, Rect{ LaneHeaderWidth, TitleHeight, std::max(0.0f, width - LaneHeaderWidth), NumbersHeight });

            for (uint16_t column = 0; column < m_columns; ++column)
            {
                ds.DrawText(winrt::hstring{ std::to_wstring(column + 1) }, ColumnX(column), TitleHeight, m_cellWidth, NumbersHeight,
                    column < stepCount ? colors.Text3 : WithAlpha(colors.Text3, 0.45), m_numberText);
            }

            numbers.Close();
        }

        {
            auto layer = ds.CreateLayer(1.0f, Rect{ 0, GridTop(), width, std::max(0.0f, GridBottom() - GridTop()) });

            if (melodic && !pattern.Lanes.empty())
            {
                auto const& lane = pattern.Lanes.front();
                auto const laneSteps = LaneStepCount(pattern, lane);
                auto const playing = global == UINT64_MAX ? -1 : static_cast<int32_t>(global % laneSteps);
                auto const selectedStep = m_selectedLane == 0 ? static_cast<int32_t>(m_selectedStep) : -1;

                auto top = RowTop(0);
                DrawLaneHeader(ds, top, LaneHeight, m_color, std::wstring{ m_strings.NoteRow },
                    std::wstring{ m_playedLabels.empty() ? m_strings.NoteRowHint : m_strings.PlayedRowHint }, nullptr);

                auto cells = CellsLayer(ds);

                for (uint16_t column = 0; column < m_columns; ++column)
                {
                    auto const step = column < laneSteps ? FindStep(lane, column) : nullptr;
                    DrawCell(ds, ColumnX(column), top, m_cellWidth, LaneHeight, step, column >= laneSteps, selectedStep == column, playing == column,
                        step != nullptr ? ShortNoteName(step->Note) : std::wstring{});
                    if (auto const played = PlayedLabel(column); step && !played.empty())
                    {
                        ds.DrawText(winrt::hstring{ played }, ColumnX(column) + 3.0f, top + 16.0f, m_cellWidth - 5.0f,
                            14.0f, colors.Light ? FromRgb(0x1A1A1A) : Rgba(255, 255, 255), m_badgeText);
                    }
                }

                cells.Close();

                for (size_t row = 1; row <= 2; ++row)
                {
                    auto const color = row == 1 ? AccentColor : SlideColor;
                    top = RowTop(row);
                    DrawLaneHeader(ds, top, SmallRowHeight, color, std::wstring{ row == 1 ? m_strings.AccentRow : m_strings.SlideRow }, {}, nullptr);

                    auto flags = CellsLayer(ds);

                    for (uint16_t column = 0; column < m_columns; ++column)
                    {
                        auto const step = column < laneSteps ? FindStep(lane, column) : nullptr;
                        auto const on = step != nullptr && (row == 1 ? step->Accent : step->Slide);

                        if (column >= laneSteps)
                        {
                            DrawCell(ds, ColumnX(column), top, m_cellWidth, SmallRowHeight, nullptr, true, false, false, {});
                        }
                        else
                        {
                            DrawFlagCell(ds, ColumnX(column), top, m_cellWidth, SmallRowHeight, on, color, false, playing == column);
                        }
                    }

                    flags.Close();
                }
            }
            else
            {
                for (size_t i = 0; i < pattern.Lanes.size(); ++i)
                {
                    auto const top = RowTop(i);

                    if (top > GridBottom() || top + LaneHeight < GridTop())
                    {
                        continue;
                    }

                    auto const& lane = pattern.Lanes[i];
                    auto const laneSteps = LaneStepCount(pattern, lane);
                    auto const name = m_strings.LaneName ? m_strings.LaneName(lane) : lane.Name;
                    auto const detail = m_strings.LaneDetail ? m_strings.LaneDetail(lane, laneSteps) : std::wstring{};

                    DrawLaneHeader(ds, top, LaneHeight, m_color, name, detail, &lane);

                    // The lane being dragged, faded where it was.
                    if (m_gesture == Gesture::LaneMove && i == m_pressHit.Lane)
                    {
                        ds.FillRectangle(Rect{ 0, top, LaneHeaderWidth, LaneHeight }, WithAlpha(colors.RollBackground, 0.55));
                    }

                    auto const playing = global == UINT64_MAX ? -1 : static_cast<int32_t>(global % laneSteps);

                    if (LaneHasOwnStepSize(pattern, lane))
                    {
                        DrawOwnSizeLane(ds, i, top);
                        continue;
                    }

                    auto cells = CellsLayer(ds);

                    for (uint16_t column = 0; column < m_columns; ++column)
                    {
                        auto const step = column < laneSteps ? FindStep(lane, column) : nullptr;
                        auto const selected = m_selectedLane == i && m_selectedStep == column;
                        DrawCell(ds, ColumnX(column), top, m_cellWidth, LaneHeight, step, column >= laneSteps, selected, playing == column, {});
                    }

                    cells.Close();
                }

                // The accent row (PatternEditorDynamics.cpp), then Add a lane.
                DrawAccentRow(ds, RowTop(pattern.Lanes.size()), global);

                auto const addTop = RowTop(pattern.Lanes.size() + 1);

                if (pattern.Lanes.size() < MaximumPatternLanes)
                {
                    canvasGeometry::CanvasStrokeStyle dashed{};
                    dashed.CustomDashStyle({ 3.0f, 2.0f });

                    Rect const box{ 12.0f, addTop, LaneHeaderWidth - 24.0f, SmallRowHeight };
                    ds.DrawRoundedRectangle(box, 4.0f, 4.0f, colors.EmptySlotStroke, 1.0f, dashed);
                    ds.DrawText(winrt::hstring{ L"+  " + std::wstring{ m_strings.AddLane } }, box, colors.Text, m_centerText);
                }

                // Where a dragged lane would go, in the gap between two lanes.
                if (m_gesture == Gesture::LaneMove && m_dropBefore <= pattern.Lanes.size())
                {
                    auto const y = RowTop(m_dropBefore) - RowGap / 2.0f;
                    ds.FillRoundedRectangle(Rect{ 8.0f, y - 1.0f, std::max(0.0f, width - 16.0f), 2.0f }, 1.0f, 1.0f, colors.Accent);
                }
            }

            // The event lanes, and the row that adds one.
            DrawEventRows(ds);

            layer.Close();
        }

        // A nudge being dragged shows its value.
        DrawNudgeValue(ds);

        // The velocity strip, when it's shown.
        DrawVelocityStrip(ds);

        // The status line.
        auto const footerTop = height - FooterHeight;
        ds.FillRectangle(0, footerTop, width, 1.0f, colors.Divider);

        auto const usable = std::max(1.0f, width - 28.0f);
        ds.DrawText(winrt::hstring{ m_footerLeft }, 14.0f, footerTop + 1.0f, usable * 0.27f, FooterHeight - 1.0f, colors.Text3, m_footerText);
        ds.DrawText(winrt::hstring{ m_footerMiddle }, 14.0f + usable * 0.28f, footerTop + 1.0f, usable * 0.38f, FooterHeight - 1.0f, colors.Text3, m_footerCenter);
        ds.DrawText(winrt::hstring{ m_footerRight }, 14.0f + usable * 0.67f, footerTop + 1.0f, usable * 0.33f, FooterHeight - 1.0f, colors.Text3, m_footerRightText);
    }

    _Use_decl_annotations_
    void PatternEditor::DrawLaneHeader(
        canvas::CanvasDrawingSession const& ds,
        float top,
        float height,
        Color bar,
        std::wstring const& name,
        std::wstring const& detail,
        PatternLane const* lane)
    {
        auto const& colors = *m_palette;
        auto const left = 12.0f;
        auto const right = LaneHeaderWidth - 12.0f;

        ds.FillRoundedRectangle(left, top, right - left, height, 4.0f, 4.0f, colors.LauncherBackground);
        ds.DrawRoundedRectangle(left + 0.5f, top + 0.5f, right - left - 1.0f, height - 1.0f, 4.0f, 4.0f, colors.Divider, 1.0f);
        ds.FillRoundedRectangle(left + 5.0f, top + 6.0f, 3.0f, std::max(2.0f, height - 12.0f), 1.5f, 1.5f, bar);

        auto const textLeft = left + 15.0f;
        auto const textRight = lane != nullptr ? right - 90.0f : right - 8.0f;
        auto const textWidth = std::max(1.0f, textRight - textLeft);

        if (detail.empty())
        {
            ds.DrawText(winrt::hstring{ name }, textLeft, top, textWidth, height, colors.Text, m_laneTitle);
        }
        else
        {
            ds.DrawText(winrt::hstring{ name }, textLeft, top + 4.0f, textWidth, 18.0f, colors.Text, m_laneTitle);
            ds.DrawText(winrt::hstring{ detail }, textLeft, top + 22.0f, textWidth, 16.0f, colors.Text3, m_laneSub);
        }

        if (lane == nullptr)
        {
            return;
        }

        // The lane's push or pull, which a click changes.
        DrawLanePush(ds, top, height, *lane);

        // M and S, the way the track headers draw them.
        for (int32_t i = 0; i < 2; ++i)
        {
            auto const x = right - 46.0f + static_cast<float>(i) * 22.0f;
            auto const y = top + (height - 18.0f) / 2.0f;
            auto const on = i == 0 ? lane->Muted : lane->Soloed;
            auto const fill = on ? (i == 0 ? colors.Mute : colors.Solo) : colors.EmptySlotFill;

            ds.FillRoundedRectangle(x, y, 18.0f, 18.0f, 3.0f, 3.0f, fill);
            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, 17.0f, 17.0f, 3.0f, 3.0f, colors.StrokeStrong, 1.0f);
            ds.DrawText(i == 0 ? m_strings.MuteLetter : m_strings.SoloLetter, x, y, 18.0f, 18.0f, on ? FromRgb(0x1A1A1A) : colors.Text2, m_letterText);
        }
    }

    _Use_decl_annotations_
    void PatternEditor::DrawCell(
        canvas::CanvasDrawingSession const& ds,
        float x,
        float y,
        float w,
        float h,
        PatternStep const* step,
        bool pastEnd,
        bool selected,
        bool playing,
        std::wstring const& label)
    {
        auto const& colors = *m_palette;
        constexpr float Radius = 3.0f;

        if (pastEnd)
        {
            // Past this lane's end: hatched.
            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, WithAlpha(colors.EmptySlotFill, 0.5));

            {
                auto layer = ds.CreateLayer(1.0f, Rect{ x, y, w, h });

                for (auto d = -h; d < w; d += 7.0f)
                {
                    ds.DrawLine(x + d, y + h, x + d + h, y, WithAlpha(colors.EmptySlotStroke, 0.8), 1.0f);
                }

                layer.Close();
            }

            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, WithAlpha(colors.EmptySlotStroke, 0.6), 1.0f);
            return;
        }

        if (step == nullptr)
        {
            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, colors.EmptySlotFill);
            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, colors.EmptySlotStroke, 1.0f);
        }
        else
        {
            // Bar height is velocity. The light theme's roll background is nearly transparent, so
            // the step's color is mixed with white there.
            auto const velocity = m_gesture == Gesture::Velocity && selected ? m_dragVelocity : step->Velocity;
            auto const fraction = std::clamp(static_cast<float>(velocity) / 65535.0f, 0.04f, 1.0f);
            auto const barTop = y + h * (1.0f - fraction);

            // A ghost is faint and an accent bold (PatternEditorDynamics.cpp).
            DrawStepBody(ds, x, y, w, h, *step, barTop);

            auto const ink = colors.Light ? FromRgb(0x1A1A1A) : Rgba(255, 255, 255);

            // Top left: the note in a melodic pattern, or the chance.
            if (!label.empty())
            {
                ds.DrawText(winrt::hstring{ label }, x + 3.0f, y + 2.0f, std::max(1.0f, w - 5.0f), 14.0f, ink, m_badgeText);
            }
            else if (step->Chance < 100)
            {
                ds.DrawText(winrt::hstring{ std::format(L"{}%", step->Chance) }, x + 3.0f, y + 2.0f, std::max(1.0f, w - 5.0f), 12.0f, ink, m_badgeText);
            }

            // Top right: when it plays.
            if (step->Condition != StepCondition::Always)
            {
                winrt::hstring condition{};

                switch (step->Condition)
                {
                case StepCondition::Every: condition = winrt::hstring{ std::format(L"{}:{}", step->Of, step->Every) }; break;
                case StepCondition::FirstPass: condition = m_strings.BadgeFirst; break;
                case StepCondition::Fill:
                case StepCondition::NotFill: condition = FillBadge(*step); break;
                default: condition = m_strings.BadgeNotFirst; break;
                }

                ds.DrawText(condition, x + 2.0f, y + (label.empty() && step->Chance < 100 ? 13.0f : 2.0f), std::max(1.0f, w - 5.0f), 12.0f, ink, m_badgeRight);
            }

            // Along the bottom, ratchet repeats where they play; bottom left, grace hits; and a
            // mark where a nudge moves the step.
            DrawTimingMarks(ds, x, y, w, h, *step, selected, ink);

            // Bottom right: a small square when the step locks a controller value.
            if (step->LockCount > 0)
            {
                auto const lockY = y + h - (step->Ratchet > 1 ? 13.0f : 8.0f);
                ds.FillRectangle(x + w - 8.0f, lockY - 2.0f, 4.0f, 4.0f, ink);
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

    _Use_decl_annotations_
    void PatternEditor::DrawFlagCell(
        canvas::CanvasDrawingSession const& ds,
        float x,
        float y,
        float w,
        float h,
        bool on,
        Color color,
        bool selected,
        bool playing)
    {
        auto const& colors = *m_palette;
        constexpr float Radius = 3.0f;

        if (on)
        {
            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, Mix(color, 0.8, colors.RollBackground));
            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, WithAlpha(color, 0.9), 1.0f);
        }
        else
        {
            ds.FillRoundedRectangle(x, y, w, h, Radius, Radius, colors.EmptySlotFill);
            ds.DrawRoundedRectangle(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Radius, Radius, colors.EmptySlotStroke, 1.0f);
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
    PatternHit PatternEditor::HitTest(Point point) const noexcept
    {
        PatternHit hit{};

        if (m_clip == nullptr || point.Y < GridTop() || point.Y >= GridBottom())
        {
            return hit;
        }

        auto const& pattern = *m_clip->Pattern;
        auto const melodic = Melodic();
        auto const rows = RowCount();

        for (size_t row = 0; row < rows; ++row)
        {
            auto const top = RowTop(row);
            auto const height = RowHeight(row);

            if (point.Y < top || point.Y >= top + height)
            {
                continue;
            }

            // The event lanes, and the row that adds one (PatternEditorEvents.cpp).
            if (row >= BaseRowCount())
            {
                return EventRowHit(point, row - BaseRowCount());
            }

            if (!melodic && row == pattern.Lanes.size())
            {
                return AccentRowHit(point);
            }

            if (!melodic && row > pattern.Lanes.size())
            {
                if (point.X >= 12.0f && point.X < LaneHeaderWidth - 12.0f && pattern.Lanes.size() < MaximumPatternLanes)
                {
                    hit.Target = PatternTarget::AddLane;
                }

                return hit;
            }

            auto const lane = melodic ? size_t{ 0 } : row;

            if (lane >= pattern.Lanes.size())
            {
                return hit;
            }

            hit.Lane = lane;

            if (point.X < LaneHeaderWidth - 8.0f)
            {
                if (melodic || point.X < 12.0f)
                {
                    return hit;
                }

                auto const right = LaneHeaderWidth - 12.0f;
                auto const y = top + (height - 18.0f) / 2.0f;

                if (HitsLanePush(point, top, height))
                {
                    hit.Target = PatternTarget::LanePush;
                    return hit;
                }

                if (point.Y >= y && point.Y < y + 18.0f)
                {
                    if (point.X >= right - 46.0f && point.X < right - 28.0f)
                    {
                        hit.Target = PatternTarget::LaneMute;
                        return hit;
                    }

                    if (point.X >= right - 24.0f && point.X < right - 6.0f)
                    {
                        hit.Target = PatternTarget::LaneSolo;
                        return hit;
                    }
                }

                hit.Target = PatternTarget::LaneName;
                return hit;
            }

            auto const laneSteps = LaneStepCount(pattern, pattern.Lanes[lane]);

            // A step scrolled away under the lanes' names isn't there to click.
            if (point.X < LaneHeaderWidth - CellGap / 2.0f)
            {
                return hit;
            }

            // A lane with a step size of its own has cells sized by time.
            if (!melodic && LaneHasOwnStepSize(pattern, pattern.Lanes[lane]))
            {
                if (auto const step = OwnSizeStepAt(lane, point.X); step.has_value())
                {
                    hit.Step = *step;
                    hit.Target = PatternTarget::Step;
                }

                return hit;
            }

            for (uint16_t column = 0; column < m_columns; ++column)
            {
                auto const x = ColumnX(column);
                auto const next = column + 1 < m_columns ? ColumnX(static_cast<uint16_t>(column + 1)) : x + m_cellWidth + CellGap;

                if (point.X >= x - CellGap / 2.0f && point.X < next - CellGap / 2.0f)
                {
                    // Past the lane's end, nothing plays, so there's nothing to turn on.
                    if (column < laneSteps)
                    {
                        hit.Step = column;
                        hit.Target = !melodic || row == 0 ? PatternTarget::Step : row == 1 ? PatternTarget::Accent : PatternTarget::Slide;
                    }

                    return hit;
                }
            }

            return hit;
        }

        return hit;
    }

    _Use_decl_annotations_
    bool PatternEditor::PointerPressed(Point point, bool rightButton)
    {
        m_gesture = Gesture::None;
        m_dropBefore = SIZE_MAX;

        auto const hit = HitTest(point);

        // The accent row and the velocity strip (PatternEditorDynamics.cpp).
        if (auto const handled = PressDynamics(point, hit, rightButton); handled.has_value())
        {
            return *handled;
        }

        // An event lane's step or name (PatternEditorEvents.cpp).
        if (auto const handled = PressEvents(point, hit, rightButton); handled.has_value())
        {
            return *handled;
        }

        // A drum lane's name: let go where it was pressed, it's a click, and dragged up or down,
        // the lane moves.
        if (hit.Target == PatternTarget::LaneName && !rightButton && !Melodic())
        {
            m_pressHit = hit;
            m_pressPoint = point;
            m_gesture = Gesture::LanePress;
            return true;
        }

        if (hit.Target != PatternTarget::Step && hit.Target != PatternTarget::Accent && hit.Target != PatternTarget::Slide)
        {
            return false;
        }

        Select(hit.Lane, hit.Step);

        if (rightButton)
        {
            return true;
        }

        m_pressHit = hit;
        m_pressPoint = point;

        if (hit.Target == PatternTarget::Step)
        {
            auto const step = FindStep(m_clip->Pattern->Lanes[hit.Lane], hit.Step);
            m_gesture = Gesture::Step;
            m_startVelocity = step != nullptr ? step->Velocity : 0;
            m_dragVelocity = m_startVelocity;
            m_pressedOn = step != nullptr;
        }
        else
        {
            m_gesture = Gesture::Flag;
        }

        return true;
    }

    _Use_decl_annotations_
    bool PatternEditor::PointerMoved(Point point)
    {
        if (m_gesture == Gesture::Nudge)
        {
            return MoveNudge(point);
        }

        if (m_gesture == Gesture::DrawVelocity)
        {
            return MoveVelocityDraw(point);
        }

        if (m_gesture == Gesture::EventStep || m_gesture == Gesture::EventValue)
        {
            return MoveEvents(point);
        }

        if (m_gesture == Gesture::LanePress || m_gesture == Gesture::LaneMove)
        {
            if (m_clip == nullptr || (m_gesture == Gesture::LanePress && std::abs(point.Y - m_pressPoint.Y) < 4.0f))
            {
                return false;
            }

            m_gesture = Gesture::LaneMove;

            // Near the top or the bottom of the lanes, they scroll.
            if (point.Y < GridTop() + 12.0f)
            {
                m_scrollY -= 6.0f;
            }
            else if (point.Y > GridBottom() - 12.0f)
            {
                m_scrollY += 6.0f;
            }

            ClampScroll();

            auto const lanes = m_clip->Pattern->Lanes.size();
            m_dropBefore = lanes;

            for (size_t i = 0; i < lanes; ++i)
            {
                if (point.Y < RowTop(i) + RowHeight(i) / 2.0f)
                {
                    m_dropBefore = i;
                    break;
                }
            }

            return true;
        }

        if ((m_gesture != Gesture::Step && m_gesture != Gesture::Velocity) || !m_pressedOn || m_tool == PatternTool::Erase)
        {
            return false;
        }

        auto const rise = m_pressPoint.Y - point.Y;

        if (m_gesture == Gesture::Step && std::abs(rise) < 4.0f)
        {
            return false;
        }

        m_gesture = Gesture::Velocity;

        auto const value = static_cast<double>(m_startVelocity) + static_cast<double>(rise) * 65535.0 / VelocityDragPixels;
        m_dragVelocity = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 65535L));
        return true;
    }

    _Use_decl_annotations_
    std::optional<PatternEdit> PatternEditor::PointerReleased(Point)
    {
        if (m_gesture == Gesture::Nudge)
        {
            return FinishNudge();
        }

        if (m_gesture == Gesture::AccentRow || m_gesture == Gesture::DrawVelocity)
        {
            return FinishDynamics();
        }

        if (m_gesture == Gesture::EventStep || m_gesture == Gesture::EventValue)
        {
            return FinishEvents();
        }

        // A click on an event lane's name is let go of by the window, which opens the lane's menu.
        if (m_gesture == Gesture::EventLanePress)
        {
            m_gesture = Gesture::None;
            return std::nullopt;
        }

        auto const gesture = m_gesture;
        auto const dropBefore = m_dropBefore;
        m_gesture = Gesture::None;
        m_dropBefore = SIZE_MAX;

        if (gesture == Gesture::None || gesture == Gesture::LanePress || m_clip == nullptr)
        {
            return std::nullopt;
        }

        PatternEdit edit{};
        edit.After = *m_clip->Pattern;

        if (m_pressHit.Lane >= edit.After.Lanes.size())
        {
            return std::nullopt;
        }

        if (gesture == Gesture::LaneMove)
        {
            // The selected step stays on its lane, wherever that lane goes.
            auto const selectedId = m_selectedLane < edit.After.Lanes.size() ? edit.After.Lanes[m_selectedLane].Id : std::wstring{};

            if (!MovePatternLane(edit.After, m_pressHit.Lane, dropBefore))
            {
                return std::nullopt;
            }

            for (size_t i = 0; i < edit.After.Lanes.size() && !selectedId.empty(); ++i)
            {
                if (edit.After.Lanes[i].Id == selectedId)
                {
                    m_selectedLane = i;
                }
            }

            edit.Name = m_strings.UndoMoveLane;
            return edit;
        }

        auto& lane = edit.After.Lanes[m_pressHit.Lane];
        auto const note = edit.After.Mode == PatternMode::Melodic ? m_nextNote : lane.Note;

        switch (gesture)
        {
        case Gesture::Velocity:
        {
            auto const step = FindStep(lane, m_pressHit.Step);

            if (step == nullptr || step->Velocity == m_dragVelocity)
            {
                return std::nullopt;
            }

            step->Velocity = m_dragVelocity;
            edit.Name = m_strings.UndoVelocity;
            return edit;
        }

        case Gesture::Step:
        {
            // Draw only ever turns a step on, and Erase only ever turns one off, so a click to
            // look at a step never takes it away. Select changes nothing.
            auto const turnOn = m_tool == PatternTool::Draw && !m_pressedOn;
            auto const turnOff = m_tool == PatternTool::Erase && m_pressedOn;

            if (!turnOn && !turnOff)
            {
                return std::nullopt;
            }

            SetStepOn(lane, m_pressHit.Step, turnOn, note);
            edit.Name = m_strings.UndoSteps;
            return edit;
        }

        case Gesture::Flag:
        {
            if (m_tool == PatternTool::Select)
            {
                return std::nullopt;
            }

            // Erase takes the accent or the slide off a step that has it, and leaves the step.
            if (m_tool == PatternTool::Erase)
            {
                auto const existing = FindStep(lane, m_pressHit.Step);
                auto const accent = m_pressHit.Target == PatternTarget::Accent;

                if (existing == nullptr || !(accent ? existing->Accent : existing->Slide))
                {
                    return std::nullopt;
                }

                (accent ? existing->Accent : existing->Slide) = false;
                edit.Name = m_strings.UndoSteps;
                return edit;
            }

            auto const step = SetStepOn(lane, m_pressHit.Step, true, note);

            if (step == nullptr)
            {
                return std::nullopt;
            }

            if (m_pressHit.Target == PatternTarget::Accent)
            {
                step->Accent = !step->Accent;
            }
            else
            {
                step->Slide = !step->Slide;
            }

            edit.Name = m_strings.UndoSteps;
            return edit;
        }

        default:
            return std::nullopt;
        }
    }

    std::optional<size_t> PatternEditor::PressedLaneName() const noexcept
    {
        return m_gesture == Gesture::LanePress ? std::optional<size_t>{ m_pressHit.Lane } : std::nullopt;
    }

    _Use_decl_annotations_
    bool PatternEditor::Wheel(int32_t delta)
    {
        auto const before = m_scrollY;
        m_scrollY -= static_cast<float>(delta) * 0.5f;
        ClampScroll();
        return m_scrollY != before;
    }

    _Use_decl_annotations_
    bool PatternEditor::WheelAcross(int32_t delta)
    {
        auto const before = m_scrollX;
        m_scrollX += static_cast<float>(delta) * 0.5f;
        ClampScroll();
        return m_scrollX != before;
    }

    _Use_decl_annotations_
    canvas::CanvasActiveLayer PatternEditor::CellsLayer(canvas::CanvasDrawingSession const& ds) const
    {
        // A little to the left of the first step, so its outline isn't cut.
        auto const left = LaneHeaderWidth - 6.0f;
        return ds.CreateLayer(1.0f, Rect{ left, GridTop(), std::max(0.0f, m_width - left), std::max(0.0f, GridBottom() - GridTop()) });
    }
}
