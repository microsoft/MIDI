// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small pictures the Block chords and Arpeggiator panels draw (comp 12, gen.js tilePic and
// passRoll): a ladder of chord tones with some lit, a contour of dots, and a roll of the notes one
// pass plays. Included after pch.h by the files that draw them.

#include <sal.h>

namespace winrt::midisequencer::implementation::genpictures
{
    // rows rungs from the bottom, the lit ones filled; mark is a few letters at the top left.
    void DrawLadder(
        _In_ canvas::CanvasDrawingSession const& ds,
        _In_ ::midisequencer::Palette const& colors,
        _In_ float width,
        _In_ float height,
        _In_ bool chosen,
        _In_ int32_t rows,
        _In_ std::vector<int32_t> const& lit,
        _In_ winrt::hstring const& mark);

    // Dots joined by a line, each point's height from 0 at the bottom.
    void DrawContour(
        _In_ canvas::CanvasDrawingSession const& ds,
        _In_ ::midisequencer::Palette const& colors,
        _In_ float width,
        _In_ float height,
        _In_ bool chosen,
        _In_ std::vector<int32_t> const& points);

    // A note of the roll: ticks from the pass's start, and how loud from 0 to 1.
    struct RollNote
    {
        int64_t Tick{ 0 };
        int64_t Length{ 1 };
        uint8_t Number{ 60 };
        double Loudness{ 1.0 };
    };

    struct RollLabel
    {
        int64_t Tick{ 0 };
        std::wstring Text{};
    };

    // The notes over length ticks, with a line each beat and a stronger one each bar, and labels
    // (chord names) along the top. A playhead at 0 or later draws a line where it is.
    void DrawPassRoll(
        _In_ canvas::CanvasDrawingSession const& ds,
        _In_ ::midisequencer::Palette const& colors,
        _In_ float width,
        _In_ float height,
        _In_ std::vector<RollNote> const& notes,
        _In_ int64_t length,
        _In_ int64_t beatTicks,
        _In_ int64_t barTicks,
        _In_ std::vector<RollLabel> const& labels,
        _In_ int64_t playhead = -1);

    // Where DrawPassRoll puts the middle of a note, for notes from low to high.
    float PassRollY(_In_ float height, _In_ bool labeled, _In_ uint8_t low, _In_ uint8_t high, _In_ uint8_t number) noexcept;
}
