// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "StrumLaneTests.h"

#include "SequenceStrum.h"
#include "StrumLane.h"

#include <cmath>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

void StrumLaneTests::ClicksCycleDownUpAndRing()
{
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'U'), static_cast<int32_t>(NextStrokeOnClick(L'D')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'-'), static_cast<int32_t>(NextStrokeOnClick(L'U')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'D'), static_cast<int32_t>(NextStrokeOnClick(L'-')));

    // Anything else starts the cycle again at Down.
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'D'), static_cast<int32_t>(NextStrokeOnClick(L'x')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'D'), static_cast<int32_t>(NextStrokeOnClick(L'3')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'D'), static_cast<int32_t>(NextStrokeOnClick(L'u')));
}

void StrumLaneTests::PaintAndTypingSetOneStepAndKeepTheLength()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"D-xU" }, SetStrumStep(L"D-DU", 2, L'x'));

    // A step past the end changes nothing.
    VERIFY_ARE_EQUAL(std::wstring{ L"D-DU" }, SetStrumStep(L"D-DU", 9, L'x'));

    // Every stroke the panel offers is a stroke the pattern keeps.
    for (auto const stroke : PaintStrokes)
    {
        VERIFY_ARE_EQUAL(std::wstring(1, stroke), CleanStrumPattern(SetStrumStep(L"D", 0, stroke)));
    }

    // Typed letters: the pattern's own, a few lower case ones taken as upper, and nothing else.
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'R'), static_cast<int32_t>(StrokeForTyped(L'r').value_or(L'?')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'x'), static_cast<int32_t>(StrokeForTyped(L'X').value_or(L'?')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'd'), static_cast<int32_t>(StrokeForTyped(L'd').value_or(L'?')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'-'), static_cast<int32_t>(StrokeForTyped(L'.').value_or(L'?')));
    VERIFY_IS_FALSE(StrokeForTyped(L'q').has_value());
    VERIFY_IS_FALSE(StrokeForTyped(L'5').has_value());
    VERIFY_IS_FALSE(StrokeForTyped(L'\x10').has_value());

    // Steps come and go one at a time, never below one or past the most a pattern has.
    VERIFY_ARE_EQUAL(std::wstring{ L"D--U" }, InsertStrumStep(L"D-U", 1));
    VERIFY_ARE_EQUAL(std::wstring{ L"DU" }, RemoveStrumStep(L"D-U", 1));
    VERIFY_ARE_EQUAL(std::wstring{ L"D" }, RemoveStrumStep(L"D", 0));

    std::wstring const full(MaximumStrumPattern, L'D');
    VERIFY_ARE_EQUAL(MaximumStrumPattern, InsertStrumStep(full, 0).size());

    VERIFY_IS_TRUE(PatternUses(L"D-R-", L"RT"));
    VERIFY_IS_FALSE(PatternUses(L"D-DU", L"RT"));
}

void StrumLaneTests::StepsAreFoundWhereTheyAreDrawn()
{
    auto const lane = MakeStrokeLaneLayout(790.0f, 214.0f, 16);

    for (size_t step = 0; step < 16; ++step)
    {
        auto const middle = StepLeft(lane, step) + lane.Cell / 2.0f;
        auto const hit = HitStrokeLane(lane, middle, lane.LaneTop + 20.0f, 80.0, 50.0, std::nullopt);
        VERIFY_ARE_EQUAL(static_cast<int32_t>(LanePart::Step), static_cast<int32_t>(hit.Part));
        VERIFY_ARE_EQUAL(step, hit.Step);
    }

    // The Sounds row belongs to its steps' columns too, and the last pixel to the last step.
    VERIFY_ARE_EQUAL(size_t{ 15 }, HitStrokeLane(lane, lane.Width - 0.5f, lane.SoundsTop + 5.0f, 80.0, 50.0, std::nullopt).Step);

    // The axis is only the level handles.
    VERIFY_ARE_EQUAL(static_cast<int32_t>(LanePart::Nothing), static_cast<int32_t>(HitStrokeLane(lane, 20.0f, lane.LaneTop + 1.0f, 80.0, 50.0, std::nullopt).Part));
}

