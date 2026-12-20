// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Draws the ruler, the timeline lanes and the clip launcher with Win2D, from the sequence and a
// little state the window owns (selection, what's playing, what's recording). Nothing here keeps
// XAML elements, so the cost of a frame follows what's on screen, not the size of the sequence.

#include "ArrangeLayout.h"
#include "ClipSelection.h"
#include "ClipIcons.h"
#include "PlaybackEngine.h"
#include "SequenceModel.h"
#include "ThemePainter.h"
#include "ThemePalette.h"

namespace midisequencer
{
    struct TimelineView
    {
        // A 4/4 bar is BarWidth pixels wide.
        double PixelsPerTick{ 34.0 / 3840.0 };

        // Pixels from tick 0 to the left edge.
        double ScrollX{ 0 };

        double XAtTick(int64_t tick) const noexcept { return static_cast<double>(tick) * PixelsPerTick - ScrollX; }
        int64_t TickAtX(double x) const noexcept { return static_cast<int64_t>(std::floor((x + ScrollX) / PixelsPerTick)); }
    };

    // A launcher slot that's recording, or queued to.
    struct SlotRecording
    {
        std::wstring TrackId{};
        size_t Scene{ 0 };
        double Progress{ 0 };
        std::wstring Caption{};
    };

    // Where a lane value sits in an automation row, and back. The line keeps six pixels from the
    // top and bottom of the row, as the comps draw it.
    float LaneValueY(_In_ uint32_t value, _In_ float top, _In_ float height) noexcept;
    uint32_t LaneValueAtY(_In_ float y, _In_ float top, _In_ float height) noexcept;

    // The tempo row shows from a little below the slowest tempo to a little above the fastest.
    struct TempoRange
    {
        double Low{ 114.0 };
        double High{ 128.0 };
    };

    TempoRange TempoRowRange(_In_ std::vector<TempoPoint> const& tempo) noexcept;
    float TempoY(_In_ double beatsPerMinute, _In_ TempoRange const& range, _In_ float top, _In_ float height) noexcept;
    double TempoAtY(_In_ float y, _In_ TempoRange const& range, _In_ float top, _In_ float height) noexcept;

    // The band along the top of the Tempo and meter row where its tags sit. Below it is the
    // tempo line.
    inline constexpr float TempoTagBandHeight = 23.0f;

    // A clip being dragged: where it came from, drawn faded when it moves rather than copies, and
    // where it would land, drawn on the timeline or in a launcher slot.
    struct ClipDragView
    {
        std::wstring ClipId{};
        bool Copy{ false };

        std::wstring FromTrackId{};
        size_t FromPlacement{ SIZE_MAX };
        size_t FromSlot{ SIZE_MAX };

        std::wstring ToTrackId{};
        int64_t ToTick{ -1 };
        int64_t Length{ 0 };
        size_t ToSlot{ SIZE_MAX };
    };

    struct ArrangeDrawContext
    {
        Sequence const* Doc{ nullptr };
        Palette const* Colors{ nullptr };
        TimelineView View{};

        // The canvas being drawn, for the parts a theme draws as more than a color.
        canvas::ICanvasResourceCreatorWithDpi Creator{ nullptr };

        // The selected placement: its track and its index on that track's timeline.
        std::wstring SelectedTrackId{};
        size_t SelectedPlacement{ SIZE_MAX };

        // The other selected placements, on any track (#1375).
        std::vector<ClipRef> MoreClips{};

        // The razor's cut, where the pointer is over a clip while the razor is on, or -1.
        std::wstring RazorTrackId{};
        int64_t RazorTick{ -1 };

        // The selected launcher slot, for the keyboard.
        std::wstring SelectedSlotTrackId{};
        size_t SelectedSlot{ SIZE_MAX };

        bool LoopEnabled{ false };
        int64_t LoopStart{ 0 };
        int64_t LoopEnd{ 0 };

        // What the launcher is doing, per track id.
        std::unordered_map<std::wstring, TrackLaunchView> const* Launch{ nullptr };

