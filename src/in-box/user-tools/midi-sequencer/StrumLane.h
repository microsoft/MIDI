// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The Strum panel's drawings (comp 10), worked out without XAML so the tests use the same code:
// the lane of strokes, what a click, a paint or a typed letter does to the pattern, the two
// loudness levels, how long each stroke sounds, the guitar or ukulele neck with its capo and the
// frets the shapes stay near, and the dots on the strum curve. The pattern string is still the
// model (GeneratorSettings::StrumPattern); everything here reads it or makes a new one. Block
// chords' hit pattern uses the same lane (comp 12), in its hits mode.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"
#include "SequenceStrum.h"

namespace midisequencer
{
    // ---------------------------------------------------------------- strokes

    enum class StrokeGlyph : uint8_t
    {
        Ring = 0,           // nothing new; what's sounding rings on
        Down,
        Up,
        Muted,
        Rasgueado,
        Tremolo,
        Bass,
        Pinch,
        GlissandoUp,
        GlissandoDown,
        String,
        Hit,                // Block chords: the chord, all at once
    };

    struct StrokeLook
    {
        StrokeGlyph Glyph{ StrokeGlyph::Ring };
        bool Soft{ false };
        uint8_t String{ 0 };    // 1 to 4 for a finger on a string
    };

    StrokeLook LookOfStroke(_In_ wchar_t stroke) noexcept;

    // Every stroke the panel offers, in the order of its menu.
    inline constexpr std::wstring_view PaintStrokes{ L"DUduxRTBP1234Gg-" };

    // How loud a stroke plays before the beat, the strings and the hand change it, as the Strum
    // plays it: normal strokes at normal, soft ones at soft.
    double StrokeVelocity(_In_ wchar_t stroke, _In_ uint16_t normal, _In_ uint16_t soft) noexcept;

    // A click goes Down, Up, Ring on, and round again. Any other stroke goes to Down.
    wchar_t NextStrokeOnClick(_In_ wchar_t stroke) noexcept;

    // The stroke a typed letter sets: the pattern's own letters, with r, t, b, p and X taken as
    // R, T, B, P and x, and . as -. Nothing for any other key.
    std::optional<wchar_t> StrokeForTyped(_In_ wchar_t typed) noexcept;

    // A new pattern with one step changed, a ringing step added before at, or the step at taken
    // out. It never grows past MaximumStrumPattern or shrinks below one step.
    std::wstring SetStrumStep(_In_ std::wstring_view pattern, _In_ size_t step, _In_ wchar_t stroke);
    std::wstring InsertStrumStep(_In_ std::wstring_view pattern, _In_ size_t at);
    std::wstring RemoveStrumStep(_In_ std::wstring_view pattern, _In_ size_t at);

    // Whether the pattern has any of these strokes, for the cards that show only then.
    bool PatternUses(_In_ std::wstring_view pattern, _In_ std::wstring_view strokes) noexcept;

    // ---------------------------------------------------------------- the lane's two kinds of step

    // The same lane shows a Strum's strokes or Block chords' hits (comp 12): X a hit, x a softer
    // one, - nothing new. Each function here answers for either; the stroke ones above are the
    // Strokes answers.
    enum class LaneMode : uint8_t
    {
        Strokes = 0,
        Hits,
    };

    // Every hit the panel offers, in the order of its menu and its Paint chips.
    inline constexpr std::wstring_view PaintHits{ L"Xx-" };

    StrokeLook LookOfStep(_In_ LaneMode mode, _In_ wchar_t step) noexcept;
    double StepVelocity(_In_ LaneMode mode, _In_ wchar_t step, _In_ uint16_t normal, _In_ uint16_t soft) noexcept;

    // A click on a hit goes Hit, Soft hit, Nothing new, and round again.
    wchar_t NextStepOnClick(_In_ LaneMode mode, _In_ wchar_t step) noexcept;

    // For hits: X, x and -, with h as X, s as x, and . or space as -.
    std::optional<wchar_t> StepForTyped(_In_ LaneMode mode, _In_ wchar_t typed) noexcept;

