// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The calculator's math, checked against the MIDI Association's own tables where it has them
// (M2-115 bit scaling) and against values worked out separately for the design comps.

#include "CalculatorMathTests.h"

#include <algorithm>
#include <cmath>

#include "CalcMidi2.h"
#include "CalcMessages.h"
#include "ChordTheory.h"
#include "CalcPitch.h"
#include "CalcTempo.h"
#include "CalcTime.h"
#include "CalcTimecode.h"
#include "MidiTimeCode.h"
#include "TapTempo.h"
#include "UmpProtocolTranslation.h"
#include "StringInstruments.h"
#include "UmpFieldCatalog.h"

using namespace midicalc;

namespace
{
    bool Near(double actual, double expected, double tolerance)
    {
        return std::abs(actual - expected) <= tolerance;
    }

    std::chrono::steady_clock::time_point At(int milliseconds)
    {
        return std::chrono::steady_clock::time_point{} + std::chrono::hours{ 1 } + std::chrono::milliseconds{ milliseconds };
    }
}

// ---------------------------------------------------------------- tap tempo

void CalculatorMathTests::TapTempoNeedsTwoTaps()
{
    midiapp::TapTempo tap{ 20.0, 300.0, 0.0 };
    VERIFY_IS_FALSE(tap.TapAt(At(0)).has_value());
    VERIFY_IS_TRUE(tap.TapAt(At(500)).has_value());
}

void CalculatorMathTests::TapTempoAveragesEvenTaps()
{
    midiapp::TapTempo tap{ 20.0, 300.0, 0.0 };
    std::optional<double> tempo{};

    for (int i = 0; i < 12; ++i)
    {
        tempo = tap.TapAt(At(i * 500));
    }

    VERIFY_IS_TRUE(tempo.has_value());
    VERIFY_IS_TRUE(Near(*tempo, 120.0, 1e-9));
    VERIFY_ARE_EQUAL(midiapp::TapTempo::MaximumTapsConsidered, tap.TapCount());
}

void CalculatorMathTests::TapTempoStartsOverAfterAPause()
{
    midiapp::TapTempo tap{ 20.0, 300.0, 0.0 };
    tap.TapAt(At(0));
    tap.TapAt(At(500));
    tap.TapAt(At(1000));

    // twice the beat is past what a hesitation looks like
    VERIFY_IS_FALSE(tap.TapAt(At(3000)).has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, tap.TapCount());

    auto const tempo = tap.TapAt(At(3400));
    VERIFY_IS_TRUE(tempo.has_value());
    VERIFY_IS_TRUE(Near(*tempo, 150.0, 1e-9));
}

void CalculatorMathTests::TapTempoRoundsAndClamps()
{
    midiapp::TapTempo clock{ 20.0, 300.0, 0.5 };
    clock.TapAt(At(0));
    clock.TapAt(At(491));
    auto const rounded = clock.TapAt(At(982));
    VERIFY_IS_TRUE(Near(*rounded, 122.0, 1e-9));

    midiapp::TapTempo fast{ 20.0, 300.0, 0.5 };
    fast.TapAt(At(0));
    VERIFY_IS_TRUE(Near(*fast.TapAt(At(100)), 300.0, 1e-9));
}

void CalculatorMathTests::TapTempoReportsHowEvenTheTapsWere()
{
    midiapp::TapTempo tap{ 20.0, 300.0, 0.0 };
    tap.TapAt(At(0));
    tap.TapAt(At(500));
    VERIFY_IS_FALSE(tap.SpreadMilliseconds().has_value());

    tap.TapAt(At(1010));
    tap.TapAt(At(1500));
    VERIFY_IS_TRUE(Near(*tap.SpreadMilliseconds(), 10.0, 1e-6));
}

// ---------------------------------------------------------------- tempo and beats

void CalculatorMathTests::BeatCalculatorFindsTheTempo()
{
    auto const quarters = QuarterNotesIn(8, 0, Meter{ 4, 4 });
    VERIFY_IS_TRUE(Near(quarters, 32.0, 1e-12));

    auto const tempo = TempoForLength(quarters, 15.6);
    VERIFY_IS_TRUE(tempo.has_value());
    VERIFY_IS_TRUE(Near(*tempo, 123.0769230769, 1e-9));
}

void CalculatorMathTests::BeatCalculatorFindsTheLengthAndTheBars()
{
    VERIFY_IS_TRUE(Near(*SecondsForLength(QuarterNotesIn(16, 0, Meter{ 4, 4 }), 120.0), 32.0, 1e-12));
    VERIFY_IS_TRUE(Near(*BarsInLength(32.0, 120.0, Meter{ 4, 4 }), 16.0, 1e-12));
    VERIFY_IS_TRUE(Near(*BarsInLength(3599.9964, 120.0, Meter{ 4, 4 }), 1799.9982, 1e-9));
}

void CalculatorMathTests::BeatsFollowTheMetersBottomNumber()
{
    VERIFY_IS_TRUE(Near(QuarterNotesPerBar(Meter{ 6, 8 }), 3.0, 1e-12));
    VERIFY_IS_TRUE(Near(QuarterNotesIn(2, 3, Meter{ 6, 8 }), 7.5, 1e-12));
    VERIFY_IS_TRUE(Near(QuarterNotesPerBar(Meter{ 7, 4 }), 7.0, 1e-12));
}

void CalculatorMathTests::RejectsMetersAndTemposOutOfRange()
{
    VERIFY_IS_FALSE(IsValidMeter(Meter{ 4, 3 }));
    VERIFY_IS_FALSE(IsValidMeter(Meter{ 0, 4 }));
    VERIFY_IS_FALSE(TempoForLength(32.0, 0.0).has_value());
    VERIFY_IS_FALSE(TempoForLength(32.0, 0.001).has_value());
    VERIFY_IS_FALSE(SecondsForLength(4.0, 0.0).has_value());
    VERIFY_IS_FALSE(ChangeTempo(120.0, 0.5).has_value());
}

void CalculatorMathTests::NoteLengthsAt120()
{
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::Whole, NoteFeel::Straight, 120.0), 2000.0, 1e-9));
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::Quarter, NoteFeel::Straight, 120.0), 500.0, 1e-9));
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::Quarter, NoteFeel::Dotted, 120.0), 750.0, 1e-9));
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::Quarter, NoteFeel::Triplet, 120.0), 333.3333333, 1e-6));
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::Eighth, NoteFeel::Dotted, 120.0), 375.0, 1e-9));
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::SixtyFourth, NoteFeel::Dotted, 120.0), 46.875, 1e-9));
    VERIFY_IS_TRUE(Near(NoteMilliseconds(NoteValue::SixtyFourth, NoteFeel::Triplet, 120.0), 20.8333333, 1e-6));
}

void CalculatorMathTests::NoteLengthsAsHertzAndSamples()
{
    VERIFY_IS_TRUE(Near(MillisecondsToHertz(500.0), 2.0, 1e-12));
    VERIFY_IS_TRUE(Near(MillisecondsToHertz(0.0), 0.0, 1e-12));
    VERIFY_IS_TRUE(Near(MillisecondsToSamples(500.0, 48000.0), 24000.0, 1e-9));
    VERIFY_IS_TRUE(Near(SamplesToMilliseconds(128.0, 48000.0), 2.6666666667, 1e-9));
    VERIFY_IS_TRUE(Near(SamplesToMilliseconds(1536000.0, 48000.0), 32000.0, 1e-9));
}

void CalculatorMathTests::TempoChangeGivesSpeedLengthAndPitch()
{
    auto const change = ChangeTempo(120.0, 128.0);
    VERIFY_IS_TRUE(change.has_value());
    VERIFY_IS_TRUE(Near(change->Percent, 6.6666666667, 1e-9));
    VERIFY_IS_TRUE(Near(change->LengthRatio, 0.9375, 1e-12));
    VERIFY_IS_TRUE(Near(change->Semitones, 1.1173128527, 1e-9));
    VERIFY_IS_TRUE(Near(*TempoAfterPercent(120.0, 6.6666666667), 128.0, 1e-6));
}

// ---------------------------------------------------------------- notes and pitch

void CalculatorMathTests::MiddleCIsC3LikeTheApi()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"C3" }, NoteName(60, DefaultMiddleCOctave, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"A3" }, NoteName(69, DefaultMiddleCOctave, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"C-2" }, NoteName(0, DefaultMiddleCOctave, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"G8" }, NoteName(127, DefaultMiddleCOctave, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"C\u266F3" }, NoteName(61, DefaultMiddleCOctave, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"B\u266D3" }, NoteName(70, DefaultMiddleCOctave, true));
    VERIFY_ARE_EQUAL(std::wstring{ L"A3 (69)" }, NoteNameWithNumber(69, DefaultMiddleCOctave));
    VERIFY_IS_TRUE(NoteName(128, DefaultMiddleCOctave, false).empty());

    // the API's default
    VERIFY_ARE_EQUAL(-2, NoteOctave(0, 3));
    VERIFY_ARE_EQUAL(3, NoteOctave(60, 3));
}

