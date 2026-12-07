// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The notes clip editor: a horizontal piano roll with the keys on the left, a ruler above and a
// velocity lane below, drawn with Win2D. It edits by gesture and hands each finished gesture back
// as notes taken out and put in, which the window turns into one undo step.

#include "AppSettings.h"
#include "RollView.h"
#include "SequenceModel.h"
#include "ThemePalette.h"

namespace midisequencer
{
    enum class RollTool : uint8_t
    {
        Select = 0,
        Draw = 1,
        Strum = 2,          // a drag on a chord strums it (MainWindowNoteTools.cpp handles it)
        Erase = 3,          // a click on a note, or a drag across notes, takes them out
        Preview = 4,        // a press or drag plays the notes under the pointer; never edits (MainWindowPreview.cpp)
    };

    // What a gesture changed. The window applies it as one undo step.
    struct RollEdit
    {
        std::wstring Name{};
        std::vector<Note> Removed{};
        std::vector<Note> Added{};
    };

    struct RollStrings
    {
        winrt::hstring Velocity{};
        winrt::hstring Midi2Velocity{};     // "16-bit"
        winrt::hstring Midi1Velocity{};     // "7-bit"
        winrt::hstring PercentVelocity{};   // "Percent"
        winrt::hstring EmptyClip{};         // shown over an empty clip
        winrt::hstring CopyNotes{};         // the undo step of a Ctrl+drag, which copies
        winrt::hstring ResizeStart{};       // the undo step of a drag on a note's left edge
    };

    class PianoRoll
    {
    public:
        static constexpr float RulerHeight = 22.0f;
        static constexpr float KeysWidth = 56.0f;
        static constexpr float LaneHeight = 54.0f;

        void SetClip(_In_opt_ Clip const* clip, _In_ Color color);
        void SetPalette(_In_ Palette const* palette) noexcept { m_palette = palette; }
        void SetMeter(_In_ std::vector<MeterChange> const* meter) noexcept { m_meter = meter; }

        // Where the clip starts in the song, so the ruler counts the song's bars and the grid
        // follows the meter changes where the clip plays. 0 for a clip that's only in the launcher.
        void SetSongStart(_In_ int64_t tick) noexcept { m_songStart = std::max<int64_t>(0, tick); }
        int64_t SongStart() const noexcept { return m_songStart; }
        void SetStrings(_In_ RollStrings strings) { m_strings = std::move(strings); }
        void SetSnap(_In_ int64_t ticks) noexcept { m_snap = ticks; }
        void SetTool(_In_ RollTool tool) noexcept { m_tool = tool; }
        void SetValuesAs(_In_ ValueDisplay value) noexcept { m_valuesAs = value; }

        // Notes other tracks play at the same time, from the clip's start, drawn faintly behind
        // its own. Only to look at: they can't be picked or moved.
        struct Ghost
        {
            int64_t Tick{ 0 };
            int64_t Length{ 0 };
            uint8_t Number{ 0 };
            Color Tint{};
        };

        void SetGhosts(_In_ std::vector<Ghost> ghosts) { m_ghosts = std::move(ghosts); }

        // Where the notes of a clip that follows the song's key really play, when that's not
        // where they're written (MainWindowAsPlayed.cpp): an outline on the played row, joined to
        // the written note by a thin line. Only to look at; the written notes are the ones edited.
        struct PlayedNote
        {
            int64_t Tick{ 0 };
            int64_t Length{ 0 };
            uint8_t Written{ 0 };
            uint8_t Number{ 0 };        // as it plays
        };

        void SetPlayed(_In_ std::vector<PlayedNote> played) { m_played = std::move(played); }

        // The moved note under a point, on its written row or its played one.
        std::optional<PlayedNote> PlayedNoteAt(_In_ foundation::Point point) const noexcept;

        // A short line drawn by a moved note ("Plays as F♯3"), or nothing to hide it.
        void SetPlayedLabel(_In_ std::optional<PlayedNote> note, _In_ winrt::hstring text)
        {
            m_playedLabelNote = note;
            m_playedLabel = std::move(text);
        }

