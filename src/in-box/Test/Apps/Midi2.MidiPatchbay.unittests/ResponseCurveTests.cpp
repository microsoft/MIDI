// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ResponseCurveTests.h"
#include "TestMessages.h"

#include "PatchSerializer.h"
#include "ProcessingBlock.h"
#include "ResponseCurve.h"
#include "ResponseCurveStep.h"
#include "RouteGraph.h"
#include "StatefulBlocks.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

using namespace midipatchbay;
using namespace patchbaytests;
using midiapp::CurveLine;
using midiapp::CurvePoint;
using midiapp::CurvePreset;

namespace
{
    constexpr uint8_t NoteOff = 0x8;
    constexpr uint8_t NoteOn = 0x9;
    constexpr uint8_t PolyPressure = 0xA;
    constexpr uint8_t ControlChange = 0xB;
    constexpr uint8_t ChannelPressure = 0xD;

    bool Near(double a, double b, double tolerance = 1.0e-9)
    {
        return std::abs(a - b) <= tolerance;
    }

    CurvePoint Corner(double in, double out)
    {
        CurvePoint point{};
        point.In = in;
        point.Out = out;
        return point;
    }

    CurvePoint Smooth(double in, double out)
    {
        auto point = Corner(in, out);
        point.Line = CurveLine::Smooth;
        return point;
    }

    ResponseCurveSettings Settings(CurveReshape reshape, std::vector<CurvePoint> points)
    {
        ResponseCurveSettings settings{};
        settings.Reshape = reshape;
        settings.Curves[0].Points = std::move(points);

        NormalizeResponseCurveSettings(settings);
        return settings;
    }

    Message Run(ResponseCurveSettings const& settings, Message message)
    {
        ApplyResponseCurves(settings, message.Words.data(), message.Count);
        return message;
    }

    // Records what reaches each destination.
    class Sink : public RouteSink
    {
    public:
        explicit Sink(_In_ RouteGraph const& graph) :
            m_graph(graph),
            m_states(std::make_unique<BlockState[]>((std::max)(graph.States.size(), size_t{ 1 })))
        {
            for (size_t i = 0; i < graph.States.size(); i++)
            {
                PrepareBlockState(graph.States[i].Kind, m_states[i]);
            }
        }

        std::vector<std::pair<std::wstring, Message>> Sent{};

        void CountLink(uint32_t) noexcept override {}
        void CountBlock(uint32_t, bool) noexcept override {}
        void Throttle(uint32_t, uint32_t const*, uint8_t) noexcept override {}
        void Clock(uint32_t, uint32_t const*, uint8_t) noexcept override {}
        LogicValue Memory(uint32_t) noexcept override { return {}; }
        void ChangeMemory(uint32_t, SetMemorySettings const&, LogicValue const&) noexcept override {}

        void Send(_In_ uint32_t leaf, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept override
        {
            Message message{};
            std::copy_n(words, wordCount, message.Words.begin());
            message.Count = wordCount;

            Sent.emplace_back(m_graph.Leaves[leaf].DestinationDeviceId, message);
        }

        BlockState* StateOf(_In_ uint32_t state) noexcept override
        {
            return state < m_graph.States.size() ? &m_states[state] : nullptr;
        }

    private:
        RouteGraph const& m_graph;
        std::unique_ptr<BlockState[]> m_states{};
    };
}

// ------------------------------------------------------------------------------------ the curve

void ResponseCurveTests::AStraightCurveGivesBackItsInput()
{
    auto const points = midiapp::StraightCurve();

    VERIFY_IS_TRUE(midiapp::IsStraightCurve(points));

    for (int i = 0; i <= 100; i++)
    {
        auto const input = i / 100.0;

        VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(points, input), input));
    }

    auto const compiled = midiapp::CompileCurve(points, true);

    for (int value = 0; value < 128; value++)
    {
        VERIFY_ARE_EQUAL(value, static_cast<int>(compiled.MapSevenBit(static_cast<uint8_t>(value))));
    }

    // A point off the diagonal, or a handle, is not straight.
    VERIFY_IS_FALSE(midiapp::IsStraightCurve({ Corner(0, 0), Corner(0.5, 0.6), Corner(1, 1) }));
    VERIFY_IS_FALSE(midiapp::IsStraightCurve(midiapp::CurvePresetPoints(CurvePreset::HeavierTouch)));

    // An input outside the graph, or not a number, still gets an answer.
    VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(points, 5.0), 1.0));
    VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(points, -5.0), 0.0));
    VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(points, std::nan("")), 0.0));
}

void ResponseCurveTests::HeavierAndLighterTouchAreExact()
{
    auto const heavier = midiapp::CurvePresetPoints(CurvePreset::HeavierTouch);
    auto const lighter = midiapp::CurvePresetPoints(CurvePreset::LighterTouch);

    // Two handles a third of the way along make a cubic that is exactly in x in, and its mirror
    // is exactly the square root.
    for (int step = 0; step <= 127; step++)
    {
        auto const input = step / 127.0;

        VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(heavier, input), input * input, 1.0e-9));
        VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(lighter, input), std::sqrt(input), 1.0e-6));
    }

    auto const table = midiapp::CompileCurve(heavier, true);

    VERIFY_ARE_EQUAL(0, static_cast<int>(table.MapSevenBit(0)));
    VERIFY_ARE_EQUAL(32, static_cast<int>(table.MapSevenBit(64)));
    VERIFY_ARE_EQUAL(127, static_cast<int>(table.MapSevenBit(127)));
}