        std::unordered_set<std::wstring> const* Armed{ nullptr };

        // A take being recorded on the timeline: its notes so far, from its start.
        std::wstring RecordingTrackId{};
        int64_t RecordingStartTick{ 0 };
        std::vector<Note> const* RecordingNotes{ nullptr };
        int64_t NowTick{ 0 };

        std::optional<SlotRecording> RecordingSlot{};

        // The selected automation point or tempo change, drawn larger.
        std::wstring SelectedLaneTrackId{};
        std::wstring SelectedLaneId{};
        size_t SelectedLanePoint{ SIZE_MAX };
        size_t SelectedTempoPoint{ SIZE_MAX };

        // While a tempo change is dragged, the row keeps the scale it had when the drag began, so
        // the line doesn't slide away under the pointer.
        std::optional<TempoRange> TempoScale{};

        std::optional<ClipDragView> ClipDrag{};

        // The other selected clips, dragged with it.
        std::vector<ClipDragView> ClipDragGroup{};

        double SceneWidth{ 100 };
        double SceneScrollX{ 0 };

        // Strings that are drawn rather than shown in XAML, from the app's resources.
        winrt::hstring PlayingLaunchedClip{};
        winrt::hstring StoppedFromLauncher{};
        winrt::hstring BackToTimeline{};
        winrt::hstring BarFormat{};             // "Bar {0}"
        winrt::hstring RecordingCaption{};      // "Recording"
        winrt::hstring GeneratedAsItPlays{};
        winrt::hstring EmptyLaneHint{};
        winrt::hstring ClipLaneCaption{};       // over a clip that has its own lane
        winrt::hstring EmptyLyricsHint{};

        // The sets of words the lyrics row shows, top to bottom (0 is the main words), and the
        // label each band gets when there's more than one.
        std::vector<size_t> LyricBands{};
        std::vector<winrt::hstring> LyricBandLabels{};

        // The Key and chords row: what's selected on it, the scales' names for its key band
        // (in ScaleKind order), whether chords show their Roman numerals, and its hint.
        size_t SelectedChord{ SIZE_MAX };
        size_t SelectedKey{ SIZE_MAX };

        // Every selected chord, sorted, and the ticks a drag along the row has swept so far.
        std::vector<size_t> SelectedChords{};
        std::optional<std::pair<int64_t, int64_t>> ChordSweep{};
        std::vector<winrt::hstring> const* ScaleNames{ nullptr };
        bool ShowNumerals{ true };
        winrt::hstring EmptyHarmonyHint{};
        std::optional<AddChordBlock> AddChord{};
        winrt::hstring AddChordLabel{};
        winrt::hstring NoKeyHint{};

        // The Meter row: the selected change, and one being dragged, drawn where it would go.
        size_t SelectedMeter{ SIZE_MAX };
        size_t DraggedMeter{ SIZE_MAX };
        int64_t DraggedMeterTick{ 0 };
    };

    class ArrangeRenderer
    {
    public:
        void DrawRuler(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ float width,
            _In_ float height,
            _In_ ArrangeDrawContext const& context);

        void DrawLanes(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ float width,
            _In_ float height,
            _In_ std::vector<ArrangeRow> const& rows,
            _In_ double scrollY,
            _In_ bool fillBelow,
            _In_ ArrangeDrawContext const& context);

        void DrawLauncher(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ float width,
            _In_ float height,
            _In_ std::vector<ArrangeRow> const& rows,
            _In_ double scrollY,
            _In_ bool fillBelow,
            _In_ ArrangeDrawContext const& context);

        // Where the "Back to timeline" button is drawn on a track covered by a launched clip, so a
        // click there can be told apart from a click on the lane. Known once it has been drawn.
        foundation::Rect BackToTimelineButtonBounds(_In_ float rowTop, _In_ float rowHeight) const noexcept;