        // The song's key where the clip plays, from the Key and chords row (proposal section 4).
        // Highlight draws the rows in the key lighter and the rest darker, and tints the notes of
        // each chord under it. Snap puts drawn and dragged notes on a note of the key, unless the
        // bypass is on (Alt held).
        struct RollScale
        {
            struct ChordSpan
            {
                int64_t Start{ 0 };                 // from the clip's start
                int64_t End{ 0 };
                std::array<bool, 12> Tones{};
            };

            std::array<bool, 12> InKey{};
            std::vector<ChordSpan> Chords{};
        };

        void SetScale(_In_ std::optional<RollScale> scale, _In_ bool highlight, _In_ bool snap)
        {
            m_scale = std::move(scale);
            m_scaleHighlight = highlight;
            m_scaleSnap = snap;
        }

        void SetScaleSnapBypass(_In_ bool bypass) noexcept { m_scaleSnapBypass = bypass; }

        // A note number on the nearest note of the key when Scale snap is on, the lower one when
        // two are as near. Otherwise as it is.
        int32_t SnapToScale(_In_ int32_t number) const noexcept;

        // Where the playhead is, from the clip's start, or -1 to hide it.
        void SetPlayhead(_In_ int64_t tick) noexcept { m_playhead = tick; }

        RollTool Tool() const noexcept { return m_tool; }
        bool HasClip() const noexcept { return m_clip != nullptr; }

        // The time scale, snap and playhead, which the clip's lanes under the roll share.
        double XAtTick(_In_ double tick) const noexcept { return RollLeft() + (tick - m_scrollTick) * m_pixelsPerTick; }
        double TickAtX(_In_ double x) const noexcept { return m_scrollTick + (x - RollLeft()) / m_pixelsPerTick; }
        double PixelsPerTick() const noexcept { return m_pixelsPerTick; }
        int64_t SnapTicks() const noexcept { return m_snap; }
        int64_t Playhead() const noexcept { return m_playhead; }
        std::vector<MeterChange> const* Meter() const noexcept { return m_meter; }

        void Draw(_In_ canvas::CanvasDrawingSession const& ds, _In_ float width, _In_ float height);

        // Shows the whole clip and centers its notes. Called when asked.
        void FitToClip(_In_ float width, _In_ float height);

        // Called when a clip opens: a short clip fitted, a long one at a readable zoom at the
        // playhead or the first note (RollView.h), and the rows fitted to its notes.
        void OpenView(_In_ float width, _In_ float height, _In_ int64_t ticksPerBar, _In_ int64_t playhead);

        // Only the rows fitted to the notes, when the roll's height changes.
        void FitRows(_In_ float width, _In_ float height);

        // The view, for the scroll bars, the zoom controls, the wheel and the keys
        // (MainWindowRollView.cpp). Setting it keeps it in its limits.
        RollSpan Span() const noexcept { return RollSpan{ m_scrollTick, m_pixelsPerTick }; }
        void SetSpan(_In_ RollSpan span, _In_ float width, _In_ float height) noexcept;
        RollRows Rows() const noexcept { return RollRows{ m_rowHeight, m_topNote }; }
        void SetRows(_In_ RollRows rows, _In_ float width, _In_ float height) noexcept;

        // The notes area's size, as of the last drawing or view change, and the clip's length.
        double NotesWidth() const noexcept { return std::max(1.0, static_cast<double>(m_width - RollLeft())); }
        double NotesHeight() const noexcept { return std::max(1.0, static_cast<double>(RollBottom() - RollTop())); }
        int64_t ClipLength() const noexcept { return m_clip != nullptr ? m_clip->Length : 3840; }

        // Pointer input, in pixels from the canvas's top left. Each returns true when the editor
        // needs drawing again. With keepPitch (Shift held while dragging), moved notes keep their
        // notes and only change position. A drag along the ruler scrolls. A drag on a note with
        // Ctrl held copies the selected notes instead of moving them.
        bool PointerPressed(_In_ foundation::Point point, _In_ bool shift, _In_ bool control, _In_ bool rightButton, _In_ bool doubleClick);
        bool PointerMoved(_In_ foundation::Point point, _In_ bool keepPitch = false);
        std::optional<RollEdit> PointerReleased(_In_ foundation::Point point, _In_ bool keepPitch = false);

