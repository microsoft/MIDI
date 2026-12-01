// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "StrumLane.h"

#include <algorithm>
#include <cmath>

namespace midisequencer
{
    namespace
    {
        // Room under the cells for the Sounds row, and between them.
        constexpr float SoundsRoom = 58.0f;
        constexpr float SoundsGap = 10.0f;

        // How close the pointer has to be to grab a handle.
        constexpr float LevelGrab = 9.0f;
        constexpr float LengthGrab = 6.0f;
        constexpr float CapoGrab = 8.0f;

        // A muted stroke lasts about 25 ms; shown as a fifth of a step.
        constexpr double MutedSteps = 0.2;

        constexpr uint16_t LeastNoteLength = 1;
        constexpr uint16_t MostNoteLength = 1600;
    }

    // ---------------------------------------------------------------- strokes

    _Use_decl_annotations_
    StrokeLook LookOfStroke(wchar_t stroke) noexcept
    {
        switch (stroke)
        {
        case L'D': return { StrokeGlyph::Down, false, 0 };
        case L'd': return { StrokeGlyph::Down, true, 0 };
        case L'U': return { StrokeGlyph::Up, false, 0 };
        case L'u': return { StrokeGlyph::Up, true, 0 };
        case L'x':
        case L'X': return { StrokeGlyph::Muted, false, 0 };
        case L'R': return { StrokeGlyph::Rasgueado, false, 0 };
        case L'T': return { StrokeGlyph::Tremolo, false, 0 };
        case L'B': return { StrokeGlyph::Bass, false, 0 };
        case L'P': return { StrokeGlyph::Pinch, false, 0 };
        case L'G': return { StrokeGlyph::GlissandoUp, false, 0 };
        case L'g': return { StrokeGlyph::GlissandoDown, false, 0 };
        case L'1': case L'2': case L'3': case L'4': return { StrokeGlyph::String, false, static_cast<uint8_t>(stroke - L'0') };
        default: return {};
        }
    }

    _Use_decl_annotations_
    double StrokeVelocity(wchar_t stroke, uint16_t normal, uint16_t soft) noexcept
    {
        auto const high = static_cast<double>(normal);
        auto const low = static_cast<double>(soft);

        // The same as the Strum plays them (SequenceStrum.cpp); an R ends at its loudest.
        switch (stroke)
        {
        case L'D': case L'B': case L'P': case L'R': return high;
        case L'd': return low;
        case L'U': return high * 0.85;
        case L'u': return low * 0.85;
        case L'x': case L'X': return low * 0.7;
        case L'1': case L'2': case L'3': case L'4': return high * 0.85;
        case L'G': case L'g': case L'T': return high * 0.8;
        default: return 0.0;
        }
    }

    _Use_decl_annotations_
    wchar_t NextStrokeOnClick(wchar_t stroke) noexcept
    {
        switch (stroke)
        {
        case L'D': return L'U';
        case L'U': return L'-';
        default: return L'D';
        }
    }

    _Use_decl_annotations_
    std::optional<wchar_t> StrokeForTyped(wchar_t typed) noexcept
    {
        switch (typed)
        {
        case L'D': case L'U': case L'd': case L'u': case L'x': case L'R': case L'T': case L'B': case L'P':
        case L'G': case L'g': case L'1': case L'2': case L'3': case L'4': case L'-':
            return typed;
        case L'X': return L'x';
        case L'r': return L'R';
        case L't': return L'T';
        case L'b': return L'B';
        case L'p': return L'P';
        case L'.': return L'-';
        default: return std::nullopt;
        }
    }

    _Use_decl_annotations_
    std::wstring SetStrumStep(std::wstring_view pattern, size_t step, wchar_t stroke)
    {
        std::wstring changed{ pattern.substr(0, std::min(pattern.size(), MaximumStrumPattern)) };

        if (step < changed.size())
        {
            changed[step] = stroke;
        }

        return changed;
    }

    _Use_decl_annotations_
    std::wstring InsertStrumStep(std::wstring_view pattern, size_t at)
    {
        std::wstring changed{ pattern.substr(0, std::min(pattern.size(), MaximumStrumPattern)) };

        if (changed.size() < MaximumStrumPattern)
        {
            changed.insert(changed.begin() + static_cast<std::ptrdiff_t>(std::min(at, changed.size())), L'-');
        }

        return changed;
    }