        // Where a tag's label is drawn, so it can be picked up. atTop is true on the Tempo and
        // meter row, where tags sit along the top; a track's sit along its bottom.
        foundation::Rect TagLabelBounds(_In_ Tag const& tag, _In_ float x, _In_ float top, _In_ float height, _In_ bool atTop);

        // The clip's pitch range is worked out once per clip and kept until the sequence changes.
        // A theme's shadows are kept until the theme changes.
        void InvalidateCaches() noexcept { m_pitchRanges.clear(); m_painter.Reset(); m_themedFormats.clear(); }

    private:
        void EnsureFormats();

        // ---- the parts a theme draws as more than a color (ArrangeRendererParts.cpp) ----

        // The field a theme lays under the timeline, as a clip for what's drawn on it. Null when
        // the theme has none. pinnedCanvas: the rows that don't scroll, above the others.
        canvas::CanvasActiveLayer DrawField(_In_ canvas::CanvasDrawingSession const& ds, _In_ float width, _In_ float height, _In_ bool pinnedCanvas, _In_ ArrangeDrawContext const& context);

        // The line under a lane: the divider, and a theme's engraved seam.
        void DrawRowSeam(_In_ canvas::CanvasDrawingSession const& ds, _In_ float bottom, _In_ float width, _In_ Palette const& colors);

        // True when the theme draws the part, so the comps' own drawing is skipped.
        bool DrawThemedClip(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ Track const& track,
            _In_ Clip const& clip,
            _In_ Placement const& placement,
            _In_ bool selected,
            _In_ bool muted,
            _In_ float top,
            _In_ float height,
            _In_ float width,
            _In_ ArrangeDrawContext const& context);

        bool DrawThemedCell(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ Track const& track,
            _In_ size_t scene,
            _In_ foundation::Rect const& slot,
            _In_ bool muted,
            _In_ ArrangeDrawContext const& context);

        bool DrawThemedLoop(_In_ canvas::CanvasDrawingSession const& ds, _In_ float x0, _In_ float x1, _In_ float height, _In_ ArrangeDrawContext const& context);

        // How many placements and slots use the clip, counted for this frame.
        static size_t UseCount(_In_ std::wstring const& clipId) noexcept;

        // A text format in one of the theme's fonts, kept.
        canvasText::CanvasTextFormat ThemedFormat(_In_ std::wstring const& family, _In_ float size, _In_ uint16_t weight, _In_ bool centered = false);

        themeengine::ThemePainter m_painter{};
        std::unordered_map<std::wstring, canvasText::CanvasTextFormat> m_themedFormats{};

        void DrawGrid(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ float top,
            _In_ float height,
            _In_ float width,
            _In_ ArrangeDrawContext const& context,
            _In_ Color barColor,
            _In_ Color beatColor);

        void DrawTempoLane(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ float width, _In_ ArrangeDrawContext const& context);
        void DrawTrackLane(_In_ canvas::CanvasDrawingSession const& ds, _In_ Track const& track, _In_ ArrangeRow const& row, _In_ float top, _In_ float width, _In_ ArrangeDrawContext const& context);
        void DrawFolderLane(_In_ canvas::CanvasDrawingSession const& ds, _In_ Track const& folder, _In_ float top, _In_ float height, _In_ float width, _In_ ArrangeDrawContext const& context);
        void DrawAutomationRow(_In_ canvas::CanvasDrawingSession const& ds, _In_ Track const& track, _In_ ArrangeRow const& row, _In_ float top, _In_ float width, _In_ ArrangeDrawContext const& context);

        // The syllables where they're sung, with the one at the playhead lit (ArrangeRendererLyrics.cpp).
        void DrawLyricsRow(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ float width, _In_ ArrangeDrawContext const& context);
        void DrawLyricWords(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ float width,
            _In_ ArrangeDrawContext const& context, _In_ std::vector<Lyric> const& syllables);

        // The keys along the top and the chords under them (ArrangeRendererHarmony.cpp).
        void DrawHarmonyRow(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ float width, _In_ ArrangeDrawContext const& context);