void CalculatorMathTests::MiddleCCanBeAnotherOctave()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"C4" }, NoteName(60, 4, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"A4" }, NoteName(69, 4, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"C5" }, NoteName(60, 5, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"C-1" }, NoteName(0, 4, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"G9" }, NoteName(127, 4, false));
    VERIFY_ARE_EQUAL(4, NoteOctave(60, 4));
    VERIFY_ARE_EQUAL(5, NoteOctave(60, 5));

    // out of the API's range counts as the default
    VERIFY_ARE_EQUAL(std::wstring{ L"C3" }, NoteName(60, 9, false));
}

void CalculatorMathTests::ParsesNotesWithTheChosenMiddleC()
{
    VERIFY_ARE_EQUAL(69, *ParseNote(L"A3", 3));
    VERIFY_ARE_EQUAL(69, *ParseNote(L"A4", 4));
    VERIFY_ARE_EQUAL(69, *ParseNote(L"69", 4));
    VERIFY_ARE_EQUAL(69, *ParseNote(L"A3 (69)", 4));
    VERIFY_ARE_EQUAL(70, *ParseNote(L"Bb3", 3));
    VERIFY_ARE_EQUAL(66, *ParseNote(L"F\u266F3", 3));
    VERIFY_ARE_EQUAL(0, *ParseNote(L"C-2", 3));
    VERIFY_IS_FALSE(ParseNote(L"H3", 3).has_value());
    VERIFY_IS_FALSE(ParseNote(L"G#8", 3).has_value());
    VERIFY_IS_FALSE(ParseNote(L"", 3).has_value());
}

void CalculatorMathTests::EqualTemperamentFrequencies()
{
    Tuning const tuning{};
    VERIFY_IS_TRUE(Near(NoteFrequency(69, tuning), 440.0, 1e-9));
    VERIFY_IS_TRUE(Near(NoteFrequency(60, tuning), 261.6255653006, 1e-9));
    VERIFY_IS_TRUE(Near(NoteFrequency(40, tuning), 82.4068892282, 1e-9));
    VERIFY_IS_TRUE(Near(NoteFrequency(69.5, tuning), 452.8929841231, 1e-9));

    Tuning const baroque{ 415.0, Temperament::Equal, 0 };
    VERIFY_IS_TRUE(Near(NoteFrequency(69, baroque), 415.0, 1e-9));
}

void CalculatorMathTests::FrequencyToNearestNote()
{
    auto const nearest = NearestNoteToFrequency(450.0, Tuning{});
    VERIFY_IS_TRUE(nearest.has_value());
    VERIFY_ARE_EQUAL(69, nearest->Note);
    VERIFY_IS_TRUE(Near(nearest->Cents, 38.9057732309, 1e-9));
    VERIFY_IS_TRUE(Near(FractionalNote(450.0, 440.0), 69.3890577323, 1e-9));

    auto const flat = NearestNoteToFrequency(430.0, Tuning{});
    VERIFY_ARE_EQUAL(69, flat->Note);
    VERIFY_IS_TRUE(flat->Cents < 0.0);

    VERIFY_IS_FALSE(NearestNoteToFrequency(0.0, Tuning{}).has_value());
    VERIFY_IS_FALSE(NearestNoteToFrequency(40000.0, Tuning{}).has_value());
}

void CalculatorMathTests::EveryTemperamentKeepsTheReferenceNote()
{
    for (int32_t kind = 0; kind < TemperamentCount; ++kind)
    {
        for (int32_t root = 0; root < 12; ++root)
        {
            Tuning const tuning{ 440.0, static_cast<Temperament>(kind), root };
            VERIFY_IS_TRUE(Near(NoteFrequency(69, tuning), 440.0, 1e-9));
            VERIFY_IS_TRUE(Near(NoteFrequency(57, tuning), 220.0, 1e-9));

            auto const cents = TemperamentCents(static_cast<Temperament>(kind));
            VERIFY_IS_TRUE(Near(cents[0], 0.0, 1e-9));

            for (size_t i = 1; i < 12; ++i)
            {
                VERIFY_IS_TRUE(cents[i] > cents[i - 1]);
            }
        }
    }
}

void CalculatorMathTests::JustIntonationHasPureThirdsAndFifths()
{
    Tuning const tuning{ 440.0, Temperament::JustIntonation, 0 };
    auto const c = NoteFrequency(60, tuning);
    VERIFY_IS_TRUE(Near(NoteFrequency(64, tuning) / c, 5.0 / 4.0, 1e-12));
    VERIFY_IS_TRUE(Near(NoteFrequency(67, tuning) / c, 3.0 / 2.0, 1e-12));
    VERIFY_IS_TRUE(Near(TemperamentCents(Temperament::JustIntonation)[4], 386.3137138648, 1e-9));
}

void CalculatorMathTests::MeantoneHasPureMajorThirds()
{
    auto const cents = TemperamentCents(Temperament::QuarterCommaMeantone);
    VERIFY_IS_TRUE(Near(cents[4], 386.3137138648, 1e-9));
    VERIFY_IS_TRUE(Near(cents[7], 696.5784284662, 1e-9));
    // the chain runs E-flat to G-sharp, so the minor third is three fifths down
    VERIFY_IS_TRUE(Near(cents[3], 310.2647146014, 1e-6));
}

void CalculatorMathTests::PythagoreanAndWerckmeisterTables()
{
    VERIFY_IS_TRUE(Near(TemperamentCents(Temperament::Pythagorean)[7], 701.9550008654, 1e-9));
    VERIFY_IS_TRUE(Near(TemperamentCents(Temperament::Pythagorean)[4], 407.8200034615, 1e-9));
    VERIFY_IS_TRUE(Near(TemperamentCents(Temperament::WerckmeisterIII)[4], 390.225, 1e-9));
    VERIFY_IS_TRUE(Near(TemperamentCents(Temperament::Equal)[11], 1100.0, 1e-12));
}

void CalculatorMathTests::IntervalsBetweenNotes()
{
    auto const fifth = IntervalBetween(60, 67);
    VERIFY_ARE_EQUAL(7, fifth.Semitones);
    VERIFY_ARE_EQUAL(7, fifth.NameIndex);
    VERIFY_ARE_EQUAL(0, fifth.Octaves);
    VERIFY_IS_TRUE(Near(fifth.EqualRatio, 1.4983070769, 1e-9));
    VERIFY_IS_TRUE(Near(fifth.PureMinusEqualCents, 1.9550008654, 1e-9));

    auto const down = IntervalBetween(67, 48);
    VERIFY_ARE_EQUAL(-19, down.Semitones);
    VERIFY_ARE_EQUAL(7, down.NameIndex);
    VERIFY_ARE_EQUAL(1, down.Octaves);
}

// ---------------------------------------------------------------- MIDI 2.0 values