    _Use_decl_annotations_
    std::wstring RemoveStrumStep(std::wstring_view pattern, size_t at)
    {
        std::wstring changed{ pattern.substr(0, std::min(pattern.size(), MaximumStrumPattern)) };

        if (changed.size() > 1 && at < changed.size())
        {
            changed.erase(changed.begin() + static_cast<std::ptrdiff_t>(at));
        }

        return changed;
    }

    _Use_decl_annotations_
    bool PatternUses(std::wstring_view pattern, std::wstring_view strokes) noexcept
    {
        return pattern.find_first_of(strokes) != std::wstring_view::npos;
    }

    // ---------------------------------------------------------------- the lane's two kinds of step

    _Use_decl_annotations_
    StrokeLook LookOfStep(LaneMode mode, wchar_t step) noexcept
    {
        if (mode == LaneMode::Strokes)
        {
            return LookOfStroke(step);
        }

        switch (step)
        {
        case L'X': return { StrokeGlyph::Hit, false, 0 };
        case L'x': return { StrokeGlyph::Hit, true, 0 };
        default: return {};
        }
    }

    _Use_decl_annotations_
    double StepVelocity(LaneMode mode, wchar_t step, uint16_t normal, uint16_t soft) noexcept
    {
        if (mode == LaneMode::Strokes)
        {
            return StrokeVelocity(step, normal, soft);
        }

        // As Block chords plays them.
        switch (step)
        {
        case L'X': return static_cast<double>(normal);
        case L'x': return static_cast<double>(soft);
        default: return 0.0;
        }
    }

    _Use_decl_annotations_
    wchar_t NextStepOnClick(LaneMode mode, wchar_t step) noexcept
    {
        if (mode == LaneMode::Strokes)
        {
            return NextStrokeOnClick(step);
        }

        switch (step)
        {
        case L'X': return L'x';
        case L'x': return L'-';
        default: return L'X';
        }
    }

    _Use_decl_annotations_
    std::optional<wchar_t> StepForTyped(LaneMode mode, wchar_t typed) noexcept
    {
        if (mode == LaneMode::Strokes)
        {
            return StrokeForTyped(typed);
        }

        switch (typed)
        {
        case L'X': case L'H': case L'h': return L'X';
        case L'x': case L'S': case L's': return L'x';
        case L'-': case L'.': return L'-';
        default: return std::nullopt;
        }
    }

    _Use_decl_annotations_
    std::wstring HitsFromStarts(std::vector<int64_t> const& starts, int64_t stepTicks, size_t steps)
    {
        steps = std::clamp<size_t>(steps, 1, MaximumStrumPattern);
        std::wstring hits(steps, L'-');

        if (stepTicks <= 0)
        {
            return hits;
        }

        for (auto const start : starts)
        {
            if (start < 0)
            {
                continue;
            }

            auto const step = static_cast<size_t>(start / stepTicks);

            if (step < steps)
            {
                hits[step] = L'X';
            }
        }

        return hits;
    }

    // ---------------------------------------------------------------- loudness levels

    _Use_decl_annotations_
    double PercentOfVelocity(uint16_t velocity) noexcept
    {
        return std::round(static_cast<double>(velocity) / 655.35);
    }

    _Use_decl_annotations_
    uint16_t VelocityOfPercent(double percent) noexcept
    {
        if (!std::isfinite(percent))
        {
            percent = 1.0;
        }

        return static_cast<uint16_t>(std::clamp(std::lround(std::clamp(percent, 1.0, 100.0) * 655.35), 512L, 65535L));
    }

    // ---------------------------------------------------------------- the lane

    _Use_decl_annotations_
    int32_t StepBeatLabel(size_t step, int64_t stepTicks) noexcept
    {
        if (stepTicks <= 0)
        {
            return -1;
        }

        auto const tick = static_cast<int64_t>(step) * stepTicks;

        if (tick % TicksPerQuarterNote == 0)
        {
            return static_cast<int32_t>(tick / TicksPerQuarterNote) + 1;
        }

        return tick % (TicksPerQuarterNote / 2) == 0 ? 0 : -1;
    }

    _Use_decl_annotations_
    StrokeLaneLayout MakeStrokeLaneLayout(float width, float height, size_t steps) noexcept
    {
        StrokeLaneLayout lane{};
        lane.Width = std::max(width, lane.Axis + 1.0f);
        lane.Height = std::max(height, lane.LaneTop + SoundsRoom + 8.0f);
        lane.Steps = std::max<size_t>(1, steps);
        lane.Cell = (lane.Width - lane.Axis) / static_cast<float>(lane.Steps);
        lane.LaneHeight = lane.Height - lane.LaneTop - SoundsRoom;
        lane.SoundsTop = lane.LaneTop + lane.LaneHeight + SoundsGap;
        return lane;
    }

