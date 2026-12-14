// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MiddleC.h"
#include "PianoRoll.h"
#include "NoteSpelling.h"
#include "VelocityValues.h"
#include "NoteTools.h"
#include "PixelSnap.h"

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t TextFont[] = L"Segoe UI Variable Text";

        bool IsBlackKey(int32_t note) noexcept
        {
            switch (((note % 12) + 12) % 12)
            {
            case 1: case 3: case 6: case 8: case 10:
                return true;
            default:
                return false;
            }
        }

        bool NoteOrder(Note const& a, Note const& b) noexcept
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
        }

        canvasText::CanvasTextFormat MakeFormat(float size, uint16_t weight, canvasText::CanvasHorizontalAlignment horizontal = canvasText::CanvasHorizontalAlignment::Left)
        {
            canvasText::CanvasTextFormat format{};
            format.FontFamily(TextFont);
            format.FontSize(size);
            format.FontWeight(winrt::Windows::UI::Text::FontWeight{ weight });
            format.WordWrapping(canvasText::CanvasWordWrapping::NoWrap);
            format.TrimmingGranularity(canvasText::CanvasTextTrimmingGranularity::Character);
            format.TrimmingSign(canvasText::CanvasTrimmingSign::Ellipsis);
            format.HorizontalAlignment(horizontal);
            format.VerticalAlignment(canvasText::CanvasVerticalAlignment::Center);
            return format;
        }

        uint16_t VelocityAt(float y, float laneTop, float laneHeight) noexcept
        {
            auto const usable = std::max(1.0f, laneHeight - 8.0f);
            auto const fraction = 1.0f - std::clamp((y - laneTop - 4.0f) / usable, 0.0f, 1.0f);
            return static_cast<uint16_t>(std::lround(fraction * 65535.0f));
        }

        std::vector<Note> Sorted(std::vector<Note> notes)
        {
            std::sort(notes.begin(), notes.end(), NoteOrder);
            return notes;
        }
    }

    _Use_decl_annotations_
    std::wstring NoteLabel(uint8_t number)
    {
        return std::format(L"{}{} ({})", PlainNoteName(number % 12), midiapp::middlec::NoteOctave(number), number);
    }

    _Use_decl_annotations_
    std::wstring PositionLabel(std::vector<MeterChange> const& meter, int64_t tick)
    {
        auto const position = BarPositionAtTick(meter, std::max<int64_t>(0, tick));
        return std::format(L"{}.{}.{:03}", position.Bar, position.Beat, position.TicksIntoBeat);
    }

    _Use_decl_annotations_
    std::wstring LengthLabel(int64_t ticks)
    {
        auto const bar = TicksPerQuarterNote * 4;
        ticks = std::max<int64_t>(0, ticks);
        return std::format(L"{}.{}.{:03}", ticks / bar, (ticks % bar) / TicksPerQuarterNote, ticks % TicksPerQuarterNote);
    }

    _Use_decl_annotations_
    BarPosition PianoRoll::SongPosition(int64_t clipTick) const noexcept
    {
        static std::vector<MeterChange> const fallback{ MeterChange{} };
        return BarPositionAtTick(m_meter != nullptr && !m_meter->empty() ? *m_meter : fallback, m_songStart + clipTick);
    }

    int64_t PianoRoll::GridStep() const noexcept
    {
        // Sixteenths, or the beat when a meter's beat is shorter (a 32nd), so every beat and bar
        // falls on a step.
        int64_t step = TicksPerQuarterNote / 4;

        if (m_meter != nullptr)
        {
            for (auto const& change : *m_meter)
            {
                step = std::min(step, TicksPerBeat(change));
            }
        }

        return std::max<int64_t>(1, step);
    }

    void PianoRoll::EnsureFormats()
    {
        if (m_rulerText != nullptr)
        {
            return;
        }

        m_rulerText = MakeFormat(10.0f, 400);
        m_keyText = MakeFormat(9.0f, 400, canvasText::CanvasHorizontalAlignment::Right);
        m_laneTitle = MakeFormat(11.0f, 600);
        m_laneSub = MakeFormat(11.0f, 400);
        m_emptyText = MakeFormat(12.0f, 400, canvasText::CanvasHorizontalAlignment::Center);
        m_noteText = MakeFormat(9.0f, 600);
    }

    _Use_decl_annotations_
    void PianoRoll::SetClip(Clip const* clip, Color color)
    {
        // Compared by the id kept here: the old pointer can be left dangling when the sequence's
        // clip list grows, which is exactly when the window calls this again.
        auto const changed = clip == nullptr || clip->Id != m_clipId;

        m_clip = clip;
        m_clipId = clip != nullptr ? clip->Id : std::wstring{};
        m_color = color;

        if (changed)
        {
            m_selected.clear();
            m_gesture = Gesture::None;
            ClearPreview();
        }
    }

    _Use_decl_annotations_
    void PianoRoll::SetSelection(std::vector<Note> notes)
    {
        m_selected = Sorted(std::move(notes));
    }

    void PianoRoll::SelectAll()
    {
        if (m_clip != nullptr)
        {
            m_selected = Sorted(m_clip->Notes);
        }
    }

    _Use_decl_annotations_
    bool PianoRoll::IsSelected(Note const& note) const noexcept
    {
        auto range = std::equal_range(m_selected.begin(), m_selected.end(), note, NoteOrder);
        return std::find(range.first, range.second, note) != range.second;
    }

    _Use_decl_annotations_
    std::optional<uint16_t> PianoRoll::LineVelocity(int64_t tick) const noexcept
    {
        auto const from = TickAtX(m_pressPoint.X);
        auto const to = TickAtX(m_lastPoint.X);

        if (std::abs(to - from) < 1.0 || static_cast<double>(tick) < std::min(from, to) || static_cast<double>(tick) > std::max(from, to))
        {
            return std::nullopt;
        }

        auto const top = RollBottom() + 1.0f;
        auto const start = static_cast<double>(VelocityAt(m_pressPoint.Y, top, LaneHeight));
        auto const end = static_cast<double>(VelocityAt(m_lastPoint.Y, top, LaneHeight));
        auto const along = (static_cast<double>(tick) - from) / (to - from);
        return static_cast<uint16_t>(std::clamp(std::lround(start + (end - start) * along), 512L, 65535L));
    }

    _Use_decl_annotations_
    void PianoRoll::SetPreview(std::vector<Note> removed, std::vector<Note> added)
    {
        m_previewRemoved = Sorted(std::move(removed));
        m_previewAdded = std::move(added);
        m_hasPreview = true;
    }

    void PianoRoll::ClearPreview() noexcept
    {
        m_previewRemoved.clear();
        m_previewAdded.clear();
        m_hasPreview = false;
    }

    _Use_decl_annotations_
    bool PianoRoll::IsHiddenByPreview(Note const& note) const noexcept
    {
        // Notes an Erase drag has passed over are gone until it's let go.
        if (m_gesture == Gesture::Erase && std::find(m_gestureNotes.begin(), m_gestureNotes.end(), note) != m_gestureNotes.end())
        {
            return true;
        }

        if (!m_hasPreview)
        {
            return false;
        }

        auto range = std::equal_range(m_previewRemoved.begin(), m_previewRemoved.end(), note, NoteOrder);
        return std::find(range.first, range.second, note) != range.second;
    }

    _Use_decl_annotations_
    int64_t PianoRoll::Snap(double tick) const noexcept
    {
        auto const value = static_cast<int64_t>(std::floor(tick));

        if (m_snap <= 0)
        {
            return value;
        }

        auto const below = value >= 0 ? (value / m_snap) * m_snap : ((value - m_snap + 1) / m_snap) * m_snap;
        return below;
    }

    _Use_decl_annotations_
    int32_t PianoRoll::NoteAtY(double y) const noexcept
    {
        return static_cast<int32_t>(std::ceil(m_topNote - (y - RollTop()) / m_rowHeight));
    }

    _Use_decl_annotations_
    int32_t PianoRoll::SnapToScale(int32_t number) const noexcept
    {
        if (!m_scale || !m_scaleSnap || m_scaleSnapBypass)
        {
            return number;
        }

        auto const inKey = [this](int32_t candidate) { return candidate >= 0 && candidate <= 127 && m_scale->InKey[static_cast<size_t>(candidate % 12)]; };

        for (int32_t distance = 0; distance < 12; ++distance)
        {
            if (inKey(number - distance))
            {
                return number - distance;
            }

            if (inKey(number + distance))
            {
                return number + distance;
            }
        }

        return number;
    }

    void PianoRoll::ClampView() noexcept
    {
        auto const rows = ClampRollRows(RollRows{ m_rowHeight, m_topNote }, NotesHeight());
        m_rowHeight = rows.RowHeight;
        m_topNote = rows.TopNote;

        auto const span = ClampRollSpan(RollSpan{ m_scrollTick, m_pixelsPerTick }, ClipLength(), NotesWidth());
        m_scrollTick = span.ScrollTick;
        m_pixelsPerTick = span.PixelsPerTick;
    }

    _Use_decl_annotations_
    void PianoRoll::SetSpan(RollSpan span, float width, float height) noexcept
    {
        m_width = width;
        m_height = height;
        m_scrollTick = span.ScrollTick;
        m_pixelsPerTick = span.PixelsPerTick;
        ClampView();
    }

    _Use_decl_annotations_
    void PianoRoll::SetRows(RollRows rows, float width, float height) noexcept
    {
        m_width = width;
        m_height = height;
        m_rowHeight = rows.RowHeight;
        m_topNote = rows.TopNote;
        ClampView();
    }

    _Use_decl_annotations_
    void PianoRoll::FitToClip(float width, float height)
    {
        m_width = width;
        m_height = height;

        auto const span = FitRollSpan(m_clip != nullptr ? m_clip->Length : TicksPerQuarterNote * 4, std::max(40.0, static_cast<double>(width - RollLeft())));
        m_pixelsPerTick = span.PixelsPerTick;
        m_scrollTick = 0;

        FitRows(width, height);
    }

    _Use_decl_annotations_
    void PianoRoll::OpenView(float width, float height, int64_t ticksPerBar, int64_t playhead)
    {
        m_width = width;
        m_height = height;

        std::optional<int64_t> firstNote{};

        if (m_clip != nullptr && !m_clip->Notes.empty())
        {
            firstNote = m_clip->Notes.front().Tick;
        }

        auto const span = OpeningRollSpan(m_clip != nullptr ? m_clip->Length : TicksPerQuarterNote * 4, std::max(40.0, static_cast<double>(width - RollLeft())),
            ticksPerBar, playhead >= 0 ? std::optional<int64_t>{ playhead } : std::nullopt, firstNote);

        m_pixelsPerTick = span.PixelsPerTick;
        m_scrollTick = span.ScrollTick;

        FitRows(width, height);
    }

    _Use_decl_annotations_
    void PianoRoll::FitRows(float width, float height)
    {
        m_width = width;
        m_height = height;

        auto const rollHeight = std::max(40.0, static_cast<double>(RollBottom() - RollTop()));

        int32_t low{ 60 };
        int32_t high{ 60 };

        if (m_clip != nullptr && !m_clip->Notes.empty())
        {
            low = 127;
            high = 0;

            for (auto const& note : m_clip->Notes)
            {
                low = std::min<int32_t>(low, note.Number);
                high = std::max<int32_t>(high, note.Number);
            }
        }

        auto const rows = static_cast<double>(high - low + 9);
        m_rowHeight = std::clamp(rollHeight / rows, 5.0, 14.0);

        auto const visibleRows = rollHeight / m_rowHeight;
        m_topNote = (static_cast<double>(high + low) / 2.0) + visibleRows / 2.0;

        ClampView();
    }

    _Use_decl_annotations_
    int64_t PianoRoll::NoteIndexAt(Point point) const noexcept
    {
        if (m_clip == nullptr || point.X < RollLeft() || point.Y < RollTop() || point.Y > RollBottom())
        {
            return -1;
        }

        auto const number = NoteAtY(point.Y);
        auto const tick = TickAtX(point.X);

        // Last one wins, the one drawn on top.
        int64_t found{ -1 };
        auto const& notes = m_clip->Notes;

        auto first = std::lower_bound(notes.begin(), notes.end(), static_cast<int64_t>(tick) - TicksPerQuarterNote * 64,
            [](Note const& note, int64_t value) { return note.Tick < value; });

        for (auto it = first; it != notes.end() && static_cast<double>(it->Tick) <= tick; ++it)
        {
            if (it->Number == number && static_cast<double>(it->Tick + std::max<int64_t>(1, it->Length)) >= tick)
            {
                found = std::distance(notes.begin(), it);
            }
        }

        return found;
    }

    _Use_decl_annotations_
    std::optional<Note> PianoRoll::NoteAt(Point point) const noexcept
    {
        auto const index = NoteIndexAt(point);

        if (index < 0)
        {
            return std::nullopt;
        }

        return m_clip->Notes[static_cast<size_t>(index)];
    }

    _Use_decl_annotations_
    bool PianoRoll::IsOverNoteEdge(Point point) const noexcept
    {
        return NoteEdgeUnder(point) != RollNoteEdge::None;
    }

    _Use_decl_annotations_
    RollNoteEdge PianoRoll::NoteEdgeUnder(Point point) const noexcept
    {
        // Erase and Preview don't stretch notes, so they never show the resize arrows.
        auto const index = m_tool == RollTool::Erase || m_tool == RollTool::Preview ? -1 : NoteIndexAt(point);

        if (index < 0)
        {
            return RollNoteEdge::None;
        }

        auto const& note = m_clip->Notes[static_cast<size_t>(index)];
        auto const right = XAtTick(static_cast<double>(note.Tick + note.Length));
        auto const left = XAtTick(static_cast<double>(note.Tick));
        return NoteEdgeAt(left, right, point.X);
    }

    _Use_decl_annotations_
    int64_t PianoRoll::VelocityStemAt(Point point) const noexcept
    {
        if (m_clip == nullptr)
        {
            return -1;
        }

        int64_t best{ -1 };
        double bestDistance{ 5.0 };

        auto const tick = TickAtX(point.X);
        auto const& notes = m_clip->Notes;

        auto first = std::lower_bound(notes.begin(), notes.end(), static_cast<int64_t>(TickAtX(point.X - 6.0)),
            [](Note const& note, int64_t value) { return note.Tick < value; });

        for (auto it = first; it != notes.end() && static_cast<double>(it->Tick) <= TickAtX(point.X + 6.0); ++it)
        {
            auto const distance = std::abs(XAtTick(static_cast<double>(it->Tick)) + 1.5 - point.X);

            if (distance <= bestDistance)
            {
                bestDistance = distance;
                best = std::distance(notes.begin(), it);
            }
        }

        UNREFERENCED_PARAMETER(tick);
        return best;
    }

    _Use_decl_annotations_
    std::optional<uint8_t> PianoRoll::KeyAt(Point point) const noexcept
    {
        if (point.X >= KeysWidth || point.Y < RollTop() || point.Y > RollBottom())
        {
            return std::nullopt;
        }

        auto const number = NoteAtY(point.Y);

        if (number < 0 || number > 127)
        {
            return std::nullopt;
        }

        return static_cast<uint8_t>(number);
    }

    _Use_decl_annotations_
    Note PianoRoll::PreviewOf(Note const& note) const noexcept
    {
        auto preview = note;

        if (m_gesture == Gesture::Move)
        {
            preview.Tick = std::max<int64_t>(0, note.Tick + m_deltaTicks);
            preview.Number = static_cast<uint8_t>(std::clamp<int32_t>(note.Number + m_deltaNotes, 0, 127));
        }
        else if (m_gesture == Gesture::Resize)
        {
            preview.Length = std::max<int64_t>(ResizeMinimum(), note.Length + m_deltaLength);
        }
        else if (m_gesture == Gesture::ResizeStart)
        {
            preview = MoveNoteStart(note, m_deltaStart, ResizeMinimum());
        }
        else if (m_gesture == Gesture::Velocity)
        {
            preview.Velocity = m_dragVelocity;
        }
        else if (m_gesture == Gesture::VelocityLine && InLineScope(note))
        {
            if (auto const velocity = LineVelocity(note.Tick); velocity.has_value())
            {
                preview.Velocity = *velocity;
            }
        }

        return preview;
    }

    std::optional<Note> PianoRoll::HeldNote() const noexcept
    {
        if (m_gesture != Gesture::Move && m_gesture != Gesture::Resize && m_gesture != Gesture::ResizeStart)
        {
            return std::nullopt;
        }

        return PreviewOf(m_pressedNote);
    }

    _Use_decl_annotations_
    bool PianoRoll::PointerPressed(Point point, bool shift, bool control, bool rightButton, bool doubleClick)
    {
        m_pressPoint = point;
        m_lastPoint = point;
        m_deltaTicks = 0;
        m_deltaNotes = 0;
        m_deltaLength = 0;
        m_deltaStart = 0;
        m_gesture = Gesture::None;
        m_copying = false;
        m_clickDeselects = false;

        // The ruler has nothing else to do with a drag, so a drag along it scrolls.
        if (m_clip != nullptr && !rightButton && point.Y < RollTop() && point.X >= RollLeft())
        {
            m_gesture = Gesture::Scroll;
            m_pressScroll = m_scrollTick;
            return false;
        }

        if (m_clip == nullptr || point.Y < RollTop() || point.X < RollLeft())
        {
            return false;
        }

        if (point.Y > RollBottom())
        {
            // Ctrl draws a line the velocities of the notes under it follow: the selected notes, or
            // every note when none are selected.
            if (control)
            {
                m_gesture = Gesture::VelocityLine;
                return true;
            }

            auto const index = VelocityStemAt(point);

            if (index < 0)
            {
                return false;
            }

            auto const& note = m_clip->Notes[static_cast<size_t>(index)];

            if (!IsSelected(note))
            {
                m_selected = { note };
            }

            m_gesture = Gesture::Velocity;
            m_gestureNotes = m_selected;
            m_dragVelocity = VelocityAt(point.Y, RollBottom() + 1.0f, LaneHeight);
            return true;
        }

        auto const index = NoteIndexAt(point);

        if (rightButton)
        {
            if (index >= 0)
            {
                m_gestureNotes = { m_clip->Notes[static_cast<size_t>(index)] };
                m_gesture = Gesture::Draw;
                m_drawing = Note{};
                m_drawing.Length = -1;
            }

            return index >= 0;
        }

        // The Erase tool: the note clicked goes, and so does every note a drag passes over.
        if (m_tool == RollTool::Erase)
        {
            m_selected.clear();
            m_gestureNotes.clear();
            m_gesture = Gesture::Erase;

            if (index >= 0)
            {
                m_gestureNotes.push_back(m_clip->Notes[static_cast<size_t>(index)]);
            }

            return true;
        }

        if (index >= 0)
        {
            auto const& note = m_clip->Notes[static_cast<size_t>(index)];

            // Ctrl adds the note to the selection, and a drag from it copies the selection. A
            // click without a drag on a note that was already selected takes it out again.
            if (control)
            {
                m_clickDeselects = IsSelected(note);

                if (!m_clickDeselects)
                {
                    m_selected.insert(std::upper_bound(m_selected.begin(), m_selected.end(), note, NoteOrder), note);
                }

                m_pressedNote = note;
                m_copying = true;
                m_gesture = Gesture::Move;
                m_gestureNotes = m_selected;
                return true;
            }

            if (!IsSelected(note))
            {
                if (shift)
                {
                    m_selected.insert(std::upper_bound(m_selected.begin(), m_selected.end(), note, NoteOrder), note);
                }
                else
                {
                    m_selected = { note };
                }
            }

            // The right end changes the length, the left end the start; every selected note
            // changes the same way, each keeping its other end.
            switch (NoteEdgeUnder(point))
            {
            case RollNoteEdge::End: m_gesture = Gesture::Resize; break;
            case RollNoteEdge::Start: m_gesture = Gesture::ResizeStart; break;
            default: m_gesture = Gesture::Move; break;
            }

            m_pressedNote = note;
            m_gestureNotes = m_selected;
            return true;
        }

        if (m_tool == RollTool::Draw || doubleClick)
        {
            auto const number = std::clamp(SnapToScale(NoteAtY(point.Y)), 0, 127);

            m_drawing = Note{};
            m_drawing.Tick = std::max<int64_t>(0, Snap(TickAtX(point.X)));
            m_drawing.Length = std::max<int64_t>(1, m_snap > 0 ? m_snap : m_lastLength);
            m_drawing.Number = static_cast<uint8_t>(number);
            m_drawing.Channel = m_clip->Notes.empty() ? uint8_t{ 0 } : m_clip->Notes.front().Channel;
            m_drawing.Velocity = 0xC000;

            // The middle, which is what a MIDI 2.0 note off means when it doesn't care.
            m_drawing.ReleaseVelocity = 0x8000;

            m_selected.clear();
            m_gesture = Gesture::Draw;
            return true;
        }

        m_bandAdds = shift || control;

        if (!m_bandAdds)
        {
            m_selected.clear();
        }

        m_gesture = Gesture::Band;
        return true;
    }

    _Use_decl_annotations_
    bool PianoRoll::PointerMoved(Point point, bool keepPitch)
    {
        m_lastPoint = point;

        auto const grid = static_cast<double>(m_snap > 0 ? m_snap : 1);
        auto const tickDelta = TickAtX(point.X) - TickAtX(m_pressPoint.X);

        switch (m_gesture)
        {
        case Gesture::Move:
            m_deltaTicks = static_cast<int64_t>(std::llround(tickDelta / grid) * static_cast<int64_t>(grid));
            // With Scale snap, the note under the pointer lands on the key, and the rest move with it.
            // Only once it's dragged to another row: a click on a note outside the key leaves it.
            {
                auto const row = NoteAtY(point.Y);
                auto const pressed = NoteAtY(m_pressPoint.Y);
                m_deltaNotes = keepPitch || row == pressed ? 0 : SnapToScale(row) - pressed;
            }
            return true;

        case Gesture::Resize:
            m_deltaLength = static_cast<int64_t>(std::llround(tickDelta / grid) * static_cast<int64_t>(grid));
            return true;

        case Gesture::ResizeStart:
            // The grabbed note's start goes to the nearest grid line under the pointer, once the
            // pointer has moved, so a click on the edge of a note off the grid changes nothing.
            if (std::abs(point.X - m_pressPoint.X) < 3.0f)
            {
                m_deltaStart = 0;
            }
            else
            {
                auto const start = static_cast<int64_t>(std::llround(std::max(0.0, TickAtX(point.X)) / grid) * static_cast<int64_t>(grid));
                m_deltaStart = start - m_pressedNote.Tick;
            }
            return true;

        case Gesture::Draw:
            if (m_drawing.Length >= 0)
            {
                auto const end = static_cast<int64_t>(std::ceil(TickAtX(point.X) / grid) * grid);
                m_drawing.Length = std::max<int64_t>(static_cast<int64_t>(grid), end - m_drawing.Tick);
            }
            return true;

        case Gesture::Band:
            return true;

        case Gesture::Velocity:
            m_dragVelocity = VelocityAt(point.Y, RollBottom() + 1.0f, LaneHeight);
            return true;

        case Gesture::VelocityLine:
            return true;

        case Gesture::Erase:
        {
            if (m_clip == nullptr || !IsInNotesArea(point))
            {
                return false;
            }

            auto const index = NoteIndexAt(point);

            if (index < 0)
            {
                return false;
            }

            auto const& note = m_clip->Notes[static_cast<size_t>(index)];

            if (std::find(m_gestureNotes.begin(), m_gestureNotes.end(), note) != m_gestureNotes.end())
            {
                return false;
            }

            m_gestureNotes.push_back(note);
            return true;
        }

        case Gesture::Scroll:
        {
            auto const before = m_scrollTick;
            m_scrollTick = m_pressScroll - static_cast<double>(point.X - m_pressPoint.X) / m_pixelsPerTick;
            ClampView();
            return m_scrollTick != before;
        }

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    std::optional<RollEdit> PianoRoll::PointerReleased(Point point, bool keepPitch)
    {
        PointerMoved(point, keepPitch);

        auto const gesture = m_gesture;
        std::optional<RollEdit> edit{};

        switch (gesture)
        {
        case Gesture::VelocityLine:
        {
            RollEdit change{};
            change.Name = L"Velocity";

            if (m_clip != nullptr)
            {
                for (auto const& note : m_clip->Notes)
                {
                    auto const after = PreviewOf(note);

                    if (after != note)
                    {
                        change.Removed.push_back(note);
                        change.Added.push_back(after);
                    }
                }
            }

            if (!change.Removed.empty())
            {
                if (!m_selected.empty())
                {
                    auto selection = m_selected;

                    for (size_t i = 0; i < change.Removed.size(); ++i)
                    {
                        if (auto found = std::find(selection.begin(), selection.end(), change.Removed[i]); found != selection.end())
                        {
                            *found = change.Added[i];
                        }
                    }

                    m_selected = Sorted(selection);
                }

                edit = std::move(change);
            }

            break;
        }

        case Gesture::Move:
        case Gesture::Resize:
        case Gesture::ResizeStart:
        case Gesture::Velocity:
        {
            if ((gesture == Gesture::Move && m_deltaTicks == 0 && m_deltaNotes == 0) ||
                (gesture == Gesture::Resize && m_deltaLength == 0) ||
                (gesture == Gesture::ResizeStart && m_deltaStart == 0))
            {
                if (m_copying && m_clickDeselects)
                {
                    auto range = std::equal_range(m_selected.begin(), m_selected.end(), m_pressedNote, NoteOrder);
                    auto found = std::find(range.first, range.second, m_pressedNote);

                    if (found != range.second)
                    {
                        m_selected.erase(found);
                    }
                }

                break;
            }

            RollEdit change{};
            change.Name = gesture == Gesture::Move ? L"Move" : gesture == Gesture::Resize ? L"Length" : L"Velocity";

            if (gesture == Gesture::ResizeStart)
            {
                change.Name = m_strings.ResizeStart.c_str();
            }

            change.Removed = m_gestureNotes;

            // A copy leaves the notes it came from where they are.
            if (m_copying)
            {
                change.Name = m_strings.CopyNotes.c_str();
                change.Removed.clear();
            }

            for (auto const& note : m_gestureNotes)
            {
                change.Added.push_back(PreviewOf(note));
            }

            if (change.Added == change.Removed)
            {
                break;
            }

            m_selected = Sorted(change.Added);
            edit = std::move(change);
            break;
        }

        case Gesture::Draw:
        {
            RollEdit change{};

            if (m_drawing.Length < 0)
            {
                // A right click on a note removes it.
                change.Name = L"Erase";
                change.Removed = m_gestureNotes;
                m_selected.clear();
            }
            else
            {
                change.Name = L"Add";
                change.Added = { m_drawing };
                m_lastLength = m_drawing.Length;
                m_selected = { m_drawing };
            }

            edit = std::move(change);
            break;
        }

        case Gesture::Erase:
        {
            if (!m_gestureNotes.empty())
            {
                RollEdit change{};
                change.Name = L"Erase";
                change.Removed = m_gestureNotes;
                edit = std::move(change);
            }

            break;
        }

        case Gesture::Band:
        {
            if (m_clip != nullptr)
            {
                auto const left = std::min(m_pressPoint.X, point.X);
                auto const right = std::max(m_pressPoint.X, point.X);
                auto const top = std::min(m_pressPoint.Y, point.Y);
                auto const bottom = std::max(m_pressPoint.Y, point.Y);

                auto const fromTick = TickAtX(left);
                auto const toTick = TickAtX(right);
                auto const highNote = NoteAtY(top);
                auto const lowNote = NoteAtY(bottom);

                for (auto const& note : m_clip->Notes)
                {
                    auto const start = static_cast<double>(note.Tick);
                    auto const end = static_cast<double>(note.Tick + note.Length);

                    if (end >= fromTick && start <= toTick && note.Number >= lowNote && note.Number <= highNote && !IsSelected(note))
                    {
                        m_selected.insert(std::upper_bound(m_selected.begin(), m_selected.end(), note, NoteOrder), note);
                    }
                }
            }

            break;
        }

        default:
            break;
        }

        m_gesture = Gesture::None;
        m_gestureNotes.clear();
        m_copying = false;
        m_clickDeselects = false;
        return edit;
    }

    std::optional<RollEdit> PianoRoll::DeleteSelection()
    {
        if (m_clip == nullptr || m_selected.empty())
        {
            return std::nullopt;
        }

        RollEdit edit{};
        edit.Name = L"Delete";
        edit.Removed = m_selected;
        m_selected.clear();
        return edit;
    }

    _Use_decl_annotations_
    std::optional<RollEdit> PianoRoll::MoveSelection(int64_t ticks, int32_t semitones)
    {
        if (m_clip == nullptr || m_selected.empty())
        {
            return std::nullopt;
        }

        RollEdit edit{};
        edit.Name = L"Move";
        edit.Removed = m_selected;

        for (auto note : m_selected)
        {
            note.Tick = std::max<int64_t>(0, note.Tick + ticks);
            note.Number = static_cast<uint8_t>(std::clamp<int32_t>(note.Number + semitones, 0, 127));
            edit.Added.push_back(note);
        }

        if (edit.Added == edit.Removed)
        {
            return std::nullopt;
        }

        m_selected = Sorted(edit.Added);
        return edit;
    }

    _Use_decl_annotations_
    std::optional<RollEdit> PianoRoll::TransposeSelection(int32_t semitones)
    {
        auto edit = MoveSelection(0, semitones);

        if (edit.has_value())
        {
            edit->Name = L"Transpose";
        }

        return edit;
    }

    _Use_decl_annotations_
    std::optional<RollEdit> PianoRoll::QuantizeSelection(int64_t grid)
    {
        if (m_clip == nullptr || grid <= 0)
        {
            return std::nullopt;
        }

        // Nothing selected quantizes the whole clip, which is what the button usually means.
        auto const source = m_selected.empty() ? m_clip->Notes : m_selected;

        RollEdit edit{};
        edit.Name = L"Quantize";

        for (auto const& note : source)
        {
            auto moved = note;
            auto const below = (note.Tick / grid) * grid;
            moved.Tick = note.Tick - below >= grid / 2 ? below + grid : below;

            if (moved != note)
            {
                edit.Removed.push_back(note);
                edit.Added.push_back(moved);
            }
        }

        if (edit.Removed.empty())
        {
            return std::nullopt;
        }

        if (!m_selected.empty())
        {
            std::vector<Note> selection = m_selected;

            for (size_t i = 0; i < edit.Removed.size(); ++i)
            {
                auto found = std::find(selection.begin(), selection.end(), edit.Removed[i]);

                if (found != selection.end())
                {
                    *found = edit.Added[i];
                }
            }

            m_selected = Sorted(selection);
        }

        return edit;
    }

    // ---------------------------------------------------------------- drawing

    _Use_decl_annotations_
    void PianoRoll::Draw(canvas::CanvasDrawingSession const& ds, float width, float height)
    {
        m_width = width;
        m_height = height;

        if (m_palette == nullptr)
        {
            return;
        }

        EnsureFormats();
        ClampView();

        auto const& colors = *m_palette;

        ds.Antialiasing(canvas::CanvasAntialiasing::Aliased);

        // the roll
        ds.FillRectangle(RollLeft(), RollTop(), width - RollLeft(), RollBottom() - RollTop(), colors.RollBackground);

        auto const firstNote = std::clamp(NoteAtY(RollTop()), 0, 127);
        auto const lastNote = std::clamp(NoteAtY(RollBottom() - 0.01f), 0, 127);

        for (auto note = firstNote; note >= lastNote; --note)
        {
            auto const y = static_cast<float>(YAtNote(note));
            auto const top = std::max(y, RollTop());
            auto const bottom = std::min(y + static_cast<float>(m_rowHeight), RollBottom());

            if (bottom <= top)
            {
                continue;
            }

            // With Scale highlight, the rows in the song's key are the light ones.
            auto const light = m_scale && m_scaleHighlight ? m_scale->InKey[static_cast<size_t>(note % 12)] : !IsBlackKey(note);
            ds.FillRectangle(RollLeft(), top, width - RollLeft(), bottom - top, light ? colors.RollWhiteKeyRow : colors.RollBlackKeyRow);

            if (note % 12 == 0 && y + m_rowHeight <= RollBottom())
            {
                ds.FillRectangle(RollLeft(), std::floor(y + static_cast<float>(m_rowHeight)) - 1.0f, width - RollLeft(), 1.0f, colors.RollOctaveLine);
            }
        }

        // The notes of the chord playing, tinted under it.
        if (m_scale && m_scaleHighlight)
        {
            auto const tint = WithAlpha(colors.Accent, colors.Light ? 0.10 : 0.14);

            for (auto const& chord : m_scale->Chords)
            {
                auto const left = std::max(static_cast<float>(XAtTick(static_cast<double>(chord.Start))), RollLeft());
                auto const right = std::min(static_cast<float>(XAtTick(static_cast<double>(chord.End))), width);

                if (right <= left)
                {
                    continue;
                }

                for (auto note = firstNote; note >= lastNote; --note)
                {
                    if (!chord.Tones[static_cast<size_t>(note % 12)])
                    {
                        continue;
                    }

                    auto const y = static_cast<float>(YAtNote(note));
                    auto const top = std::max(y, RollTop());
                    auto const bottom = std::min(y + static_cast<float>(m_rowHeight), RollBottom());

                    if (bottom > top)
                    {
                        ds.FillRectangle(left, top, right - left, bottom - top, tint);
                    }
                }
            }
        }

        DrawGrid(ds, RollTop(), RollBottom(), true);

        if (m_clip != nullptr)
        {
            // Past the end of the clip is shaded: nothing there plays.
            auto const endX = static_cast<float>(XAtTick(static_cast<double>(m_clip->Length)));

            if (endX < width)
            {
                auto const from = std::max(endX, RollLeft());
                ds.FillRectangle(from, RollTop(), width - from, RollBottom() - RollTop(), Rgba(0, 0, 0, colors.Light ? 0.06 : 0.22));
                ds.FillRectangle(std::floor(from), RollTop(), 1.0f, RollBottom() - RollTop(), WithAlpha(colors.Accent, 0.6));
            }
        }

        ds.Antialiasing(canvas::CanvasAntialiasing::Antialiased);

        {
            auto layer = ds.CreateLayer(1.0f, Rect{ RollLeft(), RollTop(), std::max(0.0f, width - RollLeft()), std::max(0.0f, RollBottom() - RollTop()) });
            DrawGhosts(ds);
            DrawPlayed(ds);
            DrawNotes(ds);
            DrawPlayedLabel(ds);

            if (m_gesture == Gesture::Band)
            {
                auto const left = std::min(m_pressPoint.X, m_lastPoint.X);
                auto const top = std::min(m_pressPoint.Y, m_lastPoint.Y);
                Rect const band{ left, top, std::abs(m_lastPoint.X - m_pressPoint.X), std::abs(m_lastPoint.Y - m_pressPoint.Y) };
                ds.FillRectangle(band, WithAlpha(colors.Accent, 0.12));
                ds.DrawRectangle(band, WithAlpha(colors.Accent, 0.7), 1.0f);
            }

            if (m_playhead >= 0)
            {
                // On whole physical pixels, so it keeps its width as it moves (PixelSnap.h).
                auto const scale = ds.Dpi() / 96.0f;
                auto const lineWidth = WholePixels(1.5f, scale);
                auto const x = SnapToPixel(static_cast<float>(XAtTick(static_cast<double>(m_playhead))), scale);
                ds.FillRectangle(x, RollTop(), lineWidth, RollBottom() - RollTop(), colors.Playhead);
            }

            layer.Close();
        }

        if (m_clip == nullptr && !m_strings.EmptyClip.empty())
        {
            ds.DrawText(m_strings.EmptyClip, Rect{ RollLeft(), RollTop(), width - RollLeft(), RollBottom() - RollTop() }, colors.Text3, m_emptyText);
        }

        DrawKeys(ds);
        DrawRuler(ds);
        DrawVelocityLane(ds);
    }

    _Use_decl_annotations_
    void PianoRoll::DrawGrid(canvas::CanvasDrawingSession const& ds, float top, float bottom, bool steps)
    {
        auto const& colors = *m_palette;

        if (m_meter == nullptr || m_meter->empty())
        {
            return;
        }

        auto const startTick = std::max<int64_t>(0, static_cast<int64_t>(TickAtX(RollLeft())));
        auto const endTick = static_cast<int64_t>(TickAtX(m_width)) + 1;

        // Steps, beats and bars, each only when it's far enough from the next to see. They're
        // counted in the song, so a clip placed after a meter change follows the new meter.
        auto const Step = GridStep();
        auto const stepPixels = static_cast<double>(Step) * m_pixelsPerTick;
        auto const beatPixels = static_cast<double>(TicksPerBeat(MeterAtTick(*m_meter, m_songStart + startTick))) * m_pixelsPerTick;

        // On the song's step grid, which a clip placed off the grid doesn't share.
        auto const songFrom = m_songStart + startTick;
        auto tick = (songFrom / Step) * Step - m_songStart;

        for (int guard = 0; tick <= endTick && guard < 4000; tick += Step, ++guard)
        {
            auto const position = SongPosition(tick);
            auto const onBar = position.Beat == 1 && position.TicksIntoBeat == 0;
            auto const onBeat = position.TicksIntoBeat == 0;

            Color color{};

            if (onBar)
            {
                color = colors.RollBarLine;
            }
            else if (onBeat)
            {
                if (beatPixels < 5.0)
                {
                    continue;
                }

                color = colors.RollBeatLine;
            }
            else
            {
                if (!steps || stepPixels < 5.0)
                {
                    continue;
                }

                color = colors.RollStepLine;
            }

            auto const x = std::floor(static_cast<float>(XAtTick(static_cast<double>(tick))));

            if (x >= RollLeft())
            {
                ds.FillRectangle(x, top, 1.0f, bottom - top, color);
            }
        }
    }

    _Use_decl_annotations_
    void PianoRoll::DrawGhosts(canvas::CanvasDrawingSession const& ds)
    {
        if (m_ghosts.empty() || m_clip == nullptr)
        {
            return;
        }

        auto const visibleFrom = TickAtX(RollLeft());
        auto const visibleTo = TickAtX(m_width);
        auto const light = m_palette != nullptr && m_palette->Light;

        for (auto const& ghost : m_ghosts)
        {
            if (static_cast<double>(ghost.Tick) > visibleTo || static_cast<double>(ghost.Tick + ghost.Length) < visibleFrom)
            {
                continue;
            }

            auto const x = static_cast<float>(XAtTick(static_cast<double>(ghost.Tick))) + 0.5f;
            auto const w = std::max(3.0f, static_cast<float>(static_cast<double>(ghost.Length) * m_pixelsPerTick) - 1.0f);
            auto const y = static_cast<float>(YAtNote(ghost.Number)) + 1.0f;
            auto const h = std::max(3.0f, static_cast<float>(m_rowHeight) - 2.0f);

            if (y > RollBottom() || y + h < RollTop())
            {
                continue;
            }

            // A wash with an outline in the other track's color: plainly not one of these notes.
            ds.FillRoundedRectangle(x, y, w, h, 2.0f, 2.0f, WithAlpha(ghost.Tint, light ? 0.16 : 0.20));
            ds.DrawRoundedRectangle(x, y, w, h, 2.0f, 2.0f, WithAlpha(ghost.Tint, light ? 0.45 : 0.50), 1.0f);
        }
    }

    _Use_decl_annotations_
    void PianoRoll::DrawNotes(canvas::CanvasDrawingSession const& ds)
    {
        if (m_clip == nullptr)
        {
            return;
        }

        auto const& colors = *m_palette;
        auto const& notes = m_clip->Notes;

        auto const visibleFrom = TickAtX(RollLeft());
        auto const visibleTo = TickAtX(m_width);
        auto const moving = m_gesture == Gesture::Move || m_gesture == Gesture::Resize || m_gesture == Gesture::ResizeStart;

        auto const drawNote = [&](Note const& note, bool selected)
        {
            auto const x = static_cast<float>(XAtTick(static_cast<double>(note.Tick))) + 0.5f;
            auto const w = std::max(3.0f, static_cast<float>(static_cast<double>(note.Length) * m_pixelsPerTick) - 1.0f);
            auto const y = static_cast<float>(YAtNote(note.Number)) + 1.0f;
            auto const h = std::max(3.0f, static_cast<float>(m_rowHeight) - 2.0f);

            if (y > RollBottom() || y + h < RollTop())
            {
                return;
            }

            auto const opacity = 0.45 + 0.55 * (static_cast<double>(note.Velocity) / 65535.0);

            ds.FillRoundedRectangle(x, y, w, h, 2.0f, 2.0f, WithAlpha(m_color, opacity));

            // The note's name inside it, when it fits.
            if (h >= 9.0f)
            {
                auto const name = std::format(L"{}{}", PlainNoteName(static_cast<uint8_t>(note.Number % 12)), midiapp::middlec::NoteOctave(note.Number));

                if (w >= static_cast<float>(name.size()) * 5.5f + 6.0f)
                {
                    // Dark or light, whichever reads on the note as it's drawn over the roll.
                    auto const luma = [](Color c) { return (static_cast<double>(c.R) * 299 + static_cast<double>(c.G) * 587 + static_cast<double>(c.B) * 114) / 1000.0; };
                    auto const shown = luma(m_color) * opacity + luma(colors.RollBackground) * (1.0 - opacity);
                    auto const noteInk = shown >= 140.0 ? Rgba(0, 0, 0, 0.78) : Rgba(255, 255, 255, 0.88);
                    ds.DrawText(winrt::hstring{ name }, x + 3.0f, y, w - 5.0f, h, noteInk, m_noteText);
                }
            }

            if (selected)
            {
                ds.DrawRoundedRectangle(x, y, w, h, 2.0f, 2.0f, colors.SelectionStroke, 1.6f);

                if (h >= 8.0f && w >= 8.0f)
                {
                    ds.FillRoundedRectangle(x + w - 3.0f, y + 2.0f, 2.0f, h - 4.0f, 1.0f, 1.0f, colors.SelectionStroke);

                    // The left end can be dragged too.
                    if (w >= 12.0f)
                    {
                        ds.FillRoundedRectangle(x + 1.0f, y + 2.0f, 2.0f, h - 4.0f, 1.0f, 1.0f, colors.SelectionStroke);
                    }
                }
            }
            else
            {
                ds.DrawRoundedRectangle(x, y, w, h, 2.0f, 2.0f, colors.NoteEdge, 1.0f);
            }
        };

        auto first = std::lower_bound(notes.begin(), notes.end(), static_cast<int64_t>(visibleFrom) - TicksPerQuarterNote * 64,
            [](Note const& note, int64_t value) { return note.Tick < value; });

        for (auto it = first; it != notes.end() && static_cast<double>(it->Tick) <= visibleTo; ++it)
        {
            if (static_cast<double>(it->Tick + it->Length) < visibleFrom)
            {
                continue;
            }

            auto const selected = IsSelected(*it);

            // While a gesture moves notes, they're drawn where they're going. A copy leaves the
            // notes it came from in place, drawn as not selected.
            if ((moving && selected && !m_copying) || IsHiddenByPreview(*it))
            {
                continue;
            }

            drawNote(*it, selected && !(moving && m_copying));
        }

        if (moving)
        {
            for (auto const& note : m_gestureNotes)
            {
                drawNote(PreviewOf(note), true);
            }
        }

        if (m_hasPreview)
        {
            for (auto const& note : m_previewAdded)
            {
                if (static_cast<double>(note.Tick) <= visibleTo && static_cast<double>(note.Tick + note.Length) >= visibleFrom)
                {
                    drawNote(note, true);
                }
            }
        }

        if (m_gesture == Gesture::Draw && m_drawing.Length > 0)
        {
            drawNote(m_drawing, true);
        }
    }

    _Use_decl_annotations_
    void PianoRoll::DrawKeys(canvas::CanvasDrawingSession const& ds)
    {
        auto const& colors = *m_palette;

        ds.Antialiasing(canvas::CanvasAntialiasing::Aliased);

        auto const firstNote = std::clamp(NoteAtY(RollTop()), 0, 127);
        auto const lastNote = std::clamp(NoteAtY(RollBottom() - 0.01f), 0, 127);

        {
            auto layer = ds.CreateLayer(1.0f, Rect{ 0, RollTop(), KeysWidth, std::max(0.0f, RollBottom() - RollTop()) });

            // Black keys get a label in a color that reads on them.
            auto const blackLuma = (static_cast<int32_t>(colors.KeyBlack.R) * 299 + static_cast<int32_t>(colors.KeyBlack.G) * 587 + static_cast<int32_t>(colors.KeyBlack.B) * 114) / 1000;
            auto const blackLabel = blackLuma < 128 ? Rgba(255, 255, 255, 0.72) : Rgba(0, 0, 0, 0.72);

            for (auto note = firstNote; note >= lastNote; --note)
            {
                auto const y = static_cast<float>(YAtNote(note));
                auto const h = static_cast<float>(m_rowHeight);
                auto const black = IsBlackKey(note);
                auto const keyWidth = black ? KeysWidth * 0.62f : KeysWidth;

                ds.FillRectangle(0, y, keyWidth, h, black ? colors.KeyBlack : colors.KeyWhite);
                ds.DrawRectangle(0, y, keyWidth, h, colors.KeyEdge, 0.4f);

                // Every key is named when the rows are tall enough to read. When they're thin, only
                // the Cs, at a fixed size so they stay readable; they can spill onto the keys next to them.
                auto const name = winrt::hstring{ std::format(L"{}{}", PlainNoteName(static_cast<uint8_t>(note % 12)), midiapp::middlec::NoteOctave(note)) };

                if (h >= 10.0f)
                {
                    ds.DrawText(name, 0, y, keyWidth - 3.0f, h, black ? blackLabel : colors.KeyLabel, m_keyText);
                }
                else if (note % 12 == 0 && h >= 4.0f)
                {
                    auto const labelHeight = std::max(h, 12.0f);
                    ds.DrawText(name, 0, y + (h - labelHeight) / 2.0f, KeysWidth - 3.0f, labelHeight, colors.KeyLabel, m_keyText);
                }
            }

            layer.Close();
        }

        ds.FillRectangle(KeysWidth - 1.0f, RollTop(), 1.0f, RollBottom() - RollTop(), colors.LaneEdge);
        ds.Antialiasing(canvas::CanvasAntialiasing::Antialiased);
    }

    _Use_decl_annotations_
    void PianoRoll::DrawRuler(canvas::CanvasDrawingSession const& ds)
    {
        auto const& colors = *m_palette;

        ds.Antialiasing(canvas::CanvasAntialiasing::Aliased);
        ds.FillRectangle(KeysWidth - 1.0f, 0, 1.0f, RulerHeight, colors.LaneEdge);
        ds.FillRectangle(0, RulerHeight - 1.0f, m_width, 1.0f, colors.Divider);

        if (m_meter == nullptr || m_meter->empty())
        {
            return;
        }

        {
            auto layer = ds.CreateLayer(1.0f, Rect{ RollLeft(), 0, std::max(0.0f, m_width - RollLeft()), RulerHeight - 1.0f });

            auto const startTick = std::max<int64_t>(0, static_cast<int64_t>(TickAtX(RollLeft())));
            auto const endTick = static_cast<int64_t>(TickAtX(m_width)) + 1;

            // Bars and beats of the song where the clip plays: "4", then "4.2", "4.3" and so on
            // when there's room. Each beat is as long as the meter there says.
            auto songTick = TickAtBar(*m_meter, BarPositionAtTick(*m_meter, m_songStart + startTick).Bar);
            constexpr double BeatLabelPixels = 34.0;

            for (int guard = 0; songTick - m_songStart <= endTick && guard < 4000; ++guard)
            {
                auto const& meter = MeterAtTick(*m_meter, songTick);
                auto const beatTicks = std::max<int64_t>(1, TicksPerBeat(meter));
                auto const beatPixels = static_cast<double>(beatTicks) * m_pixelsPerTick;
                auto const position = BarPositionAtTick(*m_meter, songTick);
                auto const x = std::floor(static_cast<float>(XAtTick(static_cast<double>(songTick - m_songStart))));

                if (position.Beat == 1 && position.TicksIntoBeat == 0)
                {
                    ds.FillRectangle(x, 0, 1.0f, RulerHeight, colors.Light ? Rgba(0, 0, 0, 0.2) : Rgba(255, 255, 255, 0.2));
                    ds.DrawText(winrt::hstring{ std::to_wstring(position.Bar) }, x + 4.0f, 0, 40.0f, 16.0f, colors.Text2, m_rulerText);
                }
                else if (beatPixels >= 5.0)
                {
                    ds.FillRectangle(x, 12.0f, 1.0f, RulerHeight - 12.0f, colors.Light ? Rgba(0, 0, 0, 0.07) : Rgba(255, 255, 255, 0.07));

                    if (beatPixels >= BeatLabelPixels)
                    {
                        ds.DrawText(winrt::hstring{ std::format(L"{}.{}", position.Bar, position.Beat) }, x + 3.0f, 0, static_cast<float>(beatPixels) - 4.0f, 16.0f, colors.Text3, m_rulerText);
                    }
                }

                songTick += beatTicks;
            }

            if (m_clip != nullptr && m_clip->Loop)
            {
                auto const x0 = static_cast<float>(XAtTick(0));
                auto const x1 = static_cast<float>(XAtTick(static_cast<double>(m_clip->Length)));
                ds.FillRectangle(x0, RulerHeight - 6.0f, x1 - x0, 5.0f, WithAlpha(colors.Accent, colors.Light ? 0.25 : 0.30));
            }

            layer.Close();
        }

        ds.Antialiasing(canvas::CanvasAntialiasing::Antialiased);
    }

    _Use_decl_annotations_
    void PianoRoll::DrawVelocityLane(canvas::CanvasDrawingSession const& ds)
    {
        auto const& colors = *m_palette;
        auto const laneTop = RollBottom() + 1.0f;
        auto const laneHeight = m_height - laneTop;

        if (laneHeight < 8.0f)
        {
            return;
        }

        ds.Antialiasing(canvas::CanvasAntialiasing::Aliased);
        ds.FillRectangle(0, laneTop - 1.0f, m_width, 1.0f, colors.Light ? Rgba(0, 0, 0, 0.08) : Rgba(255, 255, 255, 0.10));
        ds.FillRectangle(RollLeft(), laneTop, m_width - RollLeft(), laneHeight, colors.RollBackground);
        ds.FillRectangle(KeysWidth - 1.0f, laneTop, 1.0f, laneHeight, colors.LaneEdge);

        // The lane's name, and the range velocities are shown in (the High-resolution values
        // setting), in the corner under the keys.
        ds.Antialiasing(canvas::CanvasAntialiasing::Antialiased);
        ds.DrawText(m_strings.Velocity, 8.0f, laneTop + 4.0f, KeysWidth - 12.0f, 14.0f, colors.Text, m_laneTitle);

        auto const scale = midiapp::valuedisplay::Scale();
        auto const& sub = scale == midiapp::ValueDisplayScale::SevenBit ? m_strings.SevenBitVelocity
            : scale == midiapp::ValueDisplayScale::Percent ? m_strings.PercentVelocity : m_strings.RawVelocity;
        ds.DrawText(sub, 8.0f, laneTop + 19.0f, KeysWidth - 12.0f, 14.0f, colors.Text3, m_laneSub);

        {
            auto layer = ds.CreateLayer(1.0f, Rect{ RollLeft(), laneTop, std::max(0.0f, m_width - RollLeft()), laneHeight });

            ds.Antialiasing(canvas::CanvasAntialiasing::Aliased);

            if (m_meter != nullptr && !m_meter->empty())
            {
                auto const startTick = std::max<int64_t>(0, static_cast<int64_t>(TickAtX(RollLeft())));
                auto const endTick = static_cast<int64_t>(TickAtX(m_width)) + 1;
                auto bar = BarPositionAtTick(*m_meter, m_songStart + startTick).Bar;

                for (int guard = 0; guard < 2000; ++guard, ++bar)
                {
                    auto const tick = TickAtBar(*m_meter, bar) - m_songStart;

                    if (tick > endTick)
                    {
                        break;
                    }

                    ds.FillRectangle(std::floor(static_cast<float>(XAtTick(static_cast<double>(tick)))), laneTop, 1.0f, laneHeight,
                        colors.Light ? Rgba(0, 0, 0, 0.14) : Rgba(255, 255, 255, 0.14));
                }
            }

            ds.Antialiasing(canvas::CanvasAntialiasing::Antialiased);

            canvasGeometry::CanvasStrokeStyle dashed{};
            dashed.CustomDashStyle({ 3.0f, 3.0f });
            ds.DrawLine(RollLeft(), laneTop + laneHeight / 2.0f, m_width, laneTop + laneHeight / 2.0f,
                colors.Light ? Rgba(0, 0, 0, 0.07) : Rgba(255, 255, 255, 0.07), 1.0f, dashed);

            if (m_clip != nullptr)
            {
                auto const visibleFrom = TickAtX(RollLeft() - 4.0f);
                auto const visibleTo = TickAtX(m_width);
                auto const& notes = m_clip->Notes;
                auto const velocityDrag = m_gesture == Gesture::Velocity;

                auto const drawStem = [&](Note const& note, bool selected)
                {
                    auto const x = static_cast<float>(XAtTick(static_cast<double>(note.Tick))) + 1.5f;
                    auto const top = laneTop + 4.0f + (1.0f - static_cast<float>(note.Velocity) / 65535.0f) * (laneHeight - 8.0f);
                    auto const color = selected ? colors.SelectionStroke : m_color;

                    ds.DrawLine(x, laneTop + laneHeight, x, top, color, selected ? 2.4f : 2.0f);
                    ds.FillCircle(x, top, selected ? 3.4f : 2.6f, color);
                };

                auto first = std::lower_bound(notes.begin(), notes.end(), static_cast<int64_t>(visibleFrom),
                    [](Note const& note, int64_t value) { return note.Tick < value; });

                for (auto it = first; it != notes.end() && static_cast<double>(it->Tick) <= visibleTo; ++it)
                {
                    auto const selected = IsSelected(*it);

                    if ((velocityDrag && selected) || IsHiddenByPreview(*it))
                    {
                        continue;
                    }

                    // Under a velocity line, a note shows where the line puts it.
                    if (m_gesture == Gesture::VelocityLine)
                    {
                        if (auto const after = PreviewOf(*it); after != *it)
                        {
                            drawStem(after, true);
                            continue;
                        }
                    }

                    drawStem(*it, selected);
                }

                if (velocityDrag)
                {
                    for (auto const& note : m_gestureNotes)
                    {
                        drawStem(PreviewOf(note), true);
                    }
                }

                if (m_gesture == Gesture::VelocityLine)
                {
                    auto const clampY = [&](float y) { return std::clamp(y, laneTop + 4.0f, laneTop + laneHeight - 4.0f); };
                    ds.DrawLine(m_pressPoint.X, clampY(m_pressPoint.Y), m_lastPoint.X, clampY(m_lastPoint.Y), colors.SelectionStroke, 1.5f);
                }

                if (m_hasPreview)
                {
                    for (auto const& note : m_previewAdded)
                    {
                        if (static_cast<double>(note.Tick) >= visibleFrom && static_cast<double>(note.Tick) <= visibleTo)
                        {
                            drawStem(note, true);
                        }
                    }
                }
            }

            layer.Close();
        }
    }
}
