// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The pattern clip editor (comp 3): a grid of steps with a lane for each drum, or rows for the
// notes, accents and slides of a melodic pattern, drawn with Win2D. Like the piano roll, it hands
// each finished gesture back as the pattern after it, which the window turns into one undo step.

#include "ClipEditorTools.h"
#include "SequenceModel.h"
#include "SequencePattern.h"
#include "SequencePatternEvents.h"
#include "ThemePalette.h"

namespace midisequencer
{
    // What's under the pointer.
    enum class PatternTarget : uint8_t
    {
        None = 0,
        Step = 1,           // a step in a drum lane, or a note in a melodic pattern
        Accent = 2,
        Slide = 3,
        LaneName = 4,
        LaneMute = 5,
        LaneSolo = 6,
        AddLane = 7,
        LanePush = 8,       // the lane's push or pull, in its header
        AccentRow = 9,      // a step of the drum pattern's accent row
        EventStep = 10,     // a step in an event lane (the lane is PatternHit::Lane)
        EventLaneName = 11,
        EventLaneMute = 12,
        AddEventLane = 13,
    };

    struct PatternHit
    {
        PatternTarget Target{ PatternTarget::None };
        size_t Lane{ 0 };
        uint16_t Step{ 0 };
    };

    // What a gesture changed. The window applies it as one undo step.
    struct PatternEdit
    {
        std::wstring Name{};
        PatternSettings After{};
    };

    struct PatternStrings
    {
        winrt::hstring DrumLanes{};         // "Drum lanes"
        winrt::hstring MelodicSteps{};      // "Steps"
        winrt::hstring AddLane{};           // "Add a lane"
        winrt::hstring NoteRow{};           // "Note"
        winrt::hstring NoteRowHint{};       // "Click a step, then use the arrow keys"
        winrt::hstring PlayedRowHint{};
        winrt::hstring AccentRow{};         // "Accent"
        winrt::hstring SlideRow{};          // "Slide"
        winrt::hstring MuteLetter{};        // "M"
        winrt::hstring SoloLetter{};        // "S"
        winrt::hstring BadgeFirst{};        // a step that plays on the first pass only
        winrt::hstring BadgeNotFirst{};     // a step that plays on every pass but the first
        winrt::hstring UndoSteps{};
        winrt::hstring UndoVelocity{};
        winrt::hstring UndoMoveLane{};

        // A lane's name, its note and length ("C1 (36), 16 steps"), and where it's playing, which
        // need resources.
        std::function<std::wstring(PatternLane const&)> LaneName{};
        std::function<std::wstring(PatternLane const&, uint16_t)> LaneDetail{};
        std::function<std::wstring(uint64_t, uint64_t)> Playing{};

        // Timing (PatternEditorTiming.cpp): the push in a lane's header ("-12 ms"), a nudge as it's
        // dragged ("Nudge: +12 ticks"), and the nudge's undo name.
        std::function<std::wstring(PatternLane const&)> LanePush{};
        std::function<std::wstring(int32_t)> NudgeValue{};
        winrt::hstring UndoNudge{};

        // Dynamics (PatternEditorDynamics.cpp): badges for Fill and Not fill, the velocity strip's
        // title ("Velocity: Snare") and hint, and the undo names.
        winrt::hstring BadgeFill{};
        winrt::hstring BadgeNotFill{};
        std::function<std::wstring(PatternLane const&)> VelocityTitle{};
        winrt::hstring VelocityHint{};
        winrt::hstring UndoAccentRow{};
        winrt::hstring UndoDrawVelocity{};

        // Event lanes (PatternEditorEvents.cpp): the row that adds one ("Add an event lane"), a
        // lane's name and its detail ("CC 74 · Ch 3 · 16 steps"), a step's value as the cell and a
        // drag show it, and the undo names.
        winrt::hstring AddEventLane{};
        winrt::hstring UndoEventSteps{};
        winrt::hstring UndoEventValue{};
        std::function<std::wstring(PatternEventLane const&)> EventLaneName{};
        std::function<std::wstring(PatternEventLane const&, uint16_t)> EventLaneDetail{};
        std::function<std::wstring(PatternEventLane const&, uint32_t)> EventValue{};
    };