void ResponseCurveTests::SmoothPointsNeverGoPastTheirNeighbors()
{
    // Climbing, then nearly flat: a plain spline would swing past 0.92.
    auto const climbing = midiapp::NormalizeCurve({ Smooth(0, 0), Smooth(0.2, 0.9), Smooth(0.5, 0.92), Smooth(1, 1) });

    double previous = 0.0;

    for (int i = 0; i <= 1000; i++)
    {
        auto const out = midiapp::EvaluateCurve(climbing, i / 1000.0);

        VERIFY_IS_TRUE(out >= 0.0 && out <= 1.0);
        VERIFY_IS_TRUE(out >= previous - 1.0e-9);

        previous = out;
    }

    // A peak stays at the peak.
    auto const peak = midiapp::NormalizeCurve({ Smooth(0, 0.2), Smooth(0.5, 0.9), Smooth(1, 0.2) });

    double highest = 0.0;

    for (int i = 0; i <= 1000; i++)
    {
        highest = (std::max)(highest, midiapp::EvaluateCurve(peak, i / 1000.0));
    }

    VERIFY_IS_TRUE(highest <= 0.9 + 1.0e-9);
    VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(peak, 0.5), 0.9));
}

void ResponseCurveTests::AnyListOfPointsIsRepaired()
{
    // Nothing, or one point.
    VERIFY_IS_TRUE(midiapp::IsStraightCurve(midiapp::NormalizeCurve({})));

    auto const single = midiapp::NormalizeCurve({ Corner(0.5, 0.25) });

    VERIFY_ARE_EQUAL(size_t{ 2 }, single.size());
    VERIFY_IS_TRUE(Near(single.front().In, 0.0) && Near(single.back().In, 1.0));
    VERIFY_IS_TRUE(Near(single.front().Out, 0.25) && Near(single.back().Out, 0.25));

    // Out of order, off the graph and not numbers: in order, on the graph, ends on the edges.
    auto const messy = midiapp::NormalizeCurve({ Corner(0.9, 5.0), Corner(0.3, 0.3), Corner(-2.0, -1.0), Corner(std::nan(""), 0.5), Corner(7.0, 0.1) });

    VERIFY_IS_TRUE(Near(messy.front().In, 0.0));
    VERIFY_IS_TRUE(Near(messy.back().In, 1.0));

    for (size_t i = 0; i < messy.size(); i++)
    {
        VERIFY_IS_TRUE(messy[i].Out >= 0.0 && messy[i].Out <= 1.0);

        if (i > 0)
        {
            VERIFY_IS_TRUE(messy[i].In - messy[i - 1].In >= midiapp::MinimumCurveGap);
        }
    }

    // A point on top of another is dropped.
    auto const doubled = midiapp::NormalizeCurve({ Corner(0, 0), Corner(0.5, 0.5), Corner(0.5, 0.9), Corner(1, 1) });

    VERIFY_ARE_EQUAL(size_t{ 3 }, doubled.size());

    // At most 32, and the last one is still the last.
    std::vector<CurvePoint> many{};

    for (int i = 0; i < 80; i++)
    {
        many.push_back(Corner(i / 79.0, i / 79.0));
    }

    auto const capped = midiapp::NormalizeCurve(many);

    VERIFY_ARE_EQUAL(midiapp::MaximumCurvePoints, capped.size());
    VERIFY_IS_TRUE(Near(capped.back().In, 1.0));

    // Handles can't reach past a neighbor or off the graph, and only a handle point keeps them.
    auto reaching = Corner(0.5, 0.5);
    reaching.Line = CurveLine::Handles;
    reaching.LeftIn = -0.9;
    reaching.RightIn = 0.9;
    reaching.LeftOut = -5;
    reaching.RightOut = 5;

    auto notHandles = Corner(0.25, 0.5);
    notHandles.RightIn = 0.1;

    auto const held = midiapp::NormalizeCurve({ Corner(0, 0), notHandles, reaching, Corner(1, 1) });

    VERIFY_ARE_EQUAL(0.0, held[1].RightIn);
    VERIFY_IS_TRUE(Near(held[2].LeftIn, -0.25));
    VERIFY_IS_TRUE(Near(held[2].RightIn, 0.5));
    VERIFY_IS_TRUE(Near(held[2].LeftOut, -0.5));
    VERIFY_IS_TRUE(Near(held[2].RightOut, 0.5));

    // Whatever it is given, the answer is always on the graph.
    auto const wild = midiapp::NormalizeCurve({ Corner(0, 0), Corner(0.5, 1), Corner(0.5000001, 0), Corner(1, 1) });

    for (int i = 0; i <= 200; i++)
    {
        auto const out = midiapp::EvaluateCurve(wild, i / 200.0);

        VERIFY_IS_TRUE(out >= 0.0 && out <= 1.0);
    }
}