void StrumLaneTests::LevelHandlesMapToPercentAndVelocity()
{
    auto const lane = MakeStrokeLaneLayout(790.0f, 214.0f, 8);

    for (double percent = 1; percent <= 100; percent += 7)
    {
        VERIFY_ARE_EQUAL(percent, LevelAtY(lane, LevelY(lane, percent)));
    }

    // Each handle is found on the axis, the nearer one when they're close.
    auto const strokes = HitStrokeLane(lane, 30.0f, LevelY(lane, 80.0), 80.0, 50.0, std::nullopt);
    VERIFY_ARE_EQUAL(static_cast<int32_t>(LanePart::StrokesLevel), static_cast<int32_t>(strokes.Part));
    auto const soft = HitStrokeLane(lane, 30.0f, LevelY(lane, 50.0) + 3.0f, 80.0, 50.0, std::nullopt);
    VERIFY_ARE_EQUAL(static_cast<int32_t>(LanePart::SoftLevel), static_cast<int32_t>(soft.Part));

    // Dragged off the top or bottom, a level stays from 1 to 100.
    VERIFY_ARE_EQUAL(100.0, LevelAtY(lane, -50.0f));
    VERIFY_ARE_EQUAL(1.0, LevelAtY(lane, 500.0f));

    // The same percent the old boxes showed, and back.
    VERIFY_ARE_EQUAL(80.0, PercentOfVelocity(VelocityOfPercent(80.0)));
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(65535), VelocityOfPercent(100.0));
    VERIFY_ARE_EQUAL(static_cast<uint16_t>(655), VelocityOfPercent(1.0));

    // The bars are as loud as the Strum plays each stroke.
    VERIFY_ARE_EQUAL(50000.0, StrokeVelocity(L'D', 50000, 30000));
    VERIFY_ARE_EQUAL(30000.0, StrokeVelocity(L'd', 50000, 30000));
    VERIFY_ARE_EQUAL(0.0, StrokeVelocity(L'-', 50000, 30000));
}

void StrumLaneTests::SoundsRingToTheNextStrokeOrTheNoteLength()
{
    auto const ringing = StrokeSounds(L"D-DU-x", true, 50);
    VERIFY_ARE_EQUAL(size_t{ 4 }, ringing.size());
    VERIFY_ARE_EQUAL(2.0, ringing[0].Steps);
    VERIFY_ARE_EQUAL(1.0, ringing[1].Steps);
    VERIFY_ARE_EQUAL(2.0, ringing[2].Steps);
    VERIFY_IS_TRUE(ringing[3].Muted);
    VERIFY_IS_TRUE(ringing[3].Steps < 1.0);

    auto const cut = StrokeSounds(L"D-DU", false, 50);
    VERIFY_ARE_EQUAL(0.5, cut[0].Steps);

    // Dragging the first bar's end gives back the length that draws it there.
    auto const lane = MakeStrokeLaneLayout(790.0f, 214.0f, 8);

    for (uint16_t const length : std::initializer_list<uint16_t>{ 20, 50, 75, 150 })
    {
        auto const sounds = StrokeSounds(L"D-DU", false, length);
        VERIFY_ARE_EQUAL(length, NoteLengthAt(lane, 0, SoundRight(lane, sounds[0])));
    }

    auto const handle = SoundRight(lane, cut[0]);
    VERIFY_ARE_EQUAL(static_cast<int32_t>(LanePart::NoteLength), static_cast<int32_t>(HitStrokeLane(lane, handle, lane.SoundsTop + 5.0f, 80.0, 50.0, handle).Part));
}

void StrumLaneTests::BeatNumbersAndHalfBeatsAreLabeled()
{
    constexpr int64_t Eighth = TicksPerQuarterNote / 2;
    VERIFY_ARE_EQUAL(1, StepBeatLabel(0, Eighth));
    VERIFY_ARE_EQUAL(0, StepBeatLabel(1, Eighth));
    VERIFY_ARE_EQUAL(2, StepBeatLabel(2, Eighth));

    // Sixteenths: only the beat and the "&".
    constexpr int64_t Sixteenth = TicksPerQuarterNote / 4;
    VERIFY_ARE_EQUAL(-1, StepBeatLabel(1, Sixteenth));
    VERIFY_ARE_EQUAL(0, StepBeatLabel(2, Sixteenth));

    // Half notes number the beats they start on.
    VERIFY_ARE_EQUAL(3, StepBeatLabel(1, TicksPerQuarterNote * 2));
}