void CalculatorMathTests::MinCenterMaxMatchesTheSpecTables()
{
    // M2-115 Table 6, 7 to 32 bits
    VERIFY_ARE_EQUAL(0x00000000u, ScaleUpMinCenterMax(0, 7, 32));
    VERIFY_ARE_EQUAL(0x0A000000u, ScaleUpMinCenterMax(5, 7, 32));
    VERIFY_ARE_EQUAL(0x3C000000u, ScaleUpMinCenterMax(30, 7, 32));
    VERIFY_ARE_EQUAL(0x80000000u, ScaleUpMinCenterMax(64, 7, 32));
    VERIFY_ARE_EQUAL(0x8C30C30Cu, ScaleUpMinCenterMax(70, 7, 32));
    VERIFY_ARE_EQUAL(0xC1041041u, ScaleUpMinCenterMax(96, 7, 32));
    VERIFY_ARE_EQUAL(0xF1C71C71u, ScaleUpMinCenterMax(120, 7, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, ScaleUpMinCenterMax(127, 7, 32));

    // M2-115 Table 7, 16 to 32 bits
    VERIFY_ARE_EQUAL(0x00050000u, ScaleUpMinCenterMax(5, 16, 32));
    VERIFY_ARE_EQUAL(0x80000000u, ScaleUpMinCenterMax(32768, 16, 32));
    VERIFY_ARE_EQUAL(0x9C403880u, ScaleUpMinCenterMax(40000, 16, 32));
    VERIFY_ARE_EQUAL(0xC0008001u, ScaleUpMinCenterMax(49152, 16, 32));
    VERIFY_ARE_EQUAL(0xFDE8FBD1u, ScaleUpMinCenterMax(65000, 16, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, ScaleUpMinCenterMax(65535, 16, 32));

    // the comps' velocity example
    VERIFY_ARE_EQUAL(0xC924u, ScaleUpMinCenterMax(100, 7, 16));
    VERIFY_ARE_EQUAL(0xC9249249u, ScaleUpMinCenterMax(100, 7, 32));
    VERIFY_ARE_EQUAL(12873u, ScaleUpMinCenterMax(100, 7, 14));

    // one bit goes to the ends
    VERIFY_ARE_EQUAL(0xFFFFu, ScaleUpMinCenterMax(1, 1, 16));
    VERIFY_ARE_EQUAL(0u, ScaleUpMinCenterMax(0, 1, 16));
}

void CalculatorMathTests::MinCenterMaxDownscaleCutsBits()
{
    VERIFY_ARE_EQUAL(100u, ScaleDownMinCenterMax(0xC924, 16, 7));
    VERIFY_ARE_EQUAL(100u, ScaleDownMinCenterMax(0xC9249249u, 32, 7));
    VERIFY_ARE_EQUAL(127u, ScaleDownMinCenterMax(0xFFFFFFFFu, 32, 7));

    for (uint32_t v = 0; v < 128; ++v)
    {
        VERIFY_ARE_EQUAL(v, ScaleDownMinCenterMax(ScaleUpMinCenterMax(v, 7, 32), 32, 7));
    }
}

void CalculatorMathTests::ZeroExtensionMatchesTheSpecTables()
{
    // M2-115 Table 9
    VERIFY_ARE_EQUAL(5120u, ScaleUpZeroExtension(10, 7, 16));
    VERIFY_ARE_EQUAL(32768u, ScaleUpZeroExtension(64, 7, 16));
    VERIFY_ARE_EQUAL(44544u, ScaleUpZeroExtension(87, 7, 16));
    VERIFY_ARE_EQUAL(65024u, ScaleUpZeroExtension(127, 7, 16));

    // M2-115 Table 10
    VERIFY_ARE_EQUAL(10u, ScaleDownZeroExtension(5120, 16, 7));
    VERIFY_ARE_EQUAL(11u, ScaleDownZeroExtension(5631, 16, 7));
    VERIFY_ARE_EQUAL(64u, ScaleDownZeroExtension(32768, 16, 7));
    VERIFY_ARE_EQUAL(87u, ScaleDownZeroExtension(44544, 16, 7));
    VERIFY_ARE_EQUAL(87u, ScaleDownZeroExtension(44730, 16, 7));
    VERIFY_ARE_EQUAL(88u, ScaleDownZeroExtension(44800, 16, 7));
    VERIFY_ARE_EQUAL(127u, ScaleDownZeroExtension(65024, 16, 7));
    VERIFY_ARE_EQUAL(127u, ScaleDownZeroExtension(65535, 16, 7));

    // a 32-bit value near the top can't wrap when half a step is added
    VERIFY_ARE_EQUAL(0xFFFFu, ScaleDownZeroExtension(0xFFFFFFFFu, 32, 16));
}

void CalculatorMathTests::Pitch79AndPitch725()
{
    auto const note = FractionalNote(450.0, 440.0);
    VERIFY_ARE_EQUAL(uint16_t{ 0x8AC7 }, Pitch79FromNote(note));
    VERIFY_ARE_EQUAL(0x8AC73293u, Pitch725FromNote(note));

    VERIFY_IS_TRUE(Near(NoteFromPitch79(0x8AC7), 69.0 + 199.0 / 512.0, 1e-12));
    VERIFY_IS_TRUE(Near(NoteFrequency(NoteFromPitch79(0x8AC7), Tuning{}), 449.9899705153, 1e-6));
    VERIFY_IS_TRUE(Near((NoteFromPitch725(0x8AC73293) - 69.0) * 100.0, 38.9057725668, 1e-9));

    VERIFY_ARE_EQUAL(uint16_t{ 69u << 9 }, Pitch79FromNote(69.0));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, Pitch79FromNote(-3.0));
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, Pitch79FromNote(200.0));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, Pitch725FromNote(128.0));
}

void CalculatorMathTests::Pitch79WidensTo725WithZeros()
{
    VERIFY_ARE_EQUAL(0x8AC70000u, ScaleUpZeroExtension(0x8AC7, 16, 32));
    VERIFY_ARE_EQUAL(0x8AC7u, ScaleDownZeroExtension(0x8AC73293u, 32, 16));
}

void CalculatorMathTests::PitchBendInBothProtocols()
{
    auto const cents = (FractionalNote(450.0, 440.0) - 69.0) * 100.0;

    VERIFY_ARE_EQUAL(0x98E65267u, PitchBend32FromCents(cents, 200.0));
    VERIFY_ARE_EQUAL(uint16_t{ 9785 }, PitchBend14FromCents(cents, 200.0));
    VERIFY_ARE_EQUAL(0x98E4C726u, ScaleUpMinCenterMax(9785, 14, 32));

    VERIFY_ARE_EQUAL(PitchBend32Center, PitchBend32FromCents(0.0, 200.0));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, PitchBend32FromCents(200.0, 200.0));
    VERIFY_ARE_EQUAL(0u, PitchBend32FromCents(-200.0, 200.0));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, PitchBend32FromCents(900.0, 200.0));
    VERIFY_ARE_EQUAL(uint16_t{ 0x3FFF }, PitchBend14FromCents(200.0, 200.0));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, PitchBend14FromCents(-200.0, 200.0));

    VERIFY_IS_TRUE(Near(CentsFromPitchBend32(0x98E65267u, 200.0), cents, 1e-6));
    VERIFY_IS_TRUE(Near(CentsFromPitchBend14(9785, 200.0), cents, 0.02));
    VERIFY_IS_TRUE(Near(CentsFromPitchBend32(0, 200.0), -200.0, 1e-12));
}

void CalculatorMathTests::BendRangeAsRpnData()
{
    VERIFY_ARE_EQUAL(0x04000000u, PitchBendRangeRpnData(2, 0));
    VERIFY_ARE_EQUAL(0x18000000u, PitchBendRangeRpnData(12, 0));
    VERIFY_ARE_EQUAL((2u << 25) | (50u << 18), PitchBendRangeRpnData(2, 50));
}

void CalculatorMathTests::UmpTiming()
{
    VERIFY_IS_TRUE(Near(JrTicksToMilliseconds(0x1234), 149.12, 1e-9));
    VERIFY_IS_TRUE(Near(JrTicksToMilliseconds(1), 0.032, 1e-12));
    VERIFY_IS_TRUE(Near(JrTicksToMilliseconds(0xFFFF) / 1000.0, 2.09712, 1e-9));
    VERIFY_IS_TRUE(Near(*DeltaClockstampMilliseconds(480, 960, 120.0), 250.0, 1e-9));
    VERIFY_IS_FALSE(DeltaClockstampMilliseconds(480, 0, 120.0).has_value());
}

void CalculatorMathTests::ManufacturerIds()
{
    VERIFY_ARE_EQUAL(uint16_t{ 0xA06B }, ManufacturerIdFromMidi1(Midi1ManufacturerId{ 0x00, 0x20, 0x6B, true }));
    VERIFY_ARE_EQUAL(uint16_t{ 0x0041 }, ManufacturerIdFromMidi1(Midi1ManufacturerId{ 0x41, 0, 0, false }));

    auto const three = Midi1FromManufacturerId(0xA06B);
    VERIFY_IS_TRUE(three.IsThreeBytes);
    VERIFY_ARE_EQUAL(uint8_t{ 0x00 }, three.Byte1);
    VERIFY_ARE_EQUAL(uint8_t{ 0x20 }, three.Byte2);
    VERIFY_ARE_EQUAL(uint8_t{ 0x6B }, three.Byte3);

    auto const one = Midi1FromManufacturerId(0x0041);
    VERIFY_IS_FALSE(one.IsThreeBytes);
    VERIFY_ARE_EQUAL(uint8_t{ 0x41 }, one.Byte1);
}

void CalculatorMathTests::EveryUmpLayoutFillsItsWordsExactly()
{
    auto const& layouts = UmpMessageLayouts();
    VERIFY_IS_FALSE(layouts.empty());

    bool typeSeen[16]{};
    uint8_t previousType{ 0 };

    for (auto const& layout : layouts)
    {
        WEX::Logging::Log::Comment(std::wstring{ layout.NameKey }.c_str());

        // grouped by message type, in order, so the page draws one heading for each
        VERIFY_IS_TRUE(layout.MessageType >= previousType);
        previousType = layout.MessageType;
        typeSeen[layout.MessageType] = true;

        VERIFY_ARE_EQUAL(UmpWordsForMessageType(layout.MessageType), layout.Words);

        uint32_t bits{ 0 };

        for (auto const& field : layout.Fields)
        {
            VERIFY_IS_TRUE(field.Bits > 0);

            if (field.Fixed.has_value())
            {
                VERIFY_IS_TRUE(field.Bits >= 32 || field.Fixed.value() < (1u << field.Bits));
            }

            bits += field.Bits;
        }

        VERIFY_ARE_EQUAL(uint32_t{ layout.Words } * 32u, bits);

        VERIFY_IS_TRUE(layout.Fields.front().Key == L"MessageType");
        VERIFY_ARE_EQUAL(uint32_t{ layout.MessageType }, layout.Fields.front().Fixed.value_or(0xFF));
    }

    for (auto const seen : typeSeen)
    {
        VERIFY_IS_TRUE(seen);
    }

    // MIDI 2.0 Note On: velocity starts the second word, the attribute fills the rest of it
    auto const noteOn = std::find_if(layouts.begin(), layouts.end(), [](UmpMessageLayout const& l) { return l.NameKey == L"Midi2NoteOn"; });
    VERIFY_IS_TRUE(noteOn != layouts.end());

    uint32_t position{ 0 };

    for (auto const& field : noteOn->Fields)
    {
        if (field.Key == L"Velocity")
        {
            VERIFY_ARE_EQUAL(32u, position);
            VERIFY_ARE_EQUAL(uint8_t{ 16 }, field.Bits);
        }

        position += field.Bits;
    }

    // System Exclusive (7-bit): each data byte is a 0 bit and 7 data bits, as in MIDI 1.0
    auto const sysEx7 = std::find_if(layouts.begin(), layouts.end(), [](UmpMessageLayout const& l) { return l.NameKey == L"SysEx7"; });
    VERIFY_IS_TRUE(sysEx7 != layouts.end());

    auto const dataBytes = std::count_if(sysEx7->Fields.begin(), sysEx7->Fields.end(),
        [](UmpField const& f) { return f.Key == L"DataByte" && f.Bits == 7; });
    VERIFY_ARE_EQUAL(ptrdiff_t{ 6 }, dataBytes);
}