        // The Meter row (ArrangeRendererMeter.cpp): a flag at each meter change, the first one too.
        void DrawMeterRow(_In_ canvas::CanvasDrawingSession const& ds, _In_ float top, _In_ float height, _In_ float width, _In_ ArrangeDrawContext const& context);

        // A lane's line from one tick to another, where the lane's tick 0 is at `offset` on the
        // timeline. Clipped to the visible width.
        void DrawLaneLine(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ AutomationLane const& lane,
            _In_ int64_t offset,
            _In_ int64_t fromTick,
            _In_ int64_t toTick,
            _In_ float top,
            _In_ float height,
            _In_ float width,
            _In_ ArrangeDrawContext const& context,
            _In_ Color color,
            _In_ bool fill,
            _In_ bool dashed);

        void DrawClipBlock(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ Track const& track,
            _In_ Placement const& placement,
            _In_ bool selected,
            _In_ bool muted,
            _In_ float top,
            _In_ float height,
            _In_ float width,
            _In_ ArrangeDrawContext const& context);

        void DrawNotes(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ Clip const& clip,
            _In_ std::vector<Note> const& notes,
            _In_ foundation::Rect const& area,
            _In_ int64_t firstPassTick,
            _In_ int64_t endTick,
            _In_ double pixelsPerTick,
            _In_ double areaStartTick,
            _In_ Color color,
            _In_ bool dashed);

        void DrawTag(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ Tag const& tag,
            _In_ float x,
            _In_ float top,
            _In_ float height,
            _In_ bool atTop,
            _In_ ArrangeDrawContext const& context);

        void DrawCell(
            _In_ canvas::CanvasDrawingSession const& ds,
            _In_ Track const& track,
            _In_ size_t scene,
            _In_ foundation::Rect const& slot,
            _In_ bool muted,
            _In_ ArrangeDrawContext const& context);

        // The clip's kind in a corner of its slot (design section 27).
        void DrawKindMark(_In_ canvas::CanvasDrawingSession const& ds, _In_ ClipIcon icon, _In_ float x, _In_ float y, _In_ float size, _In_ Color color);

        std::pair<uint8_t, uint8_t> PitchRange(_In_ Clip const& clip, _In_ std::vector<Note> const& notes);

        canvasText::CanvasTextFormat m_caption{ nullptr };
        canvasText::CanvasTextFormat m_captionGlyph{ nullptr };
        canvasText::CanvasTextFormat m_rulerNumber{ nullptr };
        canvasText::CanvasTextFormat m_tagText{ nullptr };
        canvasText::CanvasTextFormat m_rubyText{ nullptr };
        canvasText::CanvasTextFormat m_cellName{ nullptr };
        canvasText::CanvasTextFormat m_cellGlyph{ nullptr };
        canvasText::CanvasTextFormat m_slotGlyph{ nullptr };
        canvasText::CanvasTextFormat m_kindGlyph{ nullptr };
        canvasText::CanvasTextFormat m_badge{ nullptr };
        canvasText::CanvasTextFormat m_tempoLabel{ nullptr };
        canvasText::CanvasTextFormat m_meterLabel{ nullptr };
        canvasText::CanvasTextFormat m_laneHint{ nullptr };
        canvasText::CanvasTextFormat m_overlayText{ nullptr };
        canvasText::CanvasTextFormat m_chordName{ nullptr };
        canvasText::CanvasTextFormat m_chordNumeral{ nullptr };
        canvasText::CanvasTextFormat m_overlayButton{ nullptr };

        std::unordered_map<std::wstring, std::pair<uint8_t, uint8_t>> m_pitchRanges{};

        float m_overlayTextWidth{ 130.0f };
        float m_overlayButtonWidth{ 110.0f };
    };

    // "Beat A x4": a clip's name, with how many times it plays when its placement loops it.
    std::wstring PlacementCaption(_In_ Clip const& clip, _In_ Placement const& placement);
}