void StrumLaneTests::TheCapoAndShadedFretsFollowThePointer()
{
    auto const neck = MakeNeckLayout(310.0f, 118.0f, 6);

    for (uint8_t capo = 0; capo <= MostCapo; ++capo)
    {
        VERIFY_ARE_EQUAL(capo, CapoAtX(neck, FretLineX(neck, capo) + 2.0f));
        VERIFY_ARE_EQUAL(static_cast<int32_t>(NeckPart::Capo), static_cast<int32_t>(HitNeck(neck, capo, 3, FretLineX(neck, capo), 50.0f)));
    }

    // Off the end of the neck, the capo stops at its highest fret.
    VERIFY_ARE_EQUAL(MostCapo, CapoAtX(neck, neck.Width));

    // The shaded frets start at the capo, and the position counts from it.
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(5), ShapesFret(2, 3));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(NeckPart::Window), static_cast<int32_t>(HitNeck(neck, 2, 3, FretMiddleX(neck, 7), 50.0f)));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(NeckPart::Nothing), static_cast<int32_t>(HitNeck(neck, 2, 3, FretMiddleX(neck, 11), 50.0f)));

    // Grabbed one fret into the window and moved to fret 7, it starts at fret 6: position 4 above a capo on 2.
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(4), PositionForWindowAt(neck, 2, FretLineX(neck, 7), 1.0f));

    // It can't go below the capo.
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0), PositionForWindowAt(neck, 5, FretLineX(neck, 1), 0.0f));
}

void StrumLaneTests::TheNeckShowsTheVoicedShape()
{
    // C major, low on the neck: x32010, an open shape.
    auto const c = NeckShape(StrumInstrument::Guitar, VoiceChord(StrumInstrument::Guitar, { 0, 4, 7 }, 0, {}, 0, 0), 0);
    VERIFY_ARE_EQUAL(size_t{ 6 }, c.size());
    VERIFY_ARE_EQUAL(-1, static_cast<int32_t>(c[0]));
    VERIFY_ARE_EQUAL(3, static_cast<int32_t>(c[1]));
    VERIFY_ARE_EQUAL(0, static_cast<int32_t>(c[3]));
    VERIFY_IS_TRUE(DescribeNeckShape(c, 0).Open);

    // D major with a capo on 2 is the same shape, counted from the capo.
    auto const d = NeckShape(StrumInstrument::Guitar, VoiceChord(StrumInstrument::Guitar, { 2, 6, 9 }, 2, {}, 2, 0), 2);
    VERIFY_IS_TRUE(c == d);

    // A shape with no open string is named by its lowest fret from the nut.
    std::vector<int8_t> const barre{ 1, 3, 3, 2, 1, 1 };
    VERIFY_IS_FALSE(DescribeNeckShape(barre, 0).Open);
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(3), DescribeNeckShape(barre, 2).Fret);
}

void StrumLaneTests::TheTimeDotSetsTheStrumTimeForEachBeatChoice()
{
    constexpr double Most = 150.0;

    for (auto const lands : { StrumLands::First, StrumLands::Middle, StrumLands::Last })
    {
        for (auto const keepBass : { false, true })
        {
            auto const dots = StrumCurveDots(StrumShape::SpeedingUp, 0.5, 40.0, 6, lands, keepBass, 20.0);
            auto const timeDot = StrumTimeDot(lands, keepBass, 6);
            auto const inUse = StrumLandsInUse(lands, keepBass);
            VERIFY_ARE_EQUAL(40.0, SpreadForTimeDot(StrumShape::SpeedingUp, 0.5, inUse, dots[timeDot].At, Most));

            // The dot it sets is inside the time the curve shows.
            auto const span = StrumCurveSpan(inUse, Most);
            VERIFY_IS_TRUE(dots[timeDot].At >= span.From && dots[timeDot].At <= span.To);

            // Bass on the beat pins the lowest string to the beat, puts every other one after it
            // whatever On the beat says, and the last at the strum time.
            VERIFY_ARE_EQUAL(keepBass, dots[0].Pinned);

            if (keepBass)
            {
                VERIFY_ARE_EQUAL(0.0, dots[0].At);
                VERIFY_ARE_EQUAL(size_t{ 5 }, timeDot);
                VERIFY_ARE_EQUAL(40.0, dots.back().At);

                for (size_t i = 1; i < dots.size(); ++i)
                {
                    VERIFY_IS_TRUE(dots[i].At > dots[i - 1].At);
                }
            }
        }
    }

    // The first note lands on the beat; the last lands on it when that's chosen.
    VERIFY_ARE_EQUAL(0.0, StrumCurveDots(StrumShape::Even, 0.5, 40.0, 6, StrumLands::First, false, 0.0).front().At);
    VERIFY_ARE_EQUAL(0.0, StrumCurveDots(StrumShape::Even, 0.5, 40.0, 6, StrumLands::Last, false, 0.0).back().At);

    // Louder first strings make the first dot louder than the last.
    auto const tilted = StrumCurveDots(StrumShape::Even, 0.5, 40.0, 6, StrumLands::First, false, 30.0);
    VERIFY_IS_TRUE(tilted.front().Loudness > tilted.back().Loudness);

    // Dragging the diamond right or up bends more, and it stays from 0 to 100.
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(60), BendAfterDrag(50, 10.0f, -10.0f));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(100), BendAfterDrag(90, 200.0f, 0.0f));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0), BendAfterDrag(10, 0.0f, 200.0f));

    // Past the most the curve shows, the time stops there.
    VERIFY_ARE_EQUAL(Most, SpreadForTimeDot(StrumShape::Even, 0.5, StrumLands::First, 500.0, Most));
}