    // A scroll bar's numbers, in pixels.
    struct PatternScroll
    {
        float Value{ 0 };
        float Maximum{ 0 };
        float Viewport{ 1 };
    };

    class PatternEditor
    {
    public:
        static constexpr float TitleHeight = 30.0f;
        static constexpr float NumbersHeight = 18.0f;
        static constexpr float FooterHeight = 26.0f;
        static constexpr float LaneHeaderWidth = 220.0f;
        static constexpr float LaneHeight = 44.0f;
        static constexpr float SmallRowHeight = 30.0f;
        static constexpr float RowGap = 6.0f;
        static constexpr float CellGap = 4.0f;
        static constexpr float GroupGap = 12.0f;

        void SetClip(_In_opt_ Clip const* clip, _In_ Color color);
        void SetPalette(_In_ Palette const* palette) noexcept { m_palette = palette; }
        void SetPlayedLabels(_In_ std::vector<std::wstring> labels) noexcept { m_playedLabels = std::move(labels); }
        std::wstring_view PlayedLabel(_In_ size_t step) const noexcept
        {
            return step < m_playedLabels.size() ? std::wstring_view{ m_playedLabels[step] } : std::wstring_view{};
        }
        void SetStrings(_In_ PatternStrings strings) { m_strings = std::move(strings); }
        void SetFooter(_In_ std::wstring left, _In_ std::wstring middle, _In_ std::wstring right);

        // Where the clip is playing, from its start, and which pass through it. -1 hides it.
        void SetPlayhead(_In_ int64_t tick, _In_ uint64_t pass) noexcept;

        void Draw(_In_ canvas::CanvasDrawingSession const& ds, _In_ float width, _In_ float height);

        PatternHit HitTest(_In_ foundation::Point point) const noexcept;

        // In the grid, a click on a step does what the tool says (Draw turns it on, Erase turns
        // it off, Select only picks it), and a drag up or down on a step that's on sets its
        // velocity. On a drum lane's name, a drag up or down moves the lane. A right click only
        // selects. Returns true when it needs drawing again.
        bool PointerPressed(_In_ foundation::Point point, _In_ bool rightButton);
        bool PointerMoved(_In_ foundation::Point point);
        std::optional<PatternEdit> PointerReleased(_In_ foundation::Point point);
        bool Wheel(_In_ int32_t delta);
        bool WheelAcross(_In_ int32_t delta);

        void SetTool(_In_ PatternTool tool) noexcept { m_tool = tool; }
        PatternTool Tool() const noexcept { return m_tool; }

        // The editor's scroll bars (MainWindowRollView.cpp). The steps shrink to fit the width
        // until they reach their smallest, and only then scroll across.
        PatternScroll Across() const noexcept;
        PatternScroll Down() const noexcept;
        bool ScrollTo(_In_ float x, _In_ float y) noexcept;

        // A drag under way, whose change is kept when it's let go.
        bool InGesture() const noexcept { return m_gesture != Gesture::None; }

        // The lane whose name is pressed and hasn't moved yet. Let go like that, it's a click,
        // which opens the lane's menu.
        std::optional<size_t> PressedLaneName() const noexcept;

        // The selected step, which the inspector shows. It doesn't have to be on.
        bool HasSelection() const noexcept;
        size_t SelectedLane() const noexcept { return m_selectedLane; }
        uint16_t SelectedStep() const noexcept { return m_selectedStep; }
        void Select(_In_ size_t lane, _In_ uint16_t step) noexcept;
        void ClearSelection() noexcept { m_selectedLane = SIZE_MAX; m_selectedEventLane = SIZE_MAX; }