void ResponseCurveTests::EditingKeepsACurveValid()
{
    auto points = midiapp::StraightCurve();

    // A new point lands on the line the curve already draws.
    VERIFY_ARE_EQUAL(1, midiapp::InsertCurvePointOnCurve(points, 0.5));
    VERIFY_IS_TRUE(Near(points[1].Out, 0.5));
    VERIFY_IS_TRUE(midiapp::IsStraightCurve(points));

    // Not on top of another point, and not past the ends.
    VERIFY_ARE_EQUAL(-1, midiapp::InsertCurvePointOnCurve(points, 0.5));
    VERIFY_ARE_EQUAL(-1, midiapp::InsertCurvePointOnCurve(points, 0.0));
    VERIFY_ARE_EQUAL(-1, midiapp::InsertCurvePointOnCurve(points, 1.0));
    VERIFY_ARE_EQUAL(size_t{ 3 }, points.size());

    // A point stays between its neighbors, and the ends only move up and down.
    VERIFY_IS_TRUE(midiapp::MoveCurvePoint(points, 1, 5.0, 0.8, false));
    VERIFY_IS_TRUE(points[1].In < 1.0 && points[1].In > 0.999);
    VERIFY_IS_TRUE(Near(points[1].Out, 0.8));

    VERIFY_IS_TRUE(midiapp::MoveCurvePoint(points, 0, 0.7, 0.3, false));
    VERIFY_IS_TRUE(Near(points[0].In, 0.0) && Near(points[0].Out, 0.3));

    // Snapping lands on a MIDI 1.0 step.
    VERIFY_IS_TRUE(midiapp::MoveCurvePoint(points, 1, 0.5, 0.5, true));
    VERIFY_IS_TRUE(Near(points[1].In * 127.0, std::round(points[1].In * 127.0)));
    VERIFY_IS_TRUE(Near(points[1].Out * 127.0, std::round(points[1].Out * 127.0)));

    // Moving nowhere says so.
    auto const same = points[1];
    VERIFY_IS_FALSE(midiapp::MoveCurvePoint(points, 1, same.In, same.Out, false));

    // The ends and the last two points stay.
    VERIFY_IS_FALSE(midiapp::RemoveCurvePoint(points, 0));
    VERIFY_IS_FALSE(midiapp::RemoveCurvePoint(points, 2));
    VERIFY_IS_TRUE(midiapp::RemoveCurvePoint(points, 1));
    VERIFY_ARE_EQUAL(size_t{ 2 }, points.size());
    VERIFY_IS_FALSE(midiapp::RemoveCurvePoint(points, 1));

    // A full curve takes no more.
    auto full = midiapp::StraightCurve();

    for (size_t i = 1; i < midiapp::MaximumCurvePoints - 1; i++)
    {
        VERIFY_IS_TRUE(midiapp::InsertCurvePointOnCurve(full, i / 31.0) > 0);
    }

    VERIFY_ARE_EQUAL(midiapp::MaximumCurvePoints, full.size());
    VERIFY_ARE_EQUAL(-1, midiapp::InsertCurvePointOnCurve(full, 0.9999));
}

void ResponseCurveTests::SwitchingToHandlesKeepsTheShape()
{
    for (auto const line : { CurveLine::Corner, CurveLine::Smooth })
    {
        auto points = midiapp::NormalizeCurve({ Corner(0, 0.1), Corner(0.3, 0.7), Corner(0.6, 0.55), Corner(1, 0.95) });

        for (size_t i = 0; i < points.size(); i++)
        {
            midiapp::SetCurvePointLine(points, i, line);
        }

        auto const before = points;

        // Every point switched in turn: no sample moves.
        for (size_t i = 0; i < points.size(); i++)
        {
            midiapp::SetCurvePointLine(points, i, CurveLine::Handles);

            for (int sample = 0; sample <= 200; sample++)
            {
                auto const input = sample / 200.0;

                VERIFY_IS_TRUE(Near(midiapp::EvaluateCurve(points, input), midiapp::EvaluateCurve(before, input), 1.0e-7));
            }
        }
    }
}

void ResponseCurveTests::HandlesStayBetweenTheirNeighbors()
{
    auto points = midiapp::StraightCurve();
    midiapp::SetCurvePointLine(points, 0, CurveLine::Handles);

    // Dragged past the next point, and off the top of the graph.
    VERIFY_IS_TRUE(midiapp::MoveCurveHandle(points, 0, midiapp::CurveHandleSide::Right, 3.0, 3.0));

    VERIFY_IS_TRUE(Near(points[0].RightIn, 1.0));
    VERIFY_IS_TRUE(Near(points[0].RightOut, 1.0));

    // The end with nothing behind it has no left handle, and a point that isn't a handle has none.
    VERIFY_IS_FALSE(midiapp::MoveCurveHandle(points, 0, midiapp::CurveHandleSide::Left, -1.0, 0.0));
    VERIFY_IS_FALSE(midiapp::MoveCurveHandle(points, 1, midiapp::CurveHandleSide::Left, 0.5, 0.5));

    for (int i = 0; i <= 200; i++)
    {
        auto const out = midiapp::EvaluateCurve(points, i / 200.0);

        VERIFY_IS_TRUE(out >= 0.0 && out <= 1.0);
    }
}

void ResponseCurveTests::TheSevenBitTableMatchesTheCurve()
{
    auto const points = midiapp::NormalizeCurve({ Smooth(0, 0.2), Smooth(0.3, 0.85), Corner(0.6, 0.4), Smooth(1, 0.9) });

    auto const table = midiapp::CompileCurve(points, true);
    auto const direct = midiapp::CompileCurve(points, false);

    VERIFY_IS_TRUE(table.HasSevenBitTable);
    VERIFY_IS_FALSE(direct.HasSevenBitTable);

    for (int value = 0; value < 128; value++)
    {
        auto const expected = static_cast<int>(std::lround(midiapp::EvaluateCurve(points, value / 127.0) * 127.0));

        VERIFY_ARE_EQUAL(expected, static_cast<int>(table.MapSevenBit(static_cast<uint8_t>(value))));
        VERIFY_ARE_EQUAL(expected, static_cast<int>(direct.MapSevenBit(static_cast<uint8_t>(value))));
    }
}