        // The key under the pointer, for hearing a note by clicking the keyboard.
        std::optional<uint8_t> KeyAt(_In_ foundation::Point point) const noexcept;

        // Keyboard editing.
        std::optional<RollEdit> DeleteSelection();
        std::optional<RollEdit> MoveSelection(_In_ int64_t ticks, _In_ int32_t semitones);
        std::optional<RollEdit> QuantizeSelection(_In_ int64_t grid);
        std::optional<RollEdit> TransposeSelection(_In_ int32_t semitones);
        void SelectAll();
        void ClearSelection() noexcept { m_selected.clear(); }

        std::vector<Note> const& Selection() const noexcept { return m_selected; }
        void SetSelection(_In_ std::vector<Note> notes);

        // The pointer shape the window should show at a point: true for the resize arrows, over
        // either end of a note. A drag on the right end changes the length; on the left end it
        // moves the start and keeps the end where it is.
        bool IsOverNoteEdge(_In_ foundation::Point point) const noexcept;

        // A drag under way, whose change is kept when it's let go.
        bool InGesture() const noexcept { return m_gesture != Gesture::None; }

        // The note a press on a note picked up, at the pitch it's been dragged to so far, for
        // hearing it. Nothing when no note was pressed.
        std::optional<Note> HeldNote() const noexcept;

        // The note under a point, for the right-click menu.
        std::optional<Note> NoteAt(_In_ foundation::Point point) const noexcept;
        bool IsNoteSelected(_In_ Note const& note) const noexcept { return IsSelected(note); }
        bool IsInNotesArea(_In_ foundation::Point point) const noexcept
        {
            return point.X >= RollLeft() && point.Y >= RollTop() && point.Y <= RollBottom();
        }

        // What a note tool would do, shown before it's applied (MainWindowNoteTools.cpp): the
        // notes it takes out are hidden and the ones it puts in are drawn selected.
        void SetPreview(_In_ std::vector<Note> removed, _In_ std::vector<Note> added);
        void ClearPreview() noexcept;
        bool HasPreview() const noexcept { return m_hasPreview; }

        std::optional<RollScale> const& Scale() const noexcept { return m_scale; }

    private:
        enum class Gesture : uint8_t
        {
            None,
            Move,
            Resize,
            ResizeStart,        // a drag on a note's left edge: the start moves, the end stays
            Draw,
            Band,
            Velocity,
            VelocityLine,       // Ctrl+drag in the velocity lane: a straight line the notes under it follow
            Scroll,
            Erase,              // the Erase tool: every note the pointer passes over goes
        };

        float RollTop() const noexcept { return RulerHeight; }
        float RollBottom() const noexcept { return m_height - LaneHeight - 1.0f; }
        float RollLeft() const noexcept { return KeysWidth; }

        double YAtNote(_In_ double note) const noexcept { return RollTop() + (m_topNote - note) * m_rowHeight; }
        int32_t NoteAtY(_In_ double y) const noexcept;

        // The note under a point, as an index into the clip, or -1.
        int64_t NoteIndexAt(_In_ foundation::Point point) const noexcept;
        RollNoteEdge NoteEdgeUnder(_In_ foundation::Point point) const noexcept;
        int64_t ResizeMinimum() const noexcept { return std::max<int64_t>(10, m_snap / 4); }
        int64_t VelocityStemAt(_In_ foundation::Point point) const noexcept;

        bool IsSelected(_In_ Note const& note) const noexcept;
        bool IsHiddenByPreview(_In_ Note const& note) const noexcept;
        int64_t Snap(_In_ double tick) const noexcept;
        void ClampView() noexcept;

        void DrawRuler(_In_ canvas::CanvasDrawingSession const& ds);
        void DrawKeys(_In_ canvas::CanvasDrawingSession const& ds);
        void DrawGrid(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float bottom, _In_ bool steps);
        void DrawGhosts(_In_ canvas::CanvasDrawingSession const& ds);
        void DrawPlayed(_In_ canvas::CanvasDrawingSession const& ds);
        void DrawPlayedLabel(_In_ canvas::CanvasDrawingSession const& ds);
        bool ShowsPlayed() const noexcept;
        void DrawNotes(_In_ canvas::CanvasDrawingSession const& ds);
        void DrawVelocityLane(_In_ canvas::CanvasDrawingSession const& ds);

