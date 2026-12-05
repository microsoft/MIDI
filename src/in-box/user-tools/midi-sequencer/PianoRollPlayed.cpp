// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The piano roll's "as played" outlines (December 4): where each note of a clip that follows the
// song's key really plays, when that's a different note from the one written.

#include "pch.h"
#include "PianoRoll.h"

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;

namespace midisequencer
{
    bool PianoRoll::ShowsPlayed() const noexcept
    {
        // Hidden while notes are dragged, drawn or previewed: they'd show where the notes were.
        return m_clip != nullptr && !m_played.empty() && !m_hasPreview &&
            m_gesture != Gesture::Move && m_gesture != Gesture::Resize && m_gesture != Gesture::ResizeStart &&
            m_gesture != Gesture::Draw && m_gesture != Gesture::Erase;
    }

    _Use_decl_annotations_
    std::optional<PianoRoll::PlayedNote> PianoRoll::PlayedNoteAt(Point point) const noexcept
    {
        if (!ShowsPlayed() || !IsInNotesArea(point))
        {
            return std::nullopt;
        }

        auto const tick = TickAtX(point.X);
        auto const row = NoteAtY(point.Y);

        for (auto const& played : m_played)
        {
            if (tick >= static_cast<double>(played.Tick) && tick <= static_cast<double>(played.Tick + std::max<int64_t>(1, played.Length)) &&
                (row == played.Written || row == played.Number))
            {
                return played;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void PianoRoll::DrawPlayed(canvas::CanvasDrawingSession const& ds)
    {
        if (!ShowsPlayed())
        {
            return;
        }

        auto const visibleFrom = TickAtX(RollLeft());
        auto const visibleTo = TickAtX(m_width);
        auto const light = m_palette != nullptr && m_palette->Light;
        auto const h = std::max(3.0f, static_cast<float>(m_rowHeight) - 2.0f);

        for (auto const& played : m_played)
        {
            if (static_cast<double>(played.Tick) > visibleTo || static_cast<double>(played.Tick + played.Length) < visibleFrom)
            {
                continue;
            }

            auto const x = static_cast<float>(XAtTick(static_cast<double>(played.Tick))) + 0.5f;
            auto const w = std::max(3.0f, static_cast<float>(static_cast<double>(played.Length) * m_pixelsPerTick) - 1.0f);
            auto const y = static_cast<float>(YAtNote(played.Number)) + 1.0f;
            auto const writtenY = static_cast<float>(YAtNote(played.Written)) + 1.0f;

            // A thin line from the written note to where it plays, at the note's start.
            auto const lineX = x + std::min(3.0f, w / 2.0f);
            auto const from = played.Number > played.Written ? writtenY : writtenY + h;
            auto const to = played.Number > played.Written ? y + h : y;
            ds.DrawLine(lineX, from, lineX, to, WithAlpha(m_color, light ? 0.55 : 0.60), 1.0f);

            if (y > RollBottom() || y + h < RollTop())
            {
                continue;
            }

            // The outline in the clip's own color, plainly not a note that can be picked.
            ds.FillRoundedRectangle(x, y, w, h, 2.0f, 2.0f, WithAlpha(m_color, light ? 0.10 : 0.12));
            ds.DrawRoundedRectangle(x, y, w, h, 2.0f, 2.0f, WithAlpha(m_color, light ? 0.80 : 0.85), 1.2f);
        }
    }

    _Use_decl_annotations_
    void PianoRoll::DrawPlayedLabel(canvas::CanvasDrawingSession const& ds)
    {
        if (!ShowsPlayed() || !m_playedLabelNote.has_value() || m_playedLabel.empty() || m_palette == nullptr)
        {
            return;
        }

        auto const& colors = *m_palette;
        auto const& note = *m_playedLabelNote;

        canvasText::CanvasTextLayout layout{ ds, m_playedLabel, m_rulerText, 600.0f, 20.0f };
        auto const bounds = layout.LayoutBounds();
        auto const w = static_cast<float>(bounds.Width) + 12.0f;
        auto const h = 18.0f;

        // Above the played outline, kept inside the notes area.
        auto x = static_cast<float>(XAtTick(static_cast<double>(note.Tick)));
        auto y = static_cast<float>(YAtNote(note.Number)) - h - 3.0f;

        if (y < RollTop() + 2.0f)
        {
            y = static_cast<float>(YAtNote(note.Number) + m_rowHeight) + 3.0f;
        }

        x = std::clamp(x, RollLeft() + 2.0f, std::max(RollLeft() + 2.0f, m_width - w - 2.0f));
        y = std::clamp(y, RollTop() + 2.0f, std::max(RollTop() + 2.0f, RollBottom() - h - 2.0f));

        ds.FillRoundedRectangle(x, y, w, h, 4.0f, 4.0f, colors.RollBackground);
        ds.DrawRoundedRectangle(x, y, w, h, 4.0f, 4.0f, WithAlpha(m_color, 0.85), 1.0f);
        ds.DrawText(m_playedLabel, x + 6.0f, y, w - 8.0f, h, colors.Text, m_rulerText);
    }
}