void ResponseCurveTests::EveryStartingShapeIsAnOrdinaryCurve()
{
    for (size_t i = 0; i < midiapp::CurvePresetCount; i++)
    {
        auto const points = midiapp::CurvePresetPoints(static_cast<CurvePreset>(i));

        VERIFY_IS_TRUE(points.size() >= midiapp::MinimumCurvePoints);

        // Already normal: nothing more to repair.
        VERIFY_IS_TRUE(points == midiapp::NormalizeCurve(points));
    }

    auto const at = [](CurvePreset preset, int value)
        {
            return static_cast<int>(midiapp::CompileCurve(midiapp::CurvePresetPoints(preset), true).MapSevenBit(static_cast<uint8_t>(value)));
        };

    VERIFY_ARE_EQUAL(127, at(CurvePreset::Invert, 0));
    VERIFY_ARE_EQUAL(0, at(CurvePreset::Invert, 127));
    VERIFY_ARE_EQUAL(40, at(CurvePreset::NarrowRange, 0));
    VERIFY_ARE_EQUAL(100, at(CurvePreset::NarrowRange, 127));
    VERIFY_ARE_EQUAL(100, at(CurvePreset::Fixed, 0));
    VERIFY_ARE_EQUAL(100, at(CurvePreset::Fixed, 127));

    // The ends are trimmed: everything up to 10 is 0 and everything from 117 is full.
    VERIFY_ARE_EQUAL(0, at(CurvePreset::TrimTheEnds, 10));
    VERIFY_ARE_EQUAL(127, at(CurvePreset::TrimTheEnds, 117));

    // A switch is off up to 63 and on from 64, with no jump in between.
    VERIFY_ARE_EQUAL(0, at(CurvePreset::SwitchAtHalfway, 63));
    VERIFY_ARE_EQUAL(127, at(CurvePreset::SwitchAtHalfway, 64));

    // A wider range pushes the quiet end down and the loud end up.
    VERIFY_IS_TRUE(at(CurvePreset::WiderRange, 32) < 32);
    VERIFY_IS_TRUE(at(CurvePreset::WiderRange, 96) > 96);
}

// ------------------------------------------------------------------------------------ the step

void ResponseCurveTests::VelocityFollowsTheMidi1Rules()
{
    auto const heavier = Settings(CurveReshape::Velocity, midiapp::CurvePresetPoints(CurvePreset::HeavierTouch));

    // Soft playing gets softer; full strength stays full.
    VERIFY_IS_TRUE(Run(heavier, Midi1(0, NoteOn, 3, 60, 64)) == Midi1(0, NoteOn, 3, 60, 32));
    VERIFY_IS_TRUE(Run(heavier, Midi1(0, NoteOn, 3, 60, 127)) == Midi1(0, NoteOn, 3, 60, 127));

    // A note on with velocity 0 is a note off: never touched. A quiet note never becomes one.
    VERIFY_IS_TRUE(Run(heavier, Midi1(0, NoteOn, 3, 60, 0)) == Midi1(0, NoteOn, 3, 60, 0));
    VERIFY_IS_TRUE(Run(heavier, Midi1(0, NoteOn, 3, 60, 1)) == Midi1(0, NoteOn, 3, 60, 1));

    auto const invert = Settings(CurveReshape::Velocity, midiapp::CurvePresetPoints(CurvePreset::Invert));

    VERIFY_IS_TRUE(Run(invert, Midi1(0, NoteOn, 0, 60, 127)) == Midi1(0, NoteOn, 0, 60, 1));
    VERIFY_IS_TRUE(Run(invert, Midi1(0, NoteOn, 0, 60, 1)) == Midi1(0, NoteOn, 0, 60, 126));

    // Group, channel and note are the message's own.
    VERIFY_IS_TRUE(Run(invert, Midi1(7, NoteOn, 11, 99, 100)) == Midi1(7, NoteOn, 11, 99, 27));

    // Every velocity in a MIDI 1.0 message comes out between 1 and 127.
    for (int velocity = 1; velocity < 128; velocity++)
    {
        auto const out = Run(invert, Midi1(0, NoteOn, 0, 60, static_cast<uint8_t>(velocity)));
        auto const shaped = static_cast<int>(out.Words[0] & 0x7F);

        VERIFY_IS_TRUE(shaped >= 1 && shaped <= 127);
        VERIFY_ARE_EQUAL((std::max)(127 - velocity, 1), shaped);
    }
}

void ResponseCurveTests::AMidi2VelocityCanReachZero()
{
    auto const invert = Settings(CurveReshape::Velocity, midiapp::CurvePresetPoints(CurvePreset::Invert));

    // The 16 bits above the attribute data are the velocity. The attribute data stays.
    auto const full = Run(invert, Midi2(0, NoteOn, 1, 60, 0, 0xFFFF1234u));

    VERIFY_ARE_EQUAL(uint32_t{ 0x00001234u }, full.Words[1]);
    VERIFY_ARE_EQUAL(Midi2(0, NoteOn, 1, 60, 0, 0).Words[0], full.Words[0]);

    auto const none = Run(invert, Midi2(0, NoteOn, 1, 60, 0, 0x00001234u));

    VERIFY_ARE_EQUAL(uint32_t{ 0xFFFF1234u }, none.Words[1]);

    // Fine steps: more than the 128 a MIDI 1.0 message has.
    auto const heavier = Settings(CurveReshape::Velocity, midiapp::CurvePresetPoints(CurvePreset::HeavierTouch));
    auto const middle = Run(heavier, Midi2(0, NoteOn, 1, 60, 0, 0x80000000u));
    auto const expected = std::llround((32768.0 / 65535.0) * (32768.0 / 65535.0) * 65535.0);

    VERIFY_IS_TRUE(std::abs(static_cast<long long>(middle.Words[1] >> 16) - expected) <= 1);
}

void ResponseCurveTests::ControllersAreShapedAtTheirOwnSize()
{
    auto const invert = Settings(CurveReshape::ControlChange, midiapp::CurvePresetPoints(CurvePreset::Invert));

    // A MIDI 1.0 controller, 7 bits, zero included.
    VERIFY_IS_TRUE(Run(invert, Midi1(0, ControlChange, 2, 7, 0)) == Midi1(0, ControlChange, 2, 7, 127));
    VERIFY_IS_TRUE(Run(invert, Midi1(0, ControlChange, 2, 7, 100)) == Midi1(0, ControlChange, 2, 7, 27));

    // A MIDI 2.0 controller, 32 bits.
    VERIFY_IS_TRUE(Run(invert, Midi2(0, ControlChange, 2, 7, 0, 0)) == Midi2(0, ControlChange, 2, 7, 0, 0xFFFFFFFFu));
    VERIFY_IS_TRUE(Run(invert, Midi2(0, ControlChange, 2, 7, 0, 0xFFFFFFFFu)) == Midi2(0, ControlChange, 2, 7, 0, 0));

    auto const heavier = Settings(CurveReshape::ControlChange, midiapp::CurvePresetPoints(CurvePreset::HeavierTouch));
    auto const middle = Run(heavier, Midi2(0, ControlChange, 2, 7, 0, 0x80000000u));

    // Half way in is a quarter of the way out, to within one part in a billion.
    VERIFY_IS_TRUE(Near(middle.Words[1] / 4294967295.0, (2147483648.0 / 4294967295.0) * (2147483648.0 / 4294967295.0), 1.0e-8));
}