    _Use_decl_annotations_
    float StepLeft(StrokeLaneLayout const& lane, size_t step) noexcept
    {
        return lane.Axis + static_cast<float>(step) * lane.Cell;
    }

    _Use_decl_annotations_
    float LevelY(StrokeLaneLayout const& lane, double percent) noexcept
    {
        auto const p = static_cast<float>(std::clamp(percent, 0.0, 100.0));
        return lane.LaneTop + lane.LaneHeight - 4.0f - (lane.LaneHeight - 8.0f) * p / 100.0f;
    }

    _Use_decl_annotations_
    double LevelAtY(StrokeLaneLayout const& lane, float y) noexcept
    {
        auto const span = std::max(1.0f, lane.LaneHeight - 8.0f);
        auto const percent = (lane.LaneTop + lane.LaneHeight - 4.0f - y) / span * 100.0f;
        return std::clamp(std::round(static_cast<double>(percent)), 1.0, 100.0);
    }

    _Use_decl_annotations_
    std::vector<StrokeSound> StrokeSounds(std::wstring_view pattern, bool ring, uint16_t noteLength)
    {
        std::vector<size_t> starts{};

        for (size_t i = 0; i < pattern.size() && i < MaximumStrumPattern; ++i)
        {
            if (LookOfStroke(pattern[i]).Glyph != StrokeGlyph::Ring)
            {
                starts.push_back(i);
            }
        }

        auto const steps = std::min(pattern.size(), MaximumStrumPattern);
        std::vector<StrokeSound> sounds{};

        for (size_t n = 0; n < starts.size(); ++n)
        {
            auto const step = starts[n];
            auto const next = n + 1 < starts.size() ? starts[n + 1] : steps;
            auto const muted = LookOfStroke(pattern[step]).Glyph == StrokeGlyph::Muted;

            StrokeSound sound{};
            sound.Step = step;
            sound.Muted = muted;
            sound.Steps = muted ? MutedSteps : ring ? static_cast<double>(next - step) : static_cast<double>(std::clamp(noteLength, LeastNoteLength, MostNoteLength)) / 100.0;
            sounds.push_back(sound);
        }

        return sounds;
    }

    _Use_decl_annotations_
    std::vector<StrokeSound> HitSounds(std::wstring_view hits, bool hold, uint16_t noteLength, double unitSteps)
    {
        auto const steps = std::min(hits.size(), MaximumStrumPattern);
        std::vector<size_t> starts{};

        for (size_t i = 0; i < steps; ++i)
        {
            if (LookOfStep(LaneMode::Hits, hits[i]).Glyph == StrokeGlyph::Hit)
            {
                starts.push_back(i);
            }
        }

        auto const length = static_cast<double>(std::clamp(noteLength, LeastNoteLength, MostNoteLength)) / 100.0;
        std::vector<StrokeSound> sounds{};

        for (size_t n = 0; n < starts.size(); ++n)
        {
            auto const step = starts[n];
            auto const gap = static_cast<double>((n + 1 < starts.size() ? starts[n + 1] : steps) - step);

            StrokeSound sound{};
            sound.Step = step;
            sound.Unit = std::isfinite(unitSteps) && unitSteps > 0.0 ? unitSteps : gap;
            sound.Steps = hold ? gap : length * sound.Unit;
            sounds.push_back(sound);
        }

        return sounds;
    }

    _Use_decl_annotations_
    float SoundLeft(StrokeLaneLayout const& lane, StrokeSound const& sound) noexcept
    {
        return StepLeft(lane, sound.Step) + 4.0f;
    }

    _Use_decl_annotations_
    float SoundRight(StrokeLaneLayout const& lane, StrokeSound const& sound) noexcept
    {
        return SoundLeft(lane, sound) + std::max(6.0f, static_cast<float>(sound.Steps) * lane.Cell - 8.0f);
    }

    _Use_decl_annotations_
    uint16_t NoteLengthAt(StrokeLaneLayout const& lane, size_t step, float x, double unitSteps) noexcept
    {
        auto const left = StepLeft(lane, step) + 4.0f;
        auto const unit = std::isfinite(unitSteps) && unitSteps > 0.0 ? static_cast<float>(unitSteps) : 1.0f;
        auto const percent = (x - left + 8.0f) / std::max(1.0f, lane.Cell * unit) * 100.0f;
        return static_cast<uint16_t>(std::clamp(std::lround(percent), static_cast<long>(LeastNoteLength), static_cast<long>(MostNoteLength)));
    }