        // Event lanes (PatternEditorEvents.cpp) sit below the note lanes and have a selection of
        // their own. Picking a step in one lets go of the note step, and the other way round.
        bool HasEventSelection() const noexcept;
        bool HasAnySelection() const noexcept { return HasSelection() || HasEventSelection(); }
        size_t SelectedEventLane() const noexcept { return m_selectedEventLane; }
        std::wstring_view SelectedEventLaneId() const noexcept
        {
            return m_selectedEventLane < m_eventLaneIds.size() ? std::wstring_view{ m_eventLaneIds[m_selectedEventLane] } : std::wstring_view{};
        }
        uint16_t SelectedEventStep() const noexcept { return m_selectedEventStep; }
        void SelectEvent(_In_ size_t lane, _In_ uint16_t step) noexcept;

        // Arrow keys within the event lanes. False when the selection is already at the edge.
        bool MoveEventSelection(_In_ int32_t steps, _In_ int32_t lanes) noexcept;

        // Down from the last note lane goes to the first event lane, and Up from it comes back,
        // keeping the step. False when there's nowhere to go.
        bool EnterEventLanes() noexcept;
        bool LeaveEventLanes() noexcept;

        // The event lane whose name is pressed and hasn't moved. Let go like that, it's a click,
        // which opens the lane's menu.
        std::optional<size_t> PressedEventLaneName() const noexcept;

        // Where an event lane's menu opens from the keyboard: over its name.
        foundation::Point EventLaneMenuPoint(_In_ size_t lane) const noexcept;

        // Arrow keys. False when the selection is already at the edge, or there is none.
        bool MoveSelection(_In_ int32_t steps, _In_ int32_t lanes) noexcept;

        // The note a melodic step gets when it's turned on: the last one used.
        uint8_t NextNote() const noexcept { return m_nextNote; }
        void SetNextNote(_In_ uint8_t note) noexcept { m_nextNote = static_cast<uint8_t>(note & 0x7F); }

        // Ctrl+drag across a step that's on nudges it early or late (PatternEditorTiming.cpp).
        // False when there's no step there to nudge.
        bool BeginNudge(_In_ foundation::Point point);

        // Where a lane's menu opens from the keyboard: over its name.
        foundation::Point LaneMenuPoint(_In_ size_t lane) const noexcept;

        // The velocity strip under the steps (PatternEditorDynamics.cpp), for the selected lane.
        // Dragging across it draws each step's velocity.
        void ShowVelocityStrip(_In_ bool show) noexcept { m_showVelocity = show; }
        bool VelocityStripShown() const noexcept { return m_showVelocity; }
        bool CanDrawVelocityAt(_In_ foundation::Point point) const noexcept;

        // The pattern's step a lane's step starts in, which is where the accent row marks it.
        uint16_t PatternStepAt(_In_ size_t lane, _In_ uint16_t step) const noexcept;

    private:
        enum class Gesture : uint8_t
        {
            None,
            Step,
            Velocity,
            Flag,
            LanePress,
            LaneMove,
            Nudge,
            AccentRow,
            DrawVelocity,
            EventStep,
            EventValue,
            EventLanePress,
        };

        bool Melodic() const noexcept;
        uint16_t Columns() const noexcept;
        size_t RowCount() const noexcept;
        float RowHeight(_In_ size_t row) const noexcept;
        float RowTop(_In_ size_t row) const noexcept;
        float GridTop() const noexcept { return TitleHeight + NumbersHeight; }
        float GridBottom() const noexcept { return std::max(GridTop(), m_height - FooterHeight - VelocityStripHeight()); }
        float ContentHeight() const noexcept;
        float ColumnX(_In_ uint16_t column) const noexcept;
        float ContentWidth() const noexcept;
        canvas::CanvasActiveLayer CellsLayer(_In_ canvas::CanvasDrawingSession const& ds) const;
        void ComputeColumns() noexcept;
        void ClampScroll() noexcept;
        void EnsureVisible(_In_ size_t row) noexcept;
        uint64_t PlayingGlobalStep() const noexcept;