void ResponseCurveTests::PressureZeroStaysZero()
{
    auto const invert = Settings(CurveReshape::Pressure, midiapp::CurvePresetPoints(CurvePreset::Invert));

    // Channel pressure carries its value in the first data byte, key pressure in the second.
    VERIFY_IS_TRUE(Run(invert, Midi1(0, ChannelPressure, 1, 100, 0)) == Midi1(0, ChannelPressure, 1, 27, 0));
    VERIFY_IS_TRUE(Run(invert, Midi1(0, PolyPressure, 1, 60, 100)) == Midi1(0, PolyPressure, 1, 60, 27));

    // Zero pressure means the key was let go.
    VERIFY_IS_TRUE(Run(invert, Midi1(0, ChannelPressure, 1, 0, 0)) == Midi1(0, ChannelPressure, 1, 0, 0));
    VERIFY_IS_TRUE(Run(invert, Midi1(0, PolyPressure, 1, 60, 0)) == Midi1(0, PolyPressure, 1, 60, 0));
    VERIFY_IS_TRUE(Run(invert, Midi2(0, PolyPressure, 1, 60, 0, 0)) == Midi2(0, PolyPressure, 1, 60, 0, 0));
    VERIFY_IS_TRUE(Run(invert, Midi2(0, ChannelPressure, 1, 0, 0, 0)) == Midi2(0, ChannelPressure, 1, 0, 0, 0));

    VERIFY_IS_TRUE(Run(invert, Midi2(0, ChannelPressure, 1, 0, 0, 0xFFFFFFFFu)) == Midi2(0, ChannelPressure, 1, 0, 0, 0));
}

void ResponseCurveTests::OnlyTheChosenKindOfMessageIsTouched()
{
    auto const velocity = Settings(CurveReshape::Velocity, midiapp::CurvePresetPoints(CurvePreset::Invert));

    for (auto const& message : {
        Midi1(0, NoteOff, 0, 60, 64), Midi1(0, ControlChange, 0, 7, 64), Midi1(0, PolyPressure, 0, 60, 64),
        Midi1(0, ChannelPressure, 0, 64, 0), Midi2(0, NoteOff, 0, 60, 0, 0x80000000u),
        Midi2(0, ControlChange, 0, 7, 0, 0x80000000u), System(0, 0xF8), Utility(), SysEx7(0), Stream() })
    {
        VERIFY_IS_TRUE(Run(velocity, message) == message);
    }

    auto const controller = Settings(CurveReshape::ControlChange, midiapp::CurvePresetPoints(CurvePreset::Invert));

    for (auto const& message : { Midi1(0, NoteOn, 0, 60, 64), Midi1(0, ChannelPressure, 0, 64, 0), Midi2(0, NoteOn, 0, 60, 0, 0x80000000u), System(0, 0xFA) })
    {
        VERIFY_IS_TRUE(Run(controller, message) == message);
    }

    auto const pressure = Settings(CurveReshape::Pressure, midiapp::CurvePresetPoints(CurvePreset::Invert));

    for (auto const& message : { Midi1(0, NoteOn, 0, 60, 64), Midi1(0, ControlChange, 0, 7, 64) })
    {
        VERIFY_IS_TRUE(Run(pressure, message) == message);
    }
}

void ResponseCurveTests::TheFirstCurveThatCoversAMessageIsUsed()
{
    // Black keys play inverted. Everything else plays heavier.
    ResponseCurveSettings settings{};
    settings.Reshape = CurveReshape::Velocity;
    settings.Curves.resize(2);
    settings.Curves[0].Applies.Mode = CurveScopeMode::BlackKeys;
    settings.Curves[0].Points = midiapp::CurvePresetPoints(CurvePreset::Invert);
    settings.Curves[1].Points = midiapp::CurvePresetPoints(CurvePreset::HeavierTouch);

    NormalizeResponseCurveSettings(settings);

    // C sharp 4 is a black key and C 4 is a white one.
    VERIFY_IS_TRUE(Run(settings, Midi1(0, NoteOn, 0, 61, 100)) == Midi1(0, NoteOn, 0, 61, 27));
    VERIFY_IS_TRUE(Run(settings, Midi1(0, NoteOn, 0, 60, 64)) == Midi1(0, NoteOn, 0, 60, 32));

    VERIFY_IS_TRUE(IsBlackKeyNote(61) && IsBlackKeyNote(70) && IsBlackKeyNote(22));
    VERIFY_IS_FALSE(IsBlackKeyNote(60) || IsBlackKeyNote(64) || IsBlackKeyNote(65));

    // A message no curve covers goes on as it is.
    settings.Curves.resize(1);
    settings.Curves[0].Applies.Mode = CurveScopeMode::Range;
    settings.Curves[0].Applies.Lowest = 60;
    settings.Curves[0].Applies.Highest = 72;

    VERIFY_IS_TRUE(Run(settings, Midi1(0, NoteOn, 0, 59, 100)) == Midi1(0, NoteOn, 0, 59, 100));
    VERIFY_IS_TRUE(Run(settings, Midi1(0, NoteOn, 0, 60, 100)) == Midi1(0, NoteOn, 0, 60, 27));
    VERIFY_IS_TRUE(Run(settings, Midi1(0, NoteOn, 0, 72, 100)) == Midi1(0, NoteOn, 0, 72, 27));
    VERIFY_IS_TRUE(Run(settings, Midi1(0, NoteOn, 0, 73, 100)) == Midi1(0, NoteOn, 0, 73, 100));

    // One controller, and a list of them.
    ResponseCurveSettings controllers{};
    controllers.Reshape = CurveReshape::ControlChange;
    controllers.Curves.resize(2);
    controllers.Curves[0].Applies.Mode = CurveScopeMode::One;
    controllers.Curves[0].Applies.One = 11;
    controllers.Curves[0].Points = midiapp::CurvePresetPoints(CurvePreset::Invert);
    controllers.Curves[1].Applies.Mode = CurveScopeMode::List;
    controllers.Curves[1].Applies.List[1] = true;
    controllers.Curves[1].Applies.List[64] = true;
    controllers.Curves[1].Points = midiapp::CurvePresetPoints(CurvePreset::Fixed);

    NormalizeResponseCurveSettings(controllers);

    VERIFY_IS_TRUE(Run(controllers, Midi1(0, ControlChange, 0, 11, 100)) == Midi1(0, ControlChange, 0, 11, 27));
    VERIFY_IS_TRUE(Run(controllers, Midi1(0, ControlChange, 0, 1, 5)) == Midi1(0, ControlChange, 0, 1, 100));
    VERIFY_IS_TRUE(Run(controllers, Midi1(0, ControlChange, 0, 64, 5)) == Midi1(0, ControlChange, 0, 64, 100));
    VERIFY_IS_TRUE(Run(controllers, Midi1(0, ControlChange, 0, 7, 5)) == Midi1(0, ControlChange, 0, 7, 5));
}