// ---------------------------------------------------------------- Windows time values

void CalculatorMathTests::FileTimeToOtherFormats()
{
    // 2026-11-12 00:30:00.123 UTC
    int64_t const fileTime = 134389170001230000;
    VERIFY_ARE_EQUAL(int64_t{ 639300402001230000 }, FileTimeToDotNetTicks(fileTime));
    VERIFY_ARE_EQUAL(fileTime, DotNetTicksToFileTime(639300402001230000));
    VERIFY_ARE_EQUAL(int64_t{ 1794443400123 }, FileTimeToUnixMilliseconds(fileTime));
    VERIFY_IS_TRUE(Near(FileTimeToUnixSeconds(fileTime), 1794443400.123, 1e-6));
    VERIFY_ARE_EQUAL(fileTime, UnixMillisecondsToFileTime(1794443400123));
    VERIFY_ARE_EQUAL(UnixEpochAsFileTime, UnixSecondsToFileTime(0.0));

    // before 1970 rounds down, not toward zero
    VERIFY_ARE_EQUAL(int64_t{ -1 }, FileTimeToUnixMilliseconds(UnixEpochAsFileTime - 1));
}

void CalculatorMathTests::TimestampsToSecondsKeepTheirDigits()
{
    VERIFY_IS_TRUE(Near(TicksToSeconds(2892714813833ull, 10000000), 289271.4813833, 1e-7));
    VERIFY_IS_TRUE(Near(TicksToSeconds(2500000, 10000000) * 1000.0, 250.0, 1e-9));
    VERIFY_IS_TRUE(Near(TicksToSeconds(5, 0), 0.0, 1e-12));
    VERIFY_ARE_EQUAL(2892717313833ull, *OffsetTimestamp(2892714813833ull, 0.25, 10000000));
    VERIFY_IS_FALSE(OffsetTimestamp(100, -1.0, 10000000).has_value());
}

void CalculatorMathTests::TimestampsAndClockTime()
{
    // the comps: "now" is 7:38:02.481 PM Eastern, 2026-11-12 00:38:02.481 UTC
    ClockPair const now{ 2892714813833ull, 134389174824810000, 10000000 };

    VERIFY_ARE_EQUAL(int64_t{ 134389170001230000 }, *FileTimeForTimestamp(2887891233833ull, now));
    VERIFY_ARE_EQUAL(2887891233833ull, *TimestampForFileTime(134389170001230000, now));

    // in the future works too
    VERIFY_ARE_EQUAL(now.FileTime + 10000000, *FileTimeForTimestamp(now.Timestamp + 10000000, now));

    // before the PC started there's no timestamp
    VERIFY_IS_FALSE(TimestampForFileTime(now.FileTime - 300000 * HundredNanosecondsPerSecond, now).has_value());
}

void CalculatorMathTests::SplitsSecondsIntoHoursAndMinutes()
{
    auto const split = SplitSeconds(289271.4813833);
    VERIFY_ARE_EQUAL(80ull, split.Hours);
    VERIFY_ARE_EQUAL(21u, split.Minutes);
    VERIFY_IS_TRUE(Near(split.Seconds, 11.4813833, 1e-6));

    auto const zero = SplitSeconds(-5.0);
    VERIFY_ARE_EQUAL(0ull, zero.Hours);
}

// ---------------------------------------------------------------- timecode and samples

void CalculatorMathTests::DropFrameSkipsTwoNumbersAMinute()
{
    auto const rate = FrameRate::Fps2997Drop;

    VERIFY_ARE_EQUAL(int64_t{ 1800 }, TimecodeToFrames({ false, 0, 1, 0, 2 }, rate));
    VERIFY_ARE_EQUAL(int64_t{ 17982 }, TimecodeToFrames({ false, 0, 10, 0, 0 }, rate));
    VERIFY_ARE_EQUAL(int64_t{ 107892 }, TimecodeToFrames({ false, 1, 0, 0, 0 }, rate));

    VERIFY_ARE_EQUAL(std::wstring{ L"00:00:59;29" }, FormatTimecode(FramesToTimecode(1799, rate), rate));
    VERIFY_ARE_EQUAL(std::wstring{ L"00:01:00;02" }, FormatTimecode(FramesToTimecode(1800, rate), rate));
    VERIFY_ARE_EQUAL(std::wstring{ L"00:10:00;00" }, FormatTimecode(FramesToTimecode(17982, rate), rate));

    // the tenth minute keeps its numbers, the others lose two
    VERIFY_IS_TRUE(IsSkippedFrameNumber({ false, 0, 1, 0, 1 }, rate));
    VERIFY_IS_FALSE(IsSkippedFrameNumber({ false, 0, 10, 0, 1 }, rate));
    VERIFY_IS_FALSE(IsSkippedFrameNumber({ false, 0, 1, 0, 1 }, FrameRate::Fps2997));

    // every frame number of the first twenty minutes comes back to the same frame
    for (int64_t frames = 0; frames < 30 * 60 * 20; ++frames)
    {
        auto const timecode = FramesToTimecode(frames, rate);
        VERIFY_IS_TRUE(IsValidTimecode(timecode, rate));
        VERIFY_ARE_EQUAL(frames, TimecodeToFrames(timecode, rate));
    }
}

void CalculatorMathTests::DropFrameAt5994SkipsFour()
{
    auto const rate = FrameRate::Fps5994Drop;

    VERIFY_ARE_EQUAL(int64_t{ 3600 }, TimecodeToFrames({ false, 0, 1, 0, 4 }, rate));
    VERIFY_ARE_EQUAL(int64_t{ 215784 }, TimecodeToFrames({ false, 1, 0, 0, 0 }, rate));
    VERIFY_IS_TRUE(IsSkippedFrameNumber({ false, 0, 1, 0, 3 }, rate));
    VERIFY_ARE_EQUAL(std::wstring{ L"00:01:00;04" }, FormatTimecode(FramesToTimecode(3600, rate), rate));

    for (int64_t frames = 0; frames < 60 * 60 * 11; ++frames)
    {
        VERIFY_ARE_EQUAL(frames, TimecodeToFrames(FramesToTimecode(frames, rate), rate));
    }
}

void CalculatorMathTests::TimecodeTypingFillsFromTheRight()
{
    auto const at25 = FrameRate::Fps25;

    auto parsed = ParseTimecode(L"1:20", at25);
    VERIFY_IS_TRUE(parsed.has_value());
    VERIFY_ARE_EQUAL(int64_t{ 45 }, TimecodeToFrames(*parsed, at25));

    // digits on their own fill two at a time
    parsed = ParseTimecode(L"1000", at25);
    VERIFY_IS_TRUE(parsed.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"00:00:10:00" }, FormatTimecode(*parsed, at25));

    parsed = ParseTimecode(L"100000000", at25);
    VERIFY_IS_TRUE(parsed.has_value());
    VERIFY_ARE_EQUAL(uint32_t{ 100 }, parsed->Hours);

    // either separator, whatever the rate
    VERIFY_IS_TRUE(ParseTimecode(L"01:00:00:00", FrameRate::Fps2997Drop).has_value());
    VERIFY_IS_TRUE(ParseTimecode(L" 01;00;00;00 ", at25).has_value());

    parsed = ParseTimecode(L"-0:10", at25);
    VERIFY_IS_TRUE(parsed.has_value());
    VERIFY_ARE_EQUAL(int64_t{ -10 }, TimecodeToFrames(*parsed, at25));
    VERIFY_ARE_EQUAL(std::wstring{ L"-00:00:00:10" }, FormatTimecode(*parsed, at25));
    VERIFY_IS_FALSE(ParseTimecode(L"-0", at25)->Negative);

    VERIFY_IS_FALSE(ParseTimecode(L"1:25", at25).has_value());
    VERIFY_IS_FALSE(ParseTimecode(L"0:60:00", at25).has_value());
    VERIFY_IS_FALSE(ParseTimecode(L"00:01:00;00", FrameRate::Fps2997Drop).has_value());
    VERIFY_IS_TRUE(ParseTimecode(L"00:01:00;02", FrameRate::Fps2997Drop).has_value());
    VERIFY_IS_FALSE(ParseTimecode(L"1::2", at25).has_value());
    VERIFY_IS_FALSE(ParseTimecode(L"1:2:3:4:5", at25).has_value());
    VERIFY_IS_FALSE(ParseTimecode(L"ten", at25).has_value());
    VERIFY_IS_FALSE(ParseTimecode(L"", at25).has_value());
}