        void DrawLaneHeader(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ Color bar,
            _In_ std::wstring const& name, _In_ std::wstring const& detail, _In_opt_ PatternLane const* lane);
        void DrawCell(_In_ canvas::CanvasDrawingSession const& ds, _In_ float x, _In_ float y, _In_ float w, _In_ float h,
            _In_opt_ PatternStep const* step, _In_ bool pastEnd, _In_ bool selected, _In_ bool playing, _In_ std::wstring const& label);
        void DrawFlagCell(_In_ canvas::CanvasDrawingSession const& ds, _In_ float x, _In_ float y, _In_ float w, _In_ float h,
            _In_ bool on, _In_ Color color, _In_ bool selected, _In_ bool playing);

        // Timing (PatternEditorTiming.cpp). A lane with a step size of its own draws its cells by
        // time, so they line up with the other lanes.
        float XAtColumn(_In_ double column) const noexcept;
        double LaneColumns(_In_ PatternLane const& lane) const noexcept;
        float StepLeft(_In_ size_t lane, _In_ uint16_t step) const noexcept;
        float StepWidth(_In_ size_t lane, _In_ uint16_t step) const noexcept;
        std::optional<uint16_t> OwnSizeStepAt(_In_ size_t lane, _In_ float x) const noexcept;
        int32_t PlayingStep(_In_ PatternLane const& lane) const noexcept;
        uint16_t StepAtSameTime(_In_ size_t fromLane, _In_ size_t toLane, _In_ uint16_t step) const noexcept;
        void DrawOwnSizeLane(_In_ canvas::CanvasDrawingSession const& ds, _In_ size_t lane, _In_ float top);
        void DrawTimingMarks(_In_ canvas::CanvasDrawingSession const& ds, _In_ float x, _In_ float y, _In_ float w, _In_ float h,
            _In_ PatternStep const& step, _In_ bool selected, _In_ Color ink);
        void DrawLanePush(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ PatternLane const& lane);
        void DrawNudgeValue(_In_ canvas::CanvasDrawingSession const& ds);
        bool HitsLanePush(_In_ foundation::Point point, _In_ float top, _In_ float height) const noexcept;
        bool MoveNudge(_In_ foundation::Point point) noexcept;
        std::optional<PatternEdit> FinishNudge();

        // Dynamics (PatternEditorDynamics.cpp): how a step's level looks, the accent row, and the
        // velocity strip.
        void DrawStepBody(_In_ canvas::CanvasDrawingSession const& ds, _In_ float x, _In_ float y, _In_ float w, _In_ float h,
            _In_ PatternStep const& step, _In_ float barTop);
        void DrawAccentRow(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ uint64_t global);
        void DrawVelocityStrip(_In_ canvas::CanvasDrawingSession const& ds);
        float VelocityStripHeight() const noexcept;
        float VelocityStripTop() const noexcept;
        size_t StripLane() const noexcept;
        PatternHit AccentRowHit(_In_ foundation::Point point) const noexcept;
        winrt::hstring FillBadge(_In_ PatternStep const& step) const;
        std::optional<bool> PressDynamics(_In_ foundation::Point point, _In_ PatternHit const& hit, _In_ bool rightButton);
        bool MoveVelocityDraw(_In_ foundation::Point point);
        std::optional<PatternEdit> FinishDynamics();

        void EnsureFormats();

        // Event lanes (PatternEditorEvents.cpp). They come after the rows above, then a row that
        // adds one. An event lane with a step size of its own draws its cells by time too.
        size_t BaseRowCount() const noexcept;
        size_t EventLaneCount() const noexcept;
        double EventLaneColumns(_In_ PatternEventLane const& lane) const noexcept;
        float EventStepLeft(_In_ size_t lane, _In_ uint16_t step) const noexcept;
        float EventStepWidth(_In_ size_t lane, _In_ uint16_t step) const noexcept;
        std::optional<uint16_t> EventStepAt(_In_ size_t lane, _In_ float x) const noexcept;
        int32_t PlayingEventStep(_In_ PatternEventLane const& lane) const noexcept;
        PatternHit EventRowHit(_In_ foundation::Point point, _In_ size_t eventRow) const noexcept;
        void EnsureEventVisible() noexcept;
        void DrawEventRows(_In_ canvas::CanvasDrawingSession const& ds);
        void DrawEventLaneHeader(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ PatternEventLane const& lane);
        void DrawEventCell(_In_ canvas::CanvasDrawingSession const& ds, _In_ float x, _In_ float y, _In_ float w, _In_ float h,
            _In_ PatternEventLane const& lane, _In_opt_ PatternEventStep const* step, _In_ bool selected, _In_ bool playing);
        std::optional<bool> PressEvents(_In_ foundation::Point point, _In_ PatternHit const& hit, _In_ bool rightButton);
        bool MoveEvents(_In_ foundation::Point point);
        std::optional<PatternEdit> FinishEvents();