        // The velocity a velocity line gives a note at a tick, or nothing outside the line.
        std::optional<uint16_t> LineVelocity(_In_ int64_t tick) const noexcept;
        bool InLineScope(_In_ Note const& note) const noexcept { return m_selected.empty() || IsSelected(note); }

        // Where a note is drawn while a gesture moves or stretches it.
        Note PreviewOf(_In_ Note const& note) const noexcept;

        void EnsureFormats();

        // Into the window's sequence, so only good until the next edit. The window sets it again
        // after every change.
        Clip const* m_clip{ nullptr };
        std::wstring m_clipId{};
        Color m_color{};
        Palette const* m_palette{ nullptr };
        std::vector<MeterChange> const* m_meter{ nullptr };
        int64_t m_songStart{ 0 };
        RollStrings m_strings{};
        RollTool m_tool{ RollTool::Draw };
        ValueDisplay m_valuesAs{ ValueDisplay::Midi2 };
        int64_t m_snap{ 240 };
        int64_t m_playhead{ -1 };

        float m_width{ 0 };
        float m_height{ 0 };

        double m_pixelsPerTick{ 0.1 };
        double m_scrollTick{ 0 };
        double m_rowHeight{ 8 };
        double m_topNote{ 72 };

        std::vector<Note> m_selected{};
        std::vector<Note> m_previewRemoved{};   // in NoteOrder
        std::vector<Note> m_previewAdded{};
        bool m_hasPreview{ false };
        std::vector<Ghost> m_ghosts{};
        std::vector<PlayedNote> m_played{};
        std::optional<PlayedNote> m_playedLabelNote{};
        winrt::hstring m_playedLabel{};
        std::optional<RollScale> m_scale{};
        bool m_scaleHighlight{ true };
        bool m_scaleSnap{ false };
        bool m_scaleSnapBypass{ false };

        Gesture m_gesture{ Gesture::None };

        // Ctrl+drag on a note copies the selection to where it's let go. A Ctrl+click without a
        // drag takes the note out of the selection when it was in it, as it always has.
        bool m_copying{ false };
        bool m_clickDeselects{ false };
        Note m_pressedNote{};

        foundation::Point m_pressPoint{};
        foundation::Point m_lastPoint{};
        std::vector<Note> m_gestureNotes{};
        int64_t m_deltaTicks{ 0 };
        int32_t m_deltaNotes{ 0 };
        int64_t m_deltaLength{ 0 };
        int64_t m_deltaStart{ 0 };              // for ResizeStart, the same for every note
        Note m_drawing{};
        uint16_t m_dragVelocity{ 0 };
        bool m_bandAdds{ false };
        int64_t m_lastLength{ 240 };
        double m_pressScroll{ 0 };

        canvasText::CanvasTextFormat m_rulerText{ nullptr };
        canvasText::CanvasTextFormat m_keyText{ nullptr };
        canvasText::CanvasTextFormat m_laneTitle{ nullptr };
        canvasText::CanvasTextFormat m_laneSub{ nullptr };
        canvasText::CanvasTextFormat m_emptyText{ nullptr };
        canvasText::CanvasTextFormat m_noteText{ nullptr };

        // Where song positions and clip positions meet. The meter is the song's, so it's read at
        // the clip's place in the song.
        BarPosition SongPosition(_In_ int64_t clipTick) const noexcept;
        int64_t GridStep() const noexcept;
    };

    // "E1 (40)": the note name with C3 = 60, the family's convention, and its number.
    std::wstring NoteLabel(_In_ uint8_t number);

    // "2.1.000": bar, beat and tick, counted from 1 for bars and beats.
    std::wstring PositionLabel(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick);

    // "0.0.403": a length in bars, beats and ticks, counted from 0.
    std::wstring LengthLabel(_In_ int64_t ticks);
}