    // The hits a rhythm other than a pattern plays, as a lane: X on each step one starts in.
    // starts are ticks from the start of the pass; any outside the steps are left out.
    std::wstring HitsFromStarts(_In_ std::vector<int64_t> const& starts, _In_ int64_t stepTicks, _In_ size_t steps);

    // ---------------------------------------------------------------- loudness levels

    // The levels are shown in percent of the loudest a note can be, as the old boxes were.
    double PercentOfVelocity(_In_ uint16_t velocity) noexcept;
    uint16_t VelocityOfPercent(_In_ double percent) noexcept;

    // ---------------------------------------------------------------- the lane

    // What's written over a step: its beat number from 1, 0 for "&" half way through a beat, or
    // -1 for nothing.
    int32_t StepBeatLabel(_In_ size_t step, _In_ int64_t stepTicks) noexcept;

    // A cell a step, after the axis at the left with the level handles. The Sounds row is under
    // the cells.
    struct StrokeLaneLayout
    {
        float Width{ 0 };
        float Height{ 0 };
        size_t Steps{ 1 };
        float Axis{ 46.0f };
        float Cell{ 1.0f };
        float LaneTop{ 18.0f };
        float LaneHeight{ 1.0f };
        float SoundsTop{ 0.0f };
        float SoundsHeight{ 22.0f };
    };

    StrokeLaneLayout MakeStrokeLaneLayout(_In_ float width, _In_ float height, _In_ size_t steps) noexcept;
    float StepLeft(_In_ StrokeLaneLayout const& lane, _In_ size_t step) noexcept;
    float LevelY(_In_ StrokeLaneLayout const& lane, _In_ double percent) noexcept;
    double LevelAtY(_In_ StrokeLaneLayout const& lane, _In_ float y) noexcept;

    // How long each stroke sounds, in steps: to the next stroke when strings ring, the note
    // length otherwise, and a muted stroke briefly.
    struct StrokeSound
    {
        size_t Step{ 0 };
        double Steps{ 0.0 };
        bool Muted{ false };
        double Unit{ 1.0 };     // the steps a note length of 100 percent lasts
    };

    std::vector<StrokeSound> StrokeSounds(_In_ std::wstring_view pattern, _In_ bool ring, _In_ uint16_t noteLength);

    // How long each hit sounds: to the next hit when held, or the note length in percent of
    // unitSteps steps (a beat or a bar of them, say), or of the gap to the next hit when
    // unitSteps is 0, as a chord played as each one starts lasts until the next.
    std::vector<StrokeSound> HitSounds(_In_ std::wstring_view hits, _In_ bool hold, _In_ uint16_t noteLength, _In_ double unitSteps);

    float SoundLeft(_In_ StrokeLaneLayout const& lane, _In_ StrokeSound const& sound) noexcept;
    float SoundRight(_In_ StrokeLaneLayout const& lane, _In_ StrokeSound const& sound) noexcept;

    // The note length, in percent of a step (or of unitSteps steps), that puts the end of the
    // bar for step at x.
    uint16_t NoteLengthAt(_In_ StrokeLaneLayout const& lane, _In_ size_t step, _In_ float x, _In_ double unitSteps = 1.0) noexcept;

    enum class LanePart : uint8_t
    {
        Nothing = 0,
        Step,
        StrokesLevel,
        SoftLevel,
        NoteLength,
    };

    struct LaneHit
    {
        LanePart Part{ LanePart::Nothing };
        size_t Step{ 0 };
    };

    // What's under a point: a level's handle on the axis, the end of the first bar in the Sounds
    // row (lengthHandle, when there is one), or a step's column.
    LaneHit HitStrokeLane(
        _In_ StrokeLaneLayout const& lane,
        _In_ float x,
        _In_ float y,
        _In_ double strokesPercent,
        _In_ double softPercent,
        _In_ std::optional<float> lengthHandle) noexcept;

    // ---------------------------------------------------------------- the neck