void StrumLaneTests::TheLaneShowsBlockChordsHits()
{
    // A click goes Hit, Soft hit, Nothing new; typing takes the pattern's letters and h and s.
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'x'), static_cast<int32_t>(NextStepOnClick(LaneMode::Hits, L'X')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'-'), static_cast<int32_t>(NextStepOnClick(LaneMode::Hits, L'x')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'X'), static_cast<int32_t>(NextStepOnClick(LaneMode::Hits, L'-')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'U'), static_cast<int32_t>(NextStepOnClick(LaneMode::Strokes, L'D')));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'X'), static_cast<int32_t>(StepForTyped(LaneMode::Hits, L'h').value_or(0)));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'x'), static_cast<int32_t>(StepForTyped(LaneMode::Hits, L's').value_or(0)));
    VERIFY_ARE_EQUAL(static_cast<int32_t>(L'-'), static_cast<int32_t>(StepForTyped(LaneMode::Hits, L'.').value_or(0)));
    VERIFY_IS_FALSE(StepForTyped(LaneMode::Hits, L'D').has_value());

    // An x is a soft hit here, not a muted stroke, and plays at the Soft level.
    VERIFY_ARE_EQUAL(static_cast<int>(StrokeGlyph::Hit), static_cast<int>(LookOfStep(LaneMode::Hits, L'x').Glyph));
    VERIFY_IS_TRUE(LookOfStep(LaneMode::Hits, L'x').Soft);
    VERIFY_ARE_EQUAL(static_cast<int>(StrokeGlyph::Muted), static_cast<int>(LookOfStep(LaneMode::Strokes, L'x').Glyph));
    VERIFY_ARE_EQUAL(30000.0, StepVelocity(LaneMode::Hits, L'x', 52000, 30000));
    VERIFY_ARE_EQUAL(52000.0, StepVelocity(LaneMode::Hits, L'X', 52000, 30000));
    VERIFY_ARE_EQUAL(0.0, StepVelocity(LaneMode::Hits, L'-', 52000, 30000));

    // Another rhythm's hits, from where they start; one past the steps is left out.
    VERIFY_ARE_EQUAL(std::wstring{ L"X---X---" }, HitsFromStarts({ 0, 960, 1920 }, 240, 8));
    VERIFY_ARE_EQUAL(std::wstring{ L"X-X-" }, HitsFromStarts({ 0, 500, -10 }, 240, 4));

    // Held, a hit sounds to the next; otherwise its length of a beat (2 steps), or of the gap to
    // the next hit for a chord as each one starts.
    auto sounds = HitSounds(L"X-x---X-", true, 50, 2.0);
    VERIFY_ARE_EQUAL(size_t{ 3 }, sounds.size());
    VERIFY_ARE_EQUAL(2.0, sounds[0].Steps);
    VERIFY_ARE_EQUAL(4.0, sounds[1].Steps);
    VERIFY_ARE_EQUAL(2.0, sounds[2].Steps);

    sounds = HitSounds(L"X-x---X-", false, 50, 2.0);
    VERIFY_ARE_EQUAL(1.0, sounds[1].Steps);
    VERIFY_ARE_EQUAL(2.0, sounds[1].Unit);

    sounds = HitSounds(L"X---X-", false, 50, 0.0);
    VERIFY_ARE_EQUAL(2.0, sounds[0].Steps);
    VERIFY_ARE_EQUAL(1.0, sounds[1].Steps);

    // Dragging a bar's end sets the length in percent of its unit.
    auto const lane = MakeStrokeLaneLayout(46.0f + 8 * 40.0f, 200.0f, 8);
    auto const end = StepLeft(lane, 0) + 4.0f + 2.0f * 40.0f - 8.0f;
    VERIFY_ARE_EQUAL(uint16_t{ 100 }, NoteLengthAt(lane, 0, end, 2.0));
    VERIFY_ARE_EQUAL(uint16_t{ 200 }, NoteLengthAt(lane, 0, end));
}