void CalculatorMathTests::TimecodeAgreesWithMidiTimeCode()
{
    // the four rates MIDI Time Code carries
    std::pair<FrameRate, midiapp::MidiTimeCodeFrameRate> const rates[]{
        { FrameRate::Fps24, midiapp::MidiTimeCodeFrameRate::Frames24 },
        { FrameRate::Fps25, midiapp::MidiTimeCodeFrameRate::Frames25 },
        { FrameRate::Fps2997Drop, midiapp::MidiTimeCodeFrameRate::Frames2997Drop },
        { FrameRate::Fps30, midiapp::MidiTimeCodeFrameRate::Frames30 } };

    for (auto const& [ours, theirs] : rates)
    {
        // every frame of the first two minutes, then a spread across the day
        auto const day = TimecodeToFrames({ false, 23, 59, 59, static_cast<uint32_t>(NominalFramesPerSecond(ours) - 1) }, ours);

        for (int64_t frames = 0; frames <= day; frames += (frames < 3600 ? 1 : 997))
        {
            auto const mine = FramesToTimecode(frames, ours);
            auto const shared = midiapp::PositionAfterFrames({}, theirs, static_cast<uint64_t>(frames));

            VERIFY_ARE_EQUAL(static_cast<uint32_t>(shared.Hours), mine.Hours);
            VERIFY_ARE_EQUAL(static_cast<uint32_t>(shared.Minutes), mine.Minutes);
            VERIFY_ARE_EQUAL(static_cast<uint32_t>(shared.Seconds), mine.Seconds);
            VERIFY_ARE_EQUAL(static_cast<uint32_t>(shared.Frames), mine.Frames);
            VERIFY_ARE_EQUAL(midiapp::FormatPosition(shared, theirs), FormatTimecode(mine, ours));
        }

        VERIFY_IS_TRUE(Near(FramesPerSecond(ours), 1.0 / midiapp::SecondsPerFrame(theirs), 1e-9));
    }
}

void CalculatorMathTests::TimecodeToRealTimeSamplesAndBars()
{
    // the values in the comp: 01:00:00;00 at 29.97 drop frame
    auto const rate = FrameRate::Fps2997Drop;
    auto const frames = TimecodeToFrames(*ParseTimecode(L"01:00:00;00", rate), rate);
    auto const seconds = FramesToSeconds(frames, rate);

    VERIFY_IS_TRUE(Near(seconds, 3599.9964, 1e-9));
    VERIFY_ARE_EQUAL(172799827ll, static_cast<long long>(std::floor(seconds * 48000.0)));

    auto position = BarPositionAt(seconds, 120.0, 4, 4);
    VERIFY_IS_TRUE(position.has_value());
    VERIFY_ARE_EQUAL(uint64_t{ 1800 }, position->Bar);
    VERIFY_ARE_EQUAL(uint32_t{ 4 }, position->Beat);
    VERIFY_IS_TRUE(Near(position->BeatFraction, 0.9928, 1e-6));

    // the start of a bar is beat 1 of the next bar, not beat 5 of this one
    position = BarPositionAt(4.0, 120.0, 4, 4);
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, position->Bar);
    VERIFY_ARE_EQUAL(uint32_t{ 1 }, position->Beat);

    // 6/8 counts eighth notes
    position = BarPositionAt(1.25, 120.0, 6, 8);
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, position->Bar);
    VERIFY_ARE_EQUAL(uint32_t{ 6 }, position->Beat);
    VERIFY_IS_FALSE(BarPositionAt(-1.0, 120.0, 4, 4).has_value());

    // the comp's sum
    auto const sum = frames + TimecodeToFrames(*ParseTimecode(L"00:00:30;00", rate), rate);
    VERIFY_ARE_EQUAL(int64_t{ 108792 }, sum);
    VERIFY_ARE_EQUAL(std::wstring{ L"01:00:30;00" }, FormatTimecode(FramesToTimecode(sum, rate), rate));
}

void CalculatorMathTests::SameMomentAtAnotherFrameRate()
{
    auto moment = ConvertFrames(107892, FrameRate::Fps2997Drop, FrameRate::Fps25);
    VERIFY_ARE_EQUAL(int64_t{ 89999 }, moment.Frames);
    VERIFY_IS_TRUE(Near(moment.Leftover, 0.91, 1e-9));
    VERIFY_ARE_EQUAL(std::wstring{ L"00:59:59:24" }, FormatTimecode(FramesToTimecode(moment.Frames, FrameRate::Fps25), FrameRate::Fps25));

    moment = ConvertFrames(24, FrameRate::Fps23976, FrameRate::Fps24);
    VERIFY_ARE_EQUAL(int64_t{ 24 }, moment.Frames);
    VERIFY_IS_TRUE(Near(moment.Leftover, 0.024, 1e-9));

    // a negative length rounds down, so what's left over is never negative
    moment = ConvertFrames(-1, FrameRate::Fps24, FrameRate::Fps25);
    VERIFY_ARE_EQUAL(int64_t{ -2 }, moment.Frames);
    VERIFY_IS_TRUE(moment.Leftover >= 0.0 && moment.Leftover < 1.0);

    moment = SecondsToFrames(1.0, FrameRate::Fps25);
    VERIFY_ARE_EQUAL(int64_t{ 25 }, moment.Frames);
    VERIFY_IS_TRUE(Near(moment.Leftover, 0.0, 1e-9));
}

void CalculatorMathTests::BufferLengths()
{
    VERIFY_IS_TRUE(Near(BufferMilliseconds(128, 48000.0), 2.6667, 1e-4));
    VERIFY_IS_TRUE(Near(BufferMilliseconds(1024, 44100.0), 23.2200, 1e-4));
    VERIFY_IS_TRUE(Near(BufferMilliseconds(32, 0.0), 0.0, 1e-12));
}

// ---------------------------------------------------------------- chords and scales

void CalculatorMathTests::ChordToNotesVoicesLikeTheSequencer()
{
    // the comp: Dm7/G is G2 under D3 F3 A3 C4
    auto const parsed = midiapp::ParseChordName(L"Dm7/G");
    VERIFY_IS_TRUE(parsed.has_value());
    VERIFY_IS_FALSE(parsed->NoChord);
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, parsed->Chord.Root);
    VERIFY_IS_TRUE(parsed->Chord.Type == midiapp::ChordType::Minor7);
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, *parsed->Chord.Bass);

    VERIFY_IS_TRUE((std::vector<uint8_t>{ 55, 62, 65, 69, 72 }) == midiapp::ChordNotes(parsed->Chord));
    VERIFY_IS_TRUE((std::vector<uint8_t>{ 0, 3, 7, 10 }) == midiapp::ChordIntervals(midiapp::ChordType::Minor7));
    VERIFY_ARE_EQUAL(std::wstring{ L"Dm7/G" }, midiapp::ChordName(parsed->Chord, nullptr));

    // the other spellings the comp's callout lists
    VERIFY_ARE_EQUAL(std::wstring{ L"B\u266Dmaj7" }, midiapp::ChordName(midiapp::ParseChordName(L"B\u266Dmaj7")->Chord, nullptr));
    VERIFY_ARE_EQUAL(std::wstring{ L"F\u266Fm7\u266D5" }, midiapp::ChordName(midiapp::ParseChordName(L"F#m7b5")->Chord, nullptr));
    VERIFY_ARE_EQUAL(std::wstring{ L"C/E" }, midiapp::ChordName(midiapp::ParseChordName(L"C/E")->Chord, nullptr));
    VERIFY_IS_FALSE(midiapp::ParseChordName(L"H7").has_value());
    VERIFY_IS_FALSE(midiapp::ParseChordName(L"Cm7/X").has_value());
}

void CalculatorMathTests::NamesChordsFromNotes()
{
    // the comp: C E G A with C lowest is C6 first, then Am7 over C
    auto names = midiapp::NameChords({ 60, 64, 67, 69 });
    VERIFY_IS_TRUE(names.size() >= 2);
    VERIFY_ARE_EQUAL(std::wstring{ L"C6" }, midiapp::ChordName(names[0], nullptr));
    VERIFY_ARE_EQUAL(std::wstring{ L"Am7/C" }, midiapp::ChordName(names[1], nullptr));

    // order and octaves don't matter, only which note is lowest
    names = midiapp::NameChords({ 76, 55, 72 });
    VERIFY_ARE_EQUAL(size_t{ 1 }, names.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"C/G" }, midiapp::ChordName(names[0], nullptr));

    // every name it gives reads back as the same notes
    for (auto const& chord : midiapp::NameChords({ 62, 65, 69, 72 }))
    {
        auto const again = midiapp::ParseChordName(midiapp::ChordName(chord, nullptr));
        VERIFY_IS_TRUE(again.has_value());
        VERIFY_IS_TRUE(again->Chord == chord);
    }

    VERIFY_IS_TRUE(midiapp::NameChords({}).empty());
    VERIFY_IS_TRUE(midiapp::NameChords({ 60, 72 }).empty());
    VERIFY_IS_TRUE(midiapp::NameChords({ 60, 61, 62 }).empty());
}