    _Use_decl_annotations_
    LaneHit HitStrokeLane(StrokeLaneLayout const& lane, float x, float y, double strokesPercent, double softPercent, std::optional<float> lengthHandle) noexcept
    {
        if (lengthHandle.has_value() && std::abs(x - *lengthHandle) <= LengthGrab && y >= lane.SoundsTop - 4.0f && y <= lane.SoundsTop + lane.SoundsHeight + 4.0f)
        {
            return { LanePart::NoteLength, 0 };
        }

        if (x < lane.Axis)
        {
            auto const toStrokes = std::abs(y - LevelY(lane, strokesPercent));
            auto const toSoft = std::abs(y - LevelY(lane, softPercent));

            if (std::min(toStrokes, toSoft) > LevelGrab)
            {
                return {};
            }

            return { toStrokes <= toSoft ? LanePart::StrokesLevel : LanePart::SoftLevel, 0 };
        }

        if (x >= lane.Width || y < 0.0f || y > lane.Height)
        {
            return {};
        }

        auto const step = static_cast<size_t>(std::max(0.0f, (x - lane.Axis) / lane.Cell));
        return { LanePart::Step, std::min(step, lane.Steps - 1) };
    }

    // ---------------------------------------------------------------- the neck

    _Use_decl_annotations_
    NeckLayout MakeNeckLayout(float width, float height, uint8_t strings) noexcept
    {
        NeckLayout neck{};
        neck.Width = std::max(width, neck.Left + neck.Right + 1.0f);
        neck.Height = std::max(height, neck.Top + neck.Bottom + 1.0f);
        neck.Strings = std::max<uint8_t>(2, strings);
        neck.Fret = (neck.Width - neck.Left - neck.Right) / static_cast<float>(NeckFretsShown);
        neck.StringGap = (neck.Height - neck.Top - neck.Bottom) / static_cast<float>(neck.Strings - 1);
        return neck;
    }

    _Use_decl_annotations_
    float FretLineX(NeckLayout const& neck, int32_t fret) noexcept
    {
        return neck.Left + static_cast<float>(fret) * neck.Fret;
    }

    _Use_decl_annotations_
    float FretMiddleX(NeckLayout const& neck, int32_t fret) noexcept
    {
        return neck.Left + (static_cast<float>(fret) - 0.5f) * neck.Fret;
    }

    _Use_decl_annotations_
    float StringY(NeckLayout const& neck, uint8_t string) noexcept
    {
        return neck.Height - neck.Bottom - static_cast<float>(string) * neck.StringGap;
    }

    _Use_decl_annotations_
    uint8_t CapoAtX(NeckLayout const& neck, float x) noexcept
    {
        auto const fret = std::lround((x - neck.Left) / std::max(1.0f, neck.Fret));
        return static_cast<uint8_t>(std::clamp(fret, 0L, static_cast<long>(MostCapo)));
    }

    _Use_decl_annotations_
    uint8_t ShapesFret(uint8_t capo, uint8_t position) noexcept
    {
        return static_cast<uint8_t>(std::min<uint8_t>(capo, MostCapo) + std::min<uint8_t>(position, MostPosition));
    }

    _Use_decl_annotations_
    uint8_t PositionForWindowAt(NeckLayout const& neck, uint8_t capo, float x, float grabFrets) noexcept
    {
        auto const fret = std::lround((x - neck.Left) / std::max(1.0f, neck.Fret) - grabFrets);
        return static_cast<uint8_t>(std::clamp(fret - static_cast<long>(capo), 0L, static_cast<long>(MostPosition)));
    }

    _Use_decl_annotations_
    NeckPart HitNeck(NeckLayout const& neck, uint8_t capo, uint8_t position, float x, float y) noexcept
    {
        if (y < 0.0f || y > neck.Height)
        {
            return NeckPart::Nothing;
        }

        if (std::abs(x - FretLineX(neck, capo)) <= CapoGrab)
        {
            return NeckPart::Capo;
        }

        auto const from = std::min<int32_t>(ShapesFret(capo, position), NeckFretsShown - 1);
        auto const to = std::min<int32_t>(from + NeckWindowFrets, NeckFretsShown);

        if (x >= FretLineX(neck, from) && x <= FretLineX(neck, to))
        {
            return NeckPart::Window;
        }

        return NeckPart::Nothing;
    }