void ResponseCurveTests::ACompiledStepGivesTheSameAnswers()
{
    ResponseCurveSettings settings{};
    settings.Reshape = CurveReshape::ControlChange;
    settings.Curves.resize(2);
    settings.Curves[0].Applies.Mode = CurveScopeMode::Range;
    settings.Curves[0].Applies.Lowest = 0;
    settings.Curves[0].Applies.Highest = 31;
    settings.Curves[0].Points = midiapp::NormalizeCurve({ Smooth(0, 0.3), Smooth(0.4, 0.9), Corner(0.7, 0.2), Smooth(1, 1) });
    settings.Curves[1].Points = midiapp::CurvePresetPoints(CurvePreset::LighterTouch);

    NormalizeResponseCurveSettings(settings);

    auto compiled = settings;
    compiled.Compiled = CompileResponseCurves(settings);

    VERIFY_IS_NOT_NULL(compiled.Compiled.get());
    VERIFY_ARE_EQUAL(size_t{ 2 }, compiled.Compiled->Count);

    for (int controller = 0; controller < 128; controller += 17)
    {
        for (int value = 0; value < 128; value++)
        {
            auto const message = Midi1(0, ControlChange, 0, static_cast<uint8_t>(controller), static_cast<uint8_t>(value));

            VERIFY_IS_TRUE(Run(settings, message) == Run(compiled, message));
        }

        for (uint32_t value : { 0u, 1u, 0x12345678u, 0x80000000u, 0xFFFFFFFFu })
        {
            auto const message = Midi2(0, ControlChange, 0, static_cast<uint8_t>(controller), 0, value);

            VERIFY_IS_TRUE(Run(settings, message) == Run(compiled, message));
        }
    }
}

void ResponseCurveTests::AResponseCurveRunsInARoutedPatch()
{
    PatchDocument patch{};

    for (auto const id : { L"keys", L"synth" })
    {
        PatchEndpoint endpoint{};
        endpoint.Id = id;
        endpoint.DisplayName = id;
        patch.Endpoints.push_back(endpoint);
    }

    PatchBlock block{};
    block.Id = L"curve";
    block.Kind = BlockKind::ResponseCurve;
    block.Settings = DefaultBlockSettings(block.Kind);
    block.Settings.ResponseCurve = Settings(CurveReshape::Velocity, midiapp::CurvePresetPoints(CurvePreset::HeavierTouch));
    patch.Blocks.push_back(block);

    auto const link = [&patch](wchar_t const* id, wchar_t const* from, wchar_t const* to)
        {
            PatchConnection connection{};
            connection.Id = id;
            connection.SourceId = from;
            connection.DestinationId = to;
            patch.Connections.push_back(connection);
        };

    link(L"l1", L"keys", L"curve");
    link(L"l2", L"curve", L"synth");

    RoutePatch input{};
    input.Key = L"k";
    input.Patch = &patch;

    for (auto const& endpoint : patch.Endpoints)
    {
        input.DeviceIds[endpoint.Id] = L"dev-" + endpoint.Id;
    }

    auto const graph = CompileRoutes({ input });

    VERIFY_IS_TRUE(graph.Problems.empty());

    // The route has the curve worked out already: no work on the way of a message.
    VERIFY_ARE_EQUAL(size_t{ 1 }, graph.Settings.size());
    VERIFY_IS_NOT_NULL(graph.Settings[0].ResponseCurve.Compiled.get());

    Sink sink{ graph };

    for (auto const& root : graph.Roots)
    {
        for (auto const& message : { Midi1(0, NoteOn, 0, 60, 64), Midi1(0, NoteOff, 0, 60, 64), Midi1(0, ControlChange, 0, 7, 64) })
        {
            RunRoot(graph, root, message.Words.data(), message.Count, sink);
        }
    }

    VERIFY_ARE_EQUAL(size_t{ 3 }, sink.Sent.size());
    VERIFY_IS_TRUE(sink.Sent[0].second == Midi1(0, NoteOn, 0, 60, 32));
    VERIFY_IS_TRUE(sink.Sent[1].second == Midi1(0, NoteOff, 0, 60, 64));
    VERIFY_IS_TRUE(sink.Sent[2].second == Midi1(0, ControlChange, 0, 7, 64));

    // A curve that changes nothing is a step the route doesn't run.
    patch.Blocks[0].Settings.ResponseCurve = DefaultResponseCurveSettings();

    auto const idle = CompileRoutes({ input });

    VERIFY_ARE_EQUAL(size_t{ 0 }, idle.Settings.size());
}