void CalculatorMathTests::ChordsInAKey()
{
    // the comp: A natural minor
    midiapp::MusicKey const aMinor{ 9, midiapp::ScaleKind::NaturalMinor };
    std::wstring const names[7]{ L"Am", L"Bdim", L"C", L"Dm", L"Em", L"F", L"G" };
    std::wstring const numerals[7]{ L"i", L"ii\u00B0", L"III", L"iv", L"v", L"VI", L"VII" };

    auto const triads = midiapp::ChordsInKey(aMinor, false);
    VERIFY_ARE_EQUAL(size_t{ 7 }, triads.size());

    for (size_t i = 0; i < 7; ++i)
    {
        VERIFY_ARE_EQUAL(names[i], midiapp::ChordName(triads[i], &aMinor));
        VERIFY_ARE_EQUAL(numerals[i], midiapp::RomanNumeral(triads[i], aMinor));
        VERIFY_IS_TRUE(midiapp::ChordIsInKey(triads[i], aMinor));
    }

    auto const sevenths = midiapp::ChordsInKey({ 0, midiapp::ScaleKind::Major }, true);
    std::wstring const seventhNames[7]{ L"Cmaj7", L"Dm7", L"Em7", L"Fmaj7", L"G7", L"Am7", L"Bm7\u266D5" };

    for (size_t i = 0; i < 7; ++i)
    {
        VERIFY_ARE_EQUAL(seventhNames[i], midiapp::ChordName(sevenths[i], nullptr));
    }

    // harmonic minor's i is m(maj7) and its III aug(maj7); V gets its 7
    auto const harmonic = midiapp::ChordsInKey({ 9, midiapp::ScaleKind::HarmonicMinor }, true);
    VERIFY_IS_TRUE(harmonic[0].Type == midiapp::ChordType::MinorMajor7);
    VERIFY_IS_TRUE(harmonic[2].Type == midiapp::ChordType::AugmentedMajor7);
    VERIFY_IS_TRUE(harmonic[4].Type == midiapp::ChordType::Seventh);
    VERIFY_ARE_EQUAL(std::wstring{ L"i(maj7)" }, midiapp::RomanNumeral(harmonic[0], { 9, midiapp::ScaleKind::HarmonicMinor }));

    VERIFY_IS_TRUE((std::vector<uint8_t>{ 9, 11, 0, 2, 4, 5, 7 }) == midiapp::ScalePitchClasses(aMinor));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, midiapp::ParentMajorRoot(aMinor));
    VERIFY_ARE_EQUAL(std::wstring{ L"G\u266F" }, midiapp::NoteNameInKey(8, &aMinor));
}
void CalculatorMathTests::ChordsFromIssue1353()
{
    // the chords a customer asked for, typed the ways their keyboard's chart and lead sheets write
    // them, with the notes each one stacks above C
    struct Case
    {
        wchar_t const* Text;
        std::wstring Name;
        std::vector<uint8_t> Intervals;
    };

    std::vector<Case> const cases{
        { L"C7sus2", L"C7sus2", { 0, 2, 7, 10 } },
        { L"Cmadd9", L"Cmadd9", { 0, 3, 7, 14 } },
        { L"Cm(add9)", L"Cmadd9", { 0, 3, 7, 14 } },
        { L"C7b5", L"C7\u266D5", { 0, 4, 6, 10 } },
        { L"C7(\u266D5)", L"C7\u266D5", { 0, 4, 6, 10 } },
        { L"CmM7", L"Cm(maj7)", { 0, 3, 7, 11 } },
        { L"Cmmaj7", L"Cm(maj7)", { 0, 3, 7, 11 } },
        { L"C(b5)", L"C(\u266D5)", { 0, 4, 6 } },
        { L"CdimM7", L"Cdim(maj7)", { 0, 3, 6, 11 } },
        { L"CM7b5", L"Cmaj7\u266D5", { 0, 4, 6, 11 } },
        { L"Caug7", L"Caug7", { 0, 4, 8, 10 } },
        { L"C7#5", L"Caug7", { 0, 4, 8, 10 } },
        { L"CaugM7", L"Caug(maj7)", { 0, 4, 8, 11 } },
        { L"CMadd9", L"Cadd9", { 0, 4, 7, 14 } },
        { L"C69", L"C6/9", { 0, 4, 7, 9, 14 } },
        { L"C6/9", L"C6/9", { 0, 4, 7, 9, 14 } },
        { L"Cm69", L"Cm6/9", { 0, 3, 7, 9, 14 } },
        { L"CM6", L"C6", { 0, 4, 7, 9 } },
        { L"CM69", L"C6/9", { 0, 4, 7, 9, 14 } },
        { L"CmM6", L"Cm6", { 0, 3, 7, 9 } },
        { L"CmM9", L"Cm(maj9)", { 0, 3, 7, 11, 14 } },
        { L"CmM69", L"Cm6/9", { 0, 3, 7, 9, 14 } },
        { L"C5", L"C5", { 0, 7 } },
    };

    for (auto const& item : cases)
    {
        auto const parsed = midiapp::ParseChordName(item.Text);
        VERIFY_IS_TRUE(parsed.has_value(), item.Text);
        VERIFY_ARE_EQUAL(uint8_t{ 0 }, parsed->Chord.Root, item.Text);
        VERIFY_IS_FALSE(parsed->Chord.Bass.has_value(), item.Text);
        VERIFY_ARE_EQUAL(item.Name, midiapp::ChordName(parsed->Chord, nullptr), item.Text);
        VERIFY_IS_TRUE(item.Intervals == midiapp::ChordIntervals(parsed->Chord.Type), item.Text);
    }

    // a flat after the root is the root's: C♭ power chord, not C with a flat fifth
    auto const cFlat5 = midiapp::ParseChordName(L"Cb5");
    VERIFY_ARE_EQUAL(uint8_t{ 11 }, cFlat5->Chord.Root);
    VERIFY_IS_TRUE(cFlat5->Chord.Type == midiapp::ChordType::Power);

    // 6/9 over a bass, and a slash that isn't a bass or a 6/9
    auto const sixNineOverE = midiapp::ParseChordName(L"C6/9/E");
    VERIFY_IS_TRUE(sixNineOverE->Chord.Type == midiapp::ChordType::SixNine);
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, *sixNineOverE->Chord.Bass);
    VERIFY_IS_FALSE(midiapp::ParseChordName(L"C6/").has_value());

    // a two-note power chord gets a name; C7♭5 has the same notes as F♯7♭5
    auto const power = midiapp::NameChords({ 48, 55 });
    VERIFY_ARE_EQUAL(std::wstring{ L"C5" }, midiapp::ChordName(power.front(), nullptr));

    auto const tritone = midiapp::NameChords({ 60, 64, 66, 70 });
    VERIFY_ARE_EQUAL(std::wstring{ L"C7\u266D5" }, midiapp::ChordName(tritone[0], nullptr));
    VERIFY_ARE_EQUAL(std::wstring{ L"F\u266F7\u266D5/C" }, midiapp::ChordName(tritone[1], nullptr));
}