    _Use_decl_annotations_
    std::vector<int8_t> NeckShape(StrumInstrument instrument, std::vector<StrungNote> const& voiced, uint8_t capo)
    {
        auto const strings = InstrumentStrings(instrument);
        std::vector<int8_t> frets(strings, static_cast<int8_t>(-1));

        for (auto const& note : voiced)
        {
            if (note.String >= strings)
            {
                continue;
            }

            auto const fret = static_cast<int32_t>(note.Number) - static_cast<int32_t>(OpenStringNote(instrument, note.String)) - static_cast<int32_t>(capo);

            if (fret >= 0 && fret <= 24)
            {
                frets[note.String] = static_cast<int8_t>(fret);
            }
        }

        return frets;
    }

    _Use_decl_annotations_
    NeckShapeName DescribeNeckShape(std::vector<int8_t> const& frets, uint8_t capo) noexcept
    {
        int32_t lowest{ 99 };
        bool open{ false };

        for (auto const fret : frets)
        {
            if (fret == 0)
            {
                open = true;
            }
            else if (fret > 0)
            {
                lowest = std::min<int32_t>(lowest, fret);
            }
        }

        if (open || lowest == 99)
        {
            return { true, capo };
        }

        return { false, static_cast<uint8_t>(lowest + capo) };
    }

    // ---------------------------------------------------------------- the strum curve

    _Use_decl_annotations_
    std::vector<CurveDot> StrumCurveDots(StrumShape shape, double bend, double spread, size_t strings, StrumLands lands, bool keepBass, double tilt)
    {
        strings = std::max<size_t>(2, strings);
        bend = std::clamp(bend, 0.0, 1.0);
        auto const lean = std::clamp(tilt, -50.0, 50.0) / 100.0;

        // As a stroke plays (SequenceStrum.cpp): the shift is worked out from the middle of the
        // shape. Bass on the beat pins the lowest string to the beat and puts the rest after it,
        // so On the beat doesn't apply.
        auto const kept = keepBass && strings > 1;
        lands = StrumLandsInUse(lands, kept);

        auto const shift = lands == StrumLands::Middle ? -spread * StrumCurve(shape, 0.5, bend)
            : lands == StrumLands::Last ? -spread
            : 0.0;

        std::vector<CurveDot> dots{};

        for (size_t i = 0; i < strings; ++i)
        {
            auto const pinned = kept && i == 0;
            auto const x = static_cast<double>(i) / static_cast<double>(strings - 1);

            CurveDot dot{};
            dot.Pinned = pinned;
            dot.At = pinned ? 0.0 : spread * StrumCurve(shape, x, bend) + shift;
            dot.Loudness = 1.0 + lean * (1.0 - 2.0 * x);
            dots.push_back(dot);
        }

        return dots;
    }

    _Use_decl_annotations_
    CurveSpan StrumCurveSpan(StrumLands lands, double most) noexcept
    {
        most = std::max(1.0, most);

        switch (lands)
        {
        case StrumLands::Middle: return { -most, most };
        case StrumLands::Last: return { -most, most * 0.25 };
        default: return { -most * 0.25, most };
        }
    }

    _Use_decl_annotations_
    size_t StrumTimeDot(StrumLands lands, bool keepBass, size_t strings) noexcept
    {
        strings = std::max<size_t>(2, strings);
        return StrumLandsInUse(lands, keepBass) == StrumLands::Last ? 0 : strings - 1;
    }

    _Use_decl_annotations_
    double SpreadForTimeDot(StrumShape shape, double bend, StrumLands lands, double at, double most) noexcept
    {
        double per{ 1.0 };

        switch (lands)
        {
        case StrumLands::Middle:
            per = std::max(0.05, 1.0 - StrumCurve(shape, 0.5, std::clamp(bend, 0.0, 1.0)));
            break;

        case StrumLands::Last:
            per = -1.0;
            break;

        default:
            break;
        }

        return std::clamp(std::round(at / per), 0.0, std::max(0.0, most));
    }

    _Use_decl_annotations_
    uint8_t BendAfterDrag(uint8_t start, float dx, float dy) noexcept
    {
        auto const bend = std::lround(static_cast<double>(start) + (static_cast<double>(dx) - static_cast<double>(dy)) * 0.5);
        return static_cast<uint8_t>(std::clamp(bend, 0L, 100L));
    }
}