// ------------------------------------------------------------------------------------ the file

void ResponseCurveTests::CurveSettingsSurviveTheFile()
{
    ResponseCurveSettings settings{};
    settings.Reshape = CurveReshape::ControlChange;
    settings.Curves.resize(3);

    settings.Curves[0].Name = L"Mod wheel";
    settings.Curves[0].Applies.Mode = CurveScopeMode::One;
    settings.Curves[0].Applies.One = 1;
    settings.Curves[0].Points = midiapp::CurvePresetPoints(CurvePreset::HeavierTouch);

    settings.Curves[1].Applies.Mode = CurveScopeMode::List;
    settings.Curves[1].Applies.List[7] = true;
    settings.Curves[1].Applies.List[11] = true;
    settings.Curves[1].Points = midiapp::NormalizeCurve({ Smooth(0, 0.1), Smooth(40 / 127.0, 0.7), Corner(0.8, 0.6), Smooth(1, 0.9) });

    settings.Curves[2].Applies.Mode = CurveScopeMode::Range;
    settings.Curves[2].Applies.Lowest = 20;
    settings.Curves[2].Applies.Highest = 30;
    settings.Curves[2].Points = midiapp::CurvePresetPoints(CurvePreset::TrimTheEnds);

    NormalizeResponseCurveSettings(settings);

    json::JsonObject object{};
    ResponseCurveToJson(settings, object);

    auto const back = ResponseCurveFromJson(json::JsonObject::Parse(object.Stringify()));

    VERIFY_IS_TRUE(ResponseCurveSignature(settings) == ResponseCurveSignature(back));
    VERIFY_IS_TRUE(back.Reshape == CurveReshape::ControlChange);
    VERIFY_ARE_EQUAL(size_t{ 3 }, back.Curves.size());
    VERIFY_IS_TRUE(back.Curves[0].Name == L"Mod wheel");
    VERIFY_IS_TRUE(back.Curves[0].Applies == settings.Curves[0].Applies);
    VERIFY_IS_TRUE(back.Curves[1].Applies == settings.Curves[1].Applies);
    VERIFY_IS_TRUE(back.Curves[2].Applies == settings.Curves[2].Applies);

    // The points come back to within the file's four decimal places.
    for (size_t curve = 0; curve < 3; curve++)
    {
        auto const& before = settings.Curves[curve].Points;
        auto const& after = back.Curves[curve].Points;

        VERIFY_ARE_EQUAL(before.size(), after.size());

        for (size_t i = 0; i < before.size(); i++)
        {
            VERIFY_IS_TRUE(before[i].Line == after[i].Line);
            VERIFY_IS_TRUE(Near(before[i].In, after[i].In, 1.0e-6));
            VERIFY_IS_TRUE(Near(before[i].Out, after[i].Out, 1.0e-6));
            VERIFY_IS_TRUE(Near(before[i].RightIn, after[i].RightIn, 1.0e-6));
            VERIFY_IS_TRUE(Near(before[i].LeftOut, after[i].LeftOut, 1.0e-6));
        }
    }

    // Only what a curve uses is written: no name for a curve without one, no scope for "all",
    // no handles for a point without them.
    auto const curves = object.GetNamedArray(L"curves");
    auto const second = curves.GetObjectAt(1);

    VERIFY_IS_FALSE(second.HasKey(L"name"));
    VERIFY_IS_TRUE(second.HasKey(L"applies"));
    VERIFY_IS_TRUE(second.GetNamedObject(L"applies").GetNamedArray(L"list").Size() == 2);

    auto const first = curves.GetObjectAt(0).GetNamedArray(L"points").GetObjectAt(0);

    VERIFY_IS_TRUE(first.GetNamedString(L"line") == L"handles");
    VERIFY_IS_TRUE(first.HasKey(L"rightInPercent"));
    VERIFY_IS_TRUE(Near(first.GetNamedNumber(L"rightInPercent"), 33.3333, 1.0e-9));

    auto const corner = curves.GetObjectAt(2).GetNamedArray(L"points").GetObjectAt(1);

    VERIFY_IS_TRUE(corner.GetNamedString(L"line") == L"corner");
    VERIFY_IS_FALSE(corner.HasKey(L"rightInPercent"));

    // Through the step's own settings too.
    auto block = DefaultBlockSettings(BlockKind::ResponseCurve);
    block.ResponseCurve = settings;

    auto const reread = BlockSettingsFromJson(BlockKind::ResponseCurve, BlockSettingsToJson(BlockKind::ResponseCurve, block));

    VERIFY_IS_TRUE(BlockSettingsSignature(BlockKind::ResponseCurve, block) == BlockSettingsSignature(BlockKind::ResponseCurve, reread));
    VERIFY_IS_FALSE(BlockChangesNothing(BlockKind::ResponseCurve, block));
    VERIFY_IS_TRUE(BlockChangesNothing(BlockKind::ResponseCurve, DefaultBlockSettings(BlockKind::ResponseCurve)));

    // The compiled copy is not part of what is saved or compared.
    auto compiled = block;
    compiled.ResponseCurve.Compiled = CompileResponseCurves(compiled.ResponseCurve);

    VERIFY_IS_TRUE(BlockSettingsSignature(BlockKind::ResponseCurve, block) == BlockSettingsSignature(BlockKind::ResponseCurve, compiled));
}