    inline constexpr uint8_t NeckFretsShown = 12;
    inline constexpr uint8_t NeckWindowFrets = 4;
    inline constexpr uint8_t MostCapo = 9;
    inline constexpr uint8_t MostPosition = 9;

    struct NeckLayout
    {
        float Width{ 0 };
        float Height{ 0 };
        uint8_t Strings{ 6 };
        float Left{ 18.0f };
        float Right{ 8.0f };
        float Top{ 22.0f };
        float Bottom{ 18.0f };
        float Fret{ 1.0f };
        float StringGap{ 1.0f };
    };

    NeckLayout MakeNeckLayout(_In_ float width, _In_ float height, _In_ uint8_t strings) noexcept;
    float FretLineX(_In_ NeckLayout const& neck, _In_ int32_t fret) noexcept;
    float FretMiddleX(_In_ NeckLayout const& neck, _In_ int32_t fret) noexcept;
    float StringY(_In_ NeckLayout const& neck, _In_ uint8_t string) noexcept;

    // The capo sits on a fret's line; at 0 it waits at the nut. Position counts from the capo,
    // as the Strum's voicing does, so the shaded frets start at capo + position.
    uint8_t CapoAtX(_In_ NeckLayout const& neck, _In_ float x) noexcept;
    uint8_t ShapesFret(_In_ uint8_t capo, _In_ uint8_t position) noexcept;
    uint8_t PositionForWindowAt(_In_ NeckLayout const& neck, _In_ uint8_t capo, _In_ float x, _In_ float grabFrets) noexcept;

    enum class NeckPart : uint8_t
    {
        Nothing = 0,
        Capo,
        Window,
    };

    NeckPart HitNeck(_In_ NeckLayout const& neck, _In_ uint8_t capo, _In_ uint8_t position, _In_ float x, _In_ float y) noexcept;

    // A shape as frets above the capo, a string each from the one a down stroke hits first; -1
    // for a string that's muted.
    std::vector<int8_t> NeckShape(_In_ StrumInstrument instrument, _In_ std::vector<StrungNote> const& voiced, _In_ uint8_t capo);

    // An open shape uses an open string; any other is named by its lowest fret, counted from the nut.
    struct NeckShapeName
    {
        bool Open{ true };
        uint8_t Fret{ 0 };
    };

    NeckShapeName DescribeNeckShape(_In_ std::vector<int8_t> const& frets, _In_ uint8_t capo) noexcept;

    // ---------------------------------------------------------------- the strum curve

    // A string's note on the curve: when it sounds against the beat, in the strum's unit, and
    // how loud against the stroke (louder first strings). Bass on the beat pins the lowest to the
    // beat, with the rest after it.
    struct CurveDot
    {
        double At{ 0.0 };
        double Loudness{ 1.0 };
        bool Pinned{ false };
    };

    std::vector<CurveDot> StrumCurveDots(
        _In_ StrumShape shape,
        _In_ double bend,
        _In_ double spread,
        _In_ size_t strings,
        _In_ StrumLands lands,
        _In_ bool keepBass,
        _In_ double tilt);

    // The time the curve shows, from before the beat to after it, so a drag keeps its scale. lands
    // is the choice in use (StrumLandsInUse).
    struct CurveSpan
    {
        double From{ 0.0 };
        double To{ 1.0 };
    };

    CurveSpan StrumCurveSpan(_In_ StrumLands lands, _In_ double most) noexcept;

    // The dot that sets the strum time: the last one, or the first that strums when the last
    // lands on the beat.
    size_t StrumTimeDot(_In_ StrumLands lands, _In_ bool keepBass, _In_ size_t strings) noexcept;

    // The strum time that puts the time dot at "at", kept from 0 to most. lands is the choice in
    // use (StrumLandsInUse).
    double SpreadForTimeDot(_In_ StrumShape shape, _In_ double bend, _In_ StrumLands lands, _In_ double at, _In_ double most) noexcept;

    // The bend after the diamond is dragged by dx, dy pixels: right or up bends it more.
    uint8_t BendAfterDrag(_In_ uint8_t start, _In_ float dx, _In_ float dy) noexcept;
}