        // Into the window's sequence, so only good until the next edit. The window sets it again
        // after every change.
        Clip const* m_clip{ nullptr };
        std::wstring m_clipId{};
        Color m_color{};
        Palette const* m_palette{ nullptr };
        PatternStrings m_strings{};
        std::vector<std::wstring> m_playedLabels{};
        std::wstring m_footerLeft{};
        std::wstring m_footerMiddle{};
        std::wstring m_footerRight{};

        int64_t m_playTick{ -1 };
        uint64_t m_playPass{ 0 };

        float m_width{ 0 };
        float m_height{ 0 };
        float m_scrollY{ 0 };
        float m_scrollX{ 0 };
        float m_cellWidth{ 24 };
        uint16_t m_columns{ 16 };

        size_t m_selectedLane{ SIZE_MAX };
        uint16_t m_selectedStep{ 0 };
        uint8_t m_nextNote{ 48 };

        // The selected event step. Only one of the note step and the event step is selected.
        size_t m_selectedEventLane{ SIZE_MAX };
        uint16_t m_selectedEventStep{ 0 };
        // Retained independently of m_clip, which can be replaced or moved by undo.
        std::vector<std::wstring> m_eventLaneIds{};

        // An event step's value when a drag began, and as it's dragged: the whole 32 bits.
        uint32_t m_eventStartValue{ 0 };
        uint32_t m_eventDragValue{ 0 };

        Gesture m_gesture{ Gesture::None };
        PatternTool m_tool{ PatternTool::Draw };
        PatternHit m_pressHit{};
        foundation::Point m_pressPoint{};
        uint16_t m_startVelocity{ 0 };
        uint16_t m_dragVelocity{ 0 };
        bool m_pressedOn{ false };

        // A nudge being dragged, in ticks, and how long the dragged step is.
        int32_t m_startNudge{ 0 };
        int32_t m_dragNudge{ 0 };
        int64_t m_nudgeStepTicks{ 1 };

        // While a lane with its own step size draws, how long its steps are. 0 is the pattern's.
        int64_t m_cellStepTicks{ 0 };

        // The velocity strip, and the velocities a drag across it has drawn so far, by step.
        bool m_showVelocity{ false };
        size_t m_stripLane{ 0 };
        std::vector<std::pair<uint16_t, uint16_t>> m_drawnVelocities{};
        foundation::Point m_lastDraw{};

        // Where a dragged lane would go: before this lane, or last when it's the lane count.
        size_t m_dropBefore{ SIZE_MAX };

        canvasText::CanvasTextFormat m_titleText{ nullptr };
        canvasText::CanvasTextFormat m_numberText{ nullptr };
        canvasText::CanvasTextFormat m_laneTitle{ nullptr };
        canvasText::CanvasTextFormat m_laneSub{ nullptr };
        canvasText::CanvasTextFormat m_badgeText{ nullptr };
        canvasText::CanvasTextFormat m_badgeRight{ nullptr };
        canvasText::CanvasTextFormat m_letterText{ nullptr };
        canvasText::CanvasTextFormat m_footerText{ nullptr };
        canvasText::CanvasTextFormat m_footerCenter{ nullptr };
        canvasText::CanvasTextFormat m_footerRightText{ nullptr };
        canvasText::CanvasTextFormat m_centerText{ nullptr };
    };
}