void ResponseCurveTests::BadValuesInTheFileFallBack()
{
    // Nothing at all is one straight curve.
    auto const empty = ResponseCurveFromJson(json::JsonObject::Parse(L"{}"));

    VERIFY_IS_TRUE(empty.Reshape == CurveReshape::Velocity);
    VERIFY_ARE_EQUAL(size_t{ 1 }, empty.Curves.size());
    VERIFY_IS_TRUE(ResponseCurveChangesNothing(empty));

    auto const read = ResponseCurveFromJson(json::JsonObject::Parse(LR"({
        "reshape": "sideways",
        "curves": [
            "not a curve",
            { "name": "  Padded name  ", "applies": { "mode": "someKeys", "lowest": 300, "highest": -1 }, "points": [
                { "inPercent": 0, "outPercent": 0, "line": "wobbly" },
                { "inPercent": 50, "outPercent": 127 },
                { "inPercent": "half", "outPercent": 50 },
                { "inPercent": 100, "outPercent": 100, "line": "smooth" } ] },
            { "points": [ { "inPercent": 20, "outPercent": 20 } ] }
        ] })"));

    VERIFY_IS_TRUE(read.Reshape == CurveReshape::Velocity);
    VERIFY_ARE_EQUAL(size_t{ 2 }, read.Curves.size());

    // The bad point is left out, not guessed at, and a bad line is a corner.
    VERIFY_IS_TRUE(read.Curves[0].Name == L"Padded name");
    VERIFY_IS_TRUE(read.Curves[0].Applies.Mode == CurveScopeMode::All);
    VERIFY_ARE_EQUAL(size_t{ 2 }, read.Curves[0].Points.size());
    VERIFY_IS_TRUE(read.Curves[0].Points[0].Line == CurveLine::Corner);
    VERIFY_IS_TRUE(read.Curves[0].Points[1].Line == CurveLine::Smooth);

    // Too few points to draw anything is a straight curve.
    VERIFY_IS_TRUE(midiapp::IsStraightCurve(read.Curves[1].Points));

    // The first and last points are held at the edges, however the file wrote them.
    auto const edges = ResponseCurveFromJson(json::JsonObject::Parse(LR"({ "curves": [ { "points": [
        { "inPercent": 10, "outPercent": 30 }, { "inPercent": 90, "outPercent": 70 } ] } ] })"));

    VERIFY_IS_TRUE(Near(edges.Curves[0].Points.front().In, 0.0) && Near(edges.Curves[0].Points.back().In, 1.0));
    VERIFY_IS_TRUE(Near(edges.Curves[0].Points.front().Out, 0.3) && Near(edges.Curves[0].Points.back().Out, 0.7));

    // At most 8 curves.
    json::JsonArray many{};

    for (int i = 0; i < 12; i++)
    {
        many.Append(json::JsonObject{});
    }

    json::JsonObject capped{};
    capped.SetNamedValue(L"curves", many);

    VERIFY_ARE_EQUAL(MaximumResponseCurves, ResponseCurveFromJson(capped).Curves.size());

    // Pressure has no number to tell curves apart: one curve, for everything.
    auto const pressure = ResponseCurveFromJson(json::JsonObject::Parse(LR"({ "reshape": "pressure", "curves": [
        { "applies": { "mode": "one", "one": 3 } }, { "applies": { "mode": "all" } } ] })"));

    VERIFY_ARE_EQUAL(size_t{ 1 }, pressure.Curves.size());
    VERIFY_IS_TRUE(pressure.Curves[0].Applies.Mode == CurveScopeMode::All);

    // Keys mean nothing to a controller.
    auto const controller = ResponseCurveFromJson(json::JsonObject::Parse(LR"({ "reshape": "controlChange", "curves": [
        { "applies": { "mode": "whiteKeys" } } ] })"));

    VERIFY_IS_TRUE(controller.Curves[0].Applies.Mode == CurveScopeMode::All);
}

void ResponseCurveTests::AFileWrittenTheWayTheGuideSaysReads()
{
    // The response curve example in the guide for AI agents, the way an agent writes it.
    auto const patch = ReadPatchJson(LR"({
        "fileVersion": 2,
        "endpoints": [ { "id": "keys", "displayName": "Keys" }, { "id": "synth", "displayName": "Synth" } ],
        "blocks": [
            { "id": "heavier-touch", "type": "responseCurve", "name": "Heavier touch", "x": 400, "y": 90, "settings": { "reshape": "velocity", "curves": [ { "name": "Heavier touch", "points": [ { "inPercent": 0, "outPercent": 0, "line": "handles", "rightInPercent": 33.3333, "rightOutPercent": 0 }, { "inPercent": 100, "outPercent": 100, "line": "handles", "leftInPercent": -33.3333, "leftOutPercent": -66.6667 } ] } ] } }
        ],
        "connections": [
            { "id": "c1", "source": "keys", "destination": "heavier-touch" },
            { "id": "c2", "source": "heavier-touch", "destination": "synth" }
        ] })", L"Guide");

    VERIFY_IS_TRUE(patch.has_value());
    VERIFY_IS_FALSE(patch->IsFromNewerVersion);

    auto const* block = patch->FindBlock(L"heavier-touch");

    VERIFY_IS_NOT_NULL(block);
    VERIFY_IS_TRUE(block->Kind == BlockKind::ResponseCurve);
    VERIFY_ARE_EQUAL(size_t{ 1 }, block->Settings.ResponseCurve.Curves.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, block->Settings.ResponseCurve.Curves[0].Points.size());

    // A note played at 64 leaves at 32: soft playing is made softer.
    VERIFY_IS_TRUE(Run(block->Settings.ResponseCurve, Midi1(0, NoteOn, 0, 60, 64)) == Midi1(0, NoteOn, 0, 60, 32));
    VERIFY_IS_TRUE(Run(block->Settings.ResponseCurve, Midi1(0, NoteOn, 0, 60, 127)) == Midi1(0, NoteOn, 0, 60, 127));
}