void CalculatorMathTests::ChordsAsSetChordName()
{
    // M2-104-UM 7.5.8: C(♭5) is Major with the 5th lowered, on channel 1 of group 1
    auto const cFlat5 = midiapp::ParseChordName(L"C(b5)")->Chord;
    auto words = midiapp::SetChordNameMessage(cFlat5, nullptr, 0, uint8_t{ 0 });
    VERIFY_ARE_EQUAL(0xD0000006u, words[0]);
    VERIFY_ARE_EQUAL(0x03014500u, words[1]);
    VERIFY_ARE_EQUAL(0x00000000u, words[2]);
    VERIFY_ARE_EQUAL(0x80000000u, words[3]);

    // B♭m7/F to the whole of group 2: B with one flat, minor 7th, bass F natural
    auto const bFlatMinor7 = midiapp::ParseChordName(L"Bbm7/F")->Chord;
    words = midiapp::SetChordNameMessage(bFlatMinor7, nullptr, 1, std::nullopt);
    VERIFY_ARE_EQUAL(0xD1100006u, words[0]);
    VERIFY_ARE_EQUAL(0xF2090000u, words[1]);
    VERIFY_ARE_EQUAL(0x06000000u, words[3]);

    // spelled in the key: in B major the same root is A♯
    midiapp::MusicKey const bMajor{ 11, midiapp::ScaleKind::Major };
    words = midiapp::SetChordNameMessage(bFlatMinor7, &bMajor, 0, uint8_t{ 0 });
    VERIFY_ARE_EQUAL(0x11u, words[1] >> 24);

    // every type, on every root, over a bass or not, reads back as the same chord
    for (size_t type = 0; type < midiapp::ChordTypeCount; ++type)
    {
        for (uint8_t root = 0; root < 12; ++root)
        {
            midiapp::ChordSymbol chord{ root, static_cast<midiapp::ChordType>(type), std::nullopt };

            for (int bass = -1; bass < 12; bass += 4)
            {
                chord.Bass = bass >= 0 && bass != root ? std::optional<uint8_t>{ static_cast<uint8_t>(bass) } : std::nullopt;

                auto const message = midiapp::SetChordNameMessage(chord, nullptr, 3, uint8_t{ 9 });
                auto const back = midiapp::ChordFromSetChordName(message.data());
                VERIFY_IS_TRUE(back.has_value());
                VERIFY_IS_FALSE(back->NoChord);
                VERIFY_IS_TRUE(back->Chord == chord);
            }
        }
    }

    // Clear Chord, and words that aren't a Set Chord Name
    uint32_t const clear[4]{ 0xD0000006, 0, 0, 0 };
    VERIFY_IS_TRUE(midiapp::ChordFromSetChordName(clear)->NoChord);

    uint32_t const keySignature[4]{ 0xD0000005, 0x03000000, 0, 0 };
    VERIFY_IS_FALSE(midiapp::ChordFromSetChordName(keySignature).has_value());
}
void CalculatorMathTests::NoteMessagesInEachFormat()
{
    // M2-115 min-center-max: the center and the top land exactly
    VERIFY_ARE_EQUAL(uint16_t{ 0x8000 }, midicalc::Velocity16(64));
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, midicalc::Velocity16(127));
    VERIFY_ARE_EQUAL(uint16_t{ 0x0000 }, midicalc::Velocity16(0));

    // M2-104-UM: MIDI 2.0 Note On is type 4 with the attribute type in the first word's low byte
    auto const on = midicalc::Midi2NoteOn({ 0, 0 }, 60, 0x8000);
    VERIFY_ARE_EQUAL(0x40903C00u, on[0]);
    VERIFY_ARE_EQUAL(0x80000000u, on[1]);

    auto const pitched = midicalc::Midi2NoteOn({ 2, 5 }, 69, 0xFFFF, midicalc::NoteAttributePitch79, 0x8AC7);
    VERIFY_ARE_EQUAL(0x42954503u, pitched[0]);
    VERIFY_ARE_EQUAL(0xFFFF8AC7u, pitched[1]);

    auto const off = midicalc::Midi2NoteOff({ 0, 0 }, 60, 0);
    VERIFY_ARE_EQUAL(0x40803C00u, off[0]);

    // MIDI 1.0 in UMP is type 2, carrying the bytes; group 2, channel 3
    auto const word = midicalc::Midi1UmpNoteOn({ 1, 2 }, 60, 100);
    VERIFY_ARE_EQUAL(0x21923C64u, word);
    VERIFY_IS_TRUE((std::vector<uint8_t>{ 0x92, 0x3C, 0x64 }) == midicalc::Midi1BytesOfUmp(word));
    VERIFY_IS_TRUE((std::vector<uint8_t>{ 0xC0, 0x05 }) == midicalc::Midi1BytesOfUmp(0x20C00500));
    VERIFY_IS_TRUE(midicalc::Midi1BytesOfUmp(0x40903C00).empty());

    // the same note in each format, and as the Scratch Pad reads it
    std::vector<midicalc::MidiMessage> messages{
        midicalc::NoteOnMessage(midicalc::MessageFormat::Midi1Bytes, { 0, 0 }, 60, 100, std::nullopt, L"Note On C3 (60)"),
        midicalc::NoteOffMessage(midicalc::MessageFormat::Midi1Bytes, { 0, 0 }, 60, L"Note Off C3 (60)") };

    VERIFY_ARE_EQUAL(std::wstring{ L"# Note On C3 (60)\n90 3C 64\n# Note Off C3 (60)\n80 3C 00\n" },
        midicalc::ScratchPadText(messages, midicalc::MessageFormat::Midi1Bytes));

    auto const midi2 = midicalc::NoteOnMessage(midicalc::MessageFormat::Midi2, { 0, 0 }, 60, 64, std::nullopt, L"");
    VERIFY_ARE_EQUAL(std::wstring{ L"40903C00 80000000" }, midicalc::FormatWords(midi2.Words));

    // a message with nothing in the format, such as a chord name as bytes, is left out
    midicalc::MidiMessage chordName{ L"Chord name C", { 0xD0000006, 0x03010000, 0, 0x80000000 }, {} };
    VERIFY_ARE_EQUAL(std::wstring{}, midicalc::ScratchPadText(std::span<midicalc::MidiMessage const>{ &chordName, 1 }, midicalc::MessageFormat::Midi1Bytes));
}
void CalculatorMathTests::ReadsHexTheWayTheScratchPadDoes()
{
    auto bytes = midicalc::ParseHexBytes(L"90 3C 64 # middle C\n0x80,3c,00 // off\n903C64");
    VERIFY_IS_TRUE(bytes.Succeeded());
    VERIFY_IS_TRUE((std::vector<uint32_t>{ 0x90, 0x3C, 0x64, 0x80, 0x3C, 0x00, 0x90, 0x3C, 0x64 }) == bytes.Values);

    VERIFY_ARE_EQUAL(std::wstring{ L"9G" }, midicalc::ParseHexBytes(L"90 9G").BadToken);
    VERIFY_ARE_EQUAL(std::wstring{ L"903" }, midicalc::ParseHexBytes(L"903").BadToken);

    auto words = midicalc::ParseHexWords(L"40903C00 0xC9240000\n# a comment\n20903C64");
    VERIFY_IS_TRUE(words.Succeeded());
    VERIFY_IS_TRUE((std::vector<uint32_t>{ 0x40903C00, 0xC9240000, 0x20903C64 }) == words.Values);
    VERIFY_ARE_EQUAL(std::wstring{ L"123456789" }, midicalc::ParseHexWords(L"123456789").BadToken);
}

void CalculatorMathTests::TranslatesBetweenProtocols()
{
    // M2-104-UM 2.1.4: words in a message by message type
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, midiapp::UmpWordCount(0x20903C64));
    VERIFY_ARE_EQUAL(uint8_t{ 2 }, midiapp::UmpWordCount(0x40903C00));
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, midiapp::UmpWordCount(0xD0000006));
    VERIFY_IS_FALSE(midiapp::SplitUmpMessages(std::vector<uint32_t>{ 0x40903C00 }).has_value());

    // a MIDI 1.0 note and an RPN 0 (pitch bend range 2 semitones) to MIDI 2.0 and back
    std::vector<uint32_t> const midi1{ 0x20B06500, 0x20B06400, 0x20B00602, 0x20B02600, 0x20903C64 };
    auto events = *midiapp::SplitUmpMessages(midi1);

    midiapp::Midi2ProtocolUpgrade upgrade{};
    upgrade.Upgrade(events);

    VERIFY_ARE_EQUAL(size_t{ 2 }, events.size());
    VERIFY_ARE_EQUAL(0x40200000u, events[0].Words[0]);
    VERIFY_ARE_EQUAL(0x04000000u, events[0].Words[1]);
    VERIFY_ARE_EQUAL(0x40903C00u, events[1].Words[0]);
    VERIFY_ARE_EQUAL(0xC9240000u, events[1].Words[1]);

    size_t dropped{ 99 };
    auto const back = midiapp::DowngradeToMidi1(events, dropped);
    VERIFY_ARE_EQUAL(size_t{ 0 }, dropped);
    VERIFY_ARE_EQUAL(size_t{ 5 }, back.size());
    VERIFY_ARE_EQUAL(0x20B06500u, back[0].Words[0]);
    VERIFY_ARE_EQUAL(0x20B06400u, back[1].Words[0]);
    VERIFY_ARE_EQUAL(0x20B00602u, back[2].Words[0]);
    VERIFY_ARE_EQUAL(0x20B02600u, back[3].Words[0]);
    VERIFY_ARE_EQUAL(0x20903C64u, back[4].Words[0]);

    // per-note pitch bend has no MIDI 1.0 form; a chord name passes through
    std::vector<midiapp::TimedUmp> const other{
        { 0, { 0x40603C00, 0x80000000, 0, 0 }, 2 },
        { 0, { 0xD0000006, 0x03010000, 0, 0x80000000 }, 4 } };
    auto const kept = midiapp::DowngradeToMidi1(other, dropped);
    VERIFY_ARE_EQUAL(size_t{ 1 }, dropped);
    VERIFY_ARE_EQUAL(size_t{ 1 }, kept.size());
    VERIFY_ARE_EQUAL(0xD0000006u, kept[0].Words[0]);
}
void CalculatorMathTests::KeySignatures()
{
    using midiapp::ScaleKind;

    VERIFY_ARE_EQUAL(0, *midiapp::KeySignatureAccidentals({ 0, ScaleKind::Major }));
    VERIFY_ARE_EQUAL(0, *midiapp::KeySignatureAccidentals({ 9, ScaleKind::NaturalMinor }));
    VERIFY_ARE_EQUAL(1, *midiapp::KeySignatureAccidentals({ 7, ScaleKind::Major }));
    VERIFY_ARE_EQUAL(1, *midiapp::KeySignatureAccidentals({ 4, ScaleKind::NaturalMinor }));
    VERIFY_ARE_EQUAL(-1, *midiapp::KeySignatureAccidentals({ 5, ScaleKind::Major }));
    VERIFY_ARE_EQUAL(-2, *midiapp::KeySignatureAccidentals({ 10, ScaleKind::Major }));
    VERIFY_ARE_EQUAL(-5, *midiapp::KeySignatureAccidentals({ 1, ScaleKind::Major }));
    VERIFY_ARE_EQUAL(5, *midiapp::KeySignatureAccidentals({ 8, ScaleKind::NaturalMinor }));
    VERIFY_ARE_EQUAL(0, *midiapp::KeySignatureAccidentals({ 2, ScaleKind::Dorian }));
    VERIFY_IS_FALSE(midiapp::KeySignatureAccidentals({ 0, ScaleKind::Chromatic }).has_value());

    // M2-104-UM 7.5.7: sharps or flats, then the tonic's letter
    auto words = midiapp::SetKeySignatureMessage({ 7, ScaleKind::Major }, 0, uint8_t{ 0 });
    VERIFY_ARE_EQUAL(0xD0000005u, words[0]);
    VERIFY_ARE_EQUAL(0x17000000u, words[1]);

    words = midiapp::SetKeySignatureMessage({ 5, ScaleKind::Major }, 2, std::nullopt);
    VERIFY_ARE_EQUAL(0xD2100005u, words[0]);
    VERIFY_ARE_EQUAL(0xF6000000u, words[1]);

    // E minor is one sharp with E the tonic; the chromatic scale is unknown
    VERIFY_ARE_EQUAL(0x15000000u, midiapp::SetKeySignatureMessage({ 4, ScaleKind::NaturalMinor }, 0, uint8_t{ 0 })[1]);
    VERIFY_ARE_EQUAL(0x83000000u, midiapp::SetKeySignatureMessage({ 0, ScaleKind::Chromatic }, 0, uint8_t{ 0 })[1]);
}
void CalculatorMathTests::FretsAndTunings()
{
    auto const& guitar = midiapp::TuningInfo(midiapp::StringTuning::GuitarStandard);
    VERIFY_ARE_EQUAL(uint8_t{ 6 }, guitar.Count);
    VERIFY_ARE_EQUAL(uint8_t{ 40 }, *midiapp::FretNote(guitar, 5, 0));
    VERIFY_ARE_EQUAL(uint8_t{ 43 }, *midiapp::FretNote(guitar, 5, 3));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, *midiapp::FretNote(guitar, 0, 0));
    VERIFY_ARE_EQUAL(uint8_t{ 42 }, *midiapp::FretNote(guitar, 5, 0, 2));
    VERIFY_IS_FALSE(midiapp::FretNote(guitar, 6, 0).has_value());

    // a banjo's short fifth string starts at the fifth fret
    auto const& banjo = midiapp::TuningInfo(midiapp::StringTuning::Banjo);
    VERIFY_ARE_EQUAL(uint8_t{ 67 }, *midiapp::FretNote(banjo, 4, 0));
    VERIFY_IS_FALSE(midiapp::FretNote(banjo, 4, 3).has_value());
    VERIFY_ARE_EQUAL(uint8_t{ 69 }, *midiapp::FretNote(banjo, 4, 7));

    VERIFY_IS_FALSE(midiapp::TuningInfo(midiapp::StringTuning::Violin).Fretted);
    VERIFY_ARE_EQUAL(uint8_t{ 55 }, *midiapp::FretNote(midiapp::TuningInfo(midiapp::StringTuning::Violin), 3, 0));

    // the twelfth fret is halfway along the string
    VERIFY_IS_TRUE(std::abs(midiapp::FretDistance(648.0, 12) - 324.0) < 1e-9);
    VERIFY_IS_TRUE(std::abs(midiapp::FretDistance(648.0, 1) - 36.3699) < 1e-3);
}

void CalculatorMathTests::ChordShapesOnTheNeck()
{
    auto const& guitar = midiapp::TuningInfo(midiapp::StringTuning::GuitarStandard);

    auto const shapes = [&](wchar_t const* name)
        {
            auto const chord = midiapp::ParseChordName(name)->Chord;
            auto const pitchClasses = midiapp::ChordPitchClasses(chord);
            return midiapp::ChordVoicings(guitar, pitchClasses, chord.Bass.value_or(chord.Root));
        };

    auto const has = [](std::vector<midiapp::Voicing> const& list, std::array<int8_t, 6> frets)
        {
            return std::any_of(list.begin(), list.end(), [&](midiapp::Voicing const& v)
                {
                    return std::equal(frets.begin(), frets.end(), v.Frets.begin());
                });
        };

    // the open shapes every guitarist knows, top string first
    auto const e = shapes(L"E");
    VERIFY_IS_TRUE(has(e, { 0, 0, 1, 2, 2, 0 }));
    VERIFY_IS_TRUE(has(shapes(L"C"), { 0, 1, 0, 2, 3, -1 }));
    VERIFY_IS_TRUE(has(shapes(L"G"), { 3, 0, 0, 0, 2, 3 }));
    VERIFY_IS_TRUE(has(shapes(L"Am"), { 0, 1, 2, 2, 0, -1 }));
    VERIFY_IS_TRUE(has(shapes(L"D"), { 2, 3, 2, 0, -1, -1 }));

    // every shape plays the chord with its bass lowest
    for (auto const& voicing : shapes(L"C/E"))
    {
        auto const notes = midiapp::VoicingNotes(guitar, voicing);
        VERIFY_ARE_EQUAL(4, notes.front() % 12);
    }

    // the easiest comes first: E major is the open shape
    VERIFY_IS_TRUE((std::array<int8_t, 6>{ 0, 0, 1, 2, 2, 0 }) == (std::array<int8_t, 6>{ e[0].Frets[0], e[0].Frets[1], e[0].Frets[2], e[0].Frets[3], e[0].Frets[4], e[0].Frets[5] }));
}

void CalculatorMathTests::TabWrittenAndRead()
{
    auto const& guitar = midiapp::TuningInfo(midiapp::StringTuning::GuitarStandard);

    midiapp::Voicing c{};
    c.Count = 6;
    c.Frets = { 0, 1, 0, 2, 3, -1 };

    auto const tab = midiapp::VoicingTab(guitar, c);
    VERIFY_ARE_EQUAL(std::wstring{ L"e|---0--|\nB|---1--|\nG|---0--|\nD|---2--|\nA|---3--|\nE|---x--|\n" }, tab);

    // reading tab: a C chord, then a G on the top string with a two-digit fret below it
    auto const parsed = midiapp::ParseTab(
        L"e|---0---3---|\r\n"
        L"B|---1-------|\r\n"
        L"G|---0-------|\r\n"
        L"D|---2-------|\r\n"
        L"A|---3---10--|\r\n"
        L"E|-----------|\r\n",
        guitar);

    VERIFY_IS_TRUE(parsed.Succeeded());
    VERIFY_ARE_EQUAL(size_t{ 2 }, parsed.Columns.size());
    VERIFY_IS_TRUE((std::vector<uint8_t>{ 48, 52, 55, 60, 64 }) == parsed.Columns[0]);
    VERIFY_IS_TRUE((std::vector<uint8_t>{ 55, 67 }) == parsed.Columns[1]);

    // its own tab reads back as the same notes
    auto const again = midiapp::ParseTab(tab, guitar);
    VERIFY_IS_TRUE(again.Succeeded());
    VERIFY_IS_TRUE(midiapp::VoicingNotes(guitar, c) == again.Columns.front());

    // a XAML TextBox ends its lines with \r alone
    auto const fromTextBox = midiapp::ParseTab(L"e|-0-|\rB|-1-|\rG|-0-|\rD|-2-|\rA|-3-|\rE|---|", guitar);
    VERIFY_IS_TRUE(fromTextBox.Succeeded());
    VERIFY_IS_TRUE((std::vector<uint8_t>{ 48, 52, 55, 60, 64 }) == fromTextBox.Columns.front());

    VERIFY_ARE_EQUAL(size_t{ 2 }, midiapp::ParseTab(L"e|--0--|\nB|--1--|\n", guitar).WrongStringCount);
    VERIFY_IS_FALSE(midiapp::ParseTab(L"just words", guitar).Succeeded());
}
void CalculatorMathTests::MeasuresMidiClock()
{
    midicalc::MidiClockTempo clock{};

    // 24 clocks a quarter note at 120 BPM is one every 1/48 second
    std::optional<double> tempo{};

    for (int i = 0; i < 30; ++i)
    {
        tempo = clock.Clock(10.0 + i / 48.0);
    }

    VERIFY_IS_TRUE(tempo.has_value());
    VERIFY_IS_TRUE(std::abs(*tempo - 120.0) < 1e-6);
    VERIFY_ARE_EQUAL(size_t{ 25 }, clock.ClockCount());

    // a gap of over a second starts again
    VERIFY_IS_FALSE(clock.Clock(20.0).has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, clock.ClockCount());

    // too few clocks for a tempo yet
    clock.Reset();
    VERIFY_IS_FALSE(clock.Clock(1.0).has_value());
    VERIFY_IS_FALSE(clock.Clock(1.0 + 1.0 / 48.0).has_value());
}

void CalculatorMathTests::ReadsIncomingNotesAndClock()
{
    auto on = midicalc::ReadInputMessage(0x20903C64);
    VERIFY_IS_TRUE(on->Kind == midicalc::InputKind::NoteOn);
    VERIFY_ARE_EQUAL(uint8_t{ 60 }, on->Note);

    // MIDI 1.0: a Note On with velocity 0 is a Note Off
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x20903C00)->Kind == midicalc::InputKind::NoteOff);
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x20803C40)->Kind == midicalc::InputKind::NoteOff);

    // MIDI 2.0
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x40904500)->Kind == midicalc::InputKind::NoteOn);
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x40804500)->Kind == midicalc::InputKind::NoteOff);

    // system real time
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x10F80000)->Kind == midicalc::InputKind::Clock);
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x10FA0000)->Kind == midicalc::InputKind::Start);
    VERIFY_IS_TRUE(midicalc::ReadInputMessage(0x10FC0000)->Kind == midicalc::InputKind::Stop);

    VERIFY_IS_FALSE(midicalc::ReadInputMessage(0x20B00100).has_value());
    VERIFY_IS_FALSE(midicalc::ReadInputMessage(0xD0000006).has_value());
}