// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Everything a customer reads about a filter, a transform or a block. Kept apart from the pure
// files because the words come from the app's resources.

#include "ProcessingBlock.h"
#include "CapabilityInquiry.h"
#include "LogicSteps.h"

namespace midipatchbay
{
    // "C4", "F#-1" and so on, from the shipped SDK helper so this app names notes the same way
    // every other Windows MIDI Services tool does.
    winrt::hstring DescribeNote(_In_ uint8_t noteIndex) noexcept;

    // Localized names for the pickers.
    winrt::hstring DescribeMessageType(_In_ uint8_t messageType) noexcept;
    winrt::hstring DescribeChannelVoiceStatus(_In_ uint8_t status) noexcept;
    winrt::hstring DescribeSystemMessage(_In_ uint8_t status) noexcept;

    // One line for the inspector, for example "Channels 1, 2 - no clock - notes C2 to C6".
    winrt::hstring SummarizeFilter(_In_ MessageFilter const& filter) noexcept;

    // The older steps show and read their values the way the shared High-resolution values setting
    // says: 0-100 or 0-127, with its decimal places. Raw values read as 0-127 here, because these
    // steps hold fractions of full scale rather than a count. The scale each step saves stays in
    // its file so an older build still reads it, and none of this looks at it.
    ValueScale ShownScale() noexcept;

    // The decimal places that go with ShownScale(). Percent stops at two, which is as fine as
    // the steps store it, and a 0-127 value read as Raw is whole.
    int32_t ShownDecimals() noexcept;

    // "72.00" or "56.69%", for a summary line, the way ShownScale() and ShownDecimals() say.
    winrt::hstring DescribeScaledValue(_In_ int32_t hundredths) noexcept;

    std::wstring DescribeHighResolutionValue(_In_ uint32_t raw, _In_ uint32_t maximum);

    // "1, 2, 5 - 8" rather than a list of sixteen numbers. Offset turns an index into what a
    // person counts from.
    std::wstring DescribeRuns(_In_reads_(count) bool const* values, _In_ size_t count, _In_ int offset) noexcept;

    // "Note filter".
    winrt::hstring BlockKindName(_In_ BlockKind kind) noexcept;

    // The short label on a palette tile, "Note".
    winrt::hstring BlockKindShortName(_In_ BlockKind kind) noexcept;

    // A few characters that stand for the kind on the canvas and in the palette, "CC#".
    winrt::hstring BlockKindBadge(_In_ BlockKind kind) noexcept;

    // What the kind is for, for a tooltip.
    winrt::hstring BlockKindHint(_In_ BlockKind kind) noexcept;

    winrt::hstring BlockCategoryName(_In_ BlockCategory category) noexcept;

    // What the block does right now, in one short line, for example "Lets C3 to A4 through".
    winrt::hstring DescribeBlock(_In_ BlockKind kind, _In_ BlockSettings const& settings) noexcept;

    // "Exactly 60", "36, 38 or 42", "0 to 63" in the number style the mask filter shows.
    winrt::hstring DescribeMaskValue(_In_ uint32_t value, _In_ bool hex) noexcept;

    // "MIDI 1.0 wire speed", "2× MIDI 1.0 wire speed" or "Unlimited".
    winrt::hstring DescribeSendSpeed(_In_ uint32_t speed) noexcept;

    // At most this many places, without trailing zeros: "2", "2.5".
    winrt::hstring DescribeNumber(_In_ double value, _In_ int places) noexcept;

    // "120" or "97.5": two places at most, without trailing zeros.
    winrt::hstring DescribeTempo(_In_ double beatsPerMinute) noexcept;

    // "30 fps" for a summary, or "30 frames per second" for a picker.
    winrt::hstring DescribeFrameRate(_In_ midiapp::MidiTimeCodeFrameRate rate, _In_ bool forPicker) noexcept;

    // The same names MIDI Glass uses.
    winrt::hstring DescribeLfoWave(_In_ midiapp::LfoWave wave) noexcept;

    // "1 bar" or "1/4" for the lengths the picker offers, and "2.5 beats" for anything else.
    winrt::hstring DescribeLfoLength(_In_ double beatsPerCycle) noexcept;

    // "Pitch bend", for a picker.
    winrt::hstring DescribeValueMessageKind(_In_ midiapp::ValueMessageKind kind) noexcept;

    // "RPN 0/0". A bank or index of -1 is "any".
    winrt::hstring DescribeParameter(_In_ ParameterKind kind, _In_ int32_t bank, _In_ int32_t index) noexcept;

    // "CC 64 at 64 or more", for a gate's summary.
    winrt::hstring DescribeGateTrigger(_In_ GateTrigger const& trigger) noexcept;

    // "Profiles, Property Exchange", from the CiCategory bits.
    winrt::hstring DescribeCiCategories(_In_ uint8_t categories) noexcept;

    // "Discovery", "Get property", for what a MIDI-CI step has been answering.
    winrt::hstring DescribeCiMessage(_In_ uint8_t messageType) noexcept;

    // One problem with a MIDI-CI file, in a sentence.
    winrt::hstring DescribeCiFileProblem(_In_ CiFileProblem const& problem) noexcept;

    // "Velocity", for a picker.
    winrt::hstring DescribeMessagePart(_In_ MessagePart part) noexcept;

    // "Velocity", or "Bits 15 to 8 of word 1" for bits, counting words from 1 the way the screen does.
    winrt::hstring DescribePartPlace(_In_ PartPlace const& place) noexcept;

    // "Is", "At least", for a picker.
    winrt::hstring DescribeLogicTest(_In_ LogicTest test) noexcept;

    // "Number", "Channel", for the picker that says what a tag or a memory holds.
    winrt::hstring DescribeLogicUnit(_In_ LogicUnit unit) noexcept;

    // "Set it to", "Toggle it", for a picker.
    winrt::hstring DescribeMemoryAction(_In_ MemoryAction action) noexcept;

    // A number in its unit: "C4", "64" or "50.39%", and for a channel or a group "Channel 2" on its
    // own or "2" after a word that already says what it is.
    winrt::hstring DescribeUnitNumber(_In_ uint32_t number, _In_ LogicUnit unit, _In_ bool standalone) noexcept;

    // Where a value comes from: "Velocity", the tag "Played on", the memory "Scene", "Channel 2".
    winrt::hstring DescribeLogicSource(_In_ LogicSource const& source) noexcept;

    // "100 or more", "C3 to B4", "Empty". Standalone reads on its own, as a way's label.
    winrt::hstring DescribeCondition(
        _In_ LogicCondition const& condition,
        _In_ LogicUnit unit,
        _In_ bool standalone) noexcept;

    // The label on one way out of a Branch or a Switch: "Yes", "Channel 2", "Anything else".
    winrt::hstring DescribeWay(_In_ BlockKind kind, _In_ BlockSettings const& settings, _In_ int32_t way) noexcept;

    // A tag or memory as it is now, for the inspector: "Empty", "Channel 2", "64".
    winrt::hstring DescribeLogicValue(_In_ LogicValue const& value, _In_ LogicUnit unit) noexcept;

    // ---- game controllers, in ControllerText.cpp ----

    // "A", "D-pad up", "Left stick up", for a picker and a summary.
    winrt::hstring DescribeControllerControl(_In_ ControllerControl control) noexcept;

    // "Controller 1". Player counts from 0, as the file does.
    winrt::hstring DescribeControllerPlayer(_In_ uint8_t player) noexcept;

    // The name the device gives itself, or its vendor and product when it has none.
    winrt::hstring DescribeControllerDevice(_In_ HidDeviceId const& device) noexcept;

    // "Button 3", "X axis", "X axis, low end", "Hat up".
    winrt::hstring DescribeHidControl(_In_ HidControl control) noexcept;

    // "Note", "Control change", for a picker.
    winrt::hstring DescribeControllerMessageKind(_In_ ControllerMessageKind kind) noexcept;

    // "note C3", "CC 64", "next program", for a summary.
    winrt::hstring DescribeControllerMessage(_In_ ControllerMessage const& message) noexcept;

    // One line for a controller button or a controller stick or trigger step.
    winrt::hstring DescribeControllerStep(_In_ BlockKind kind, _In_ BlockSettings const& settings) noexcept;

    // ---- the message converter, in ConverterText.cpp ----

    // "Note", "Control change", for a picker.
    winrt::hstring DescribeConverterInput(_In_ ConverterInput input) noexcept;

    // "Note D#0 on channel 3 becomes CC 27 on channel 4".
    winrt::hstring DescribeConverterRow(_In_ ConverterRow const& row) noexcept;

    // The one row a converter has, or how many. Empty when it has none.
    winrt::hstring DescribeConverterStep(_In_ MessageConverterSettings const& settings) noexcept;

    // ---- the response curve step, in ResponseCurveText.cpp ----

    // "Velocity, 5 points. Soft playing is made louder." Empty when the step changes nothing.
    winrt::hstring DescribeResponseCurveStep(_In_ ResponseCurveSettings const& settings) noexcept;

    // "Velocity", "Controller" or "Pressure".
    winrt::hstring DescribeCurveReshape(_In_ CurveReshape reshape) noexcept;

    // The curve's own name, or "Curve 2" when it has none. The place counts from 0.
    winrt::hstring DescribeCurveName(_In_ ResponseCurveEntry const& entry, _In_ size_t index) noexcept;

    // How the curve editor shows a number: the shared High-resolution values setting. Raw reads as
    // 0-127, because the graph and its boxes hold fractions of full scale and have no count.
    bool CurveShowsPercent() noexcept;

    // The decimal places the setting asks for, which a curve can honor up to four.
    int32_t CurveDecimals() noexcept;

    // What a number box holds for a fraction of full scale, and back: 0-100 or 0-127.
    double CurveBoxFromFraction(_In_ double fraction) noexcept;
    double CurveFractionFromBox(_In_ double value) noexcept;

    // "50.39%" or "64.00".
    winrt::hstring DescribeCurveValue(_In_ double fraction) noexcept;

    // The label at one of the five places on an axis, 0 to 4.
    winrt::hstring DescribeCurveAxisLabel(_In_ size_t place) noexcept;

    // "In 50.39% · Out 72.44%".
    winrt::hstring DescribeCurvePair(_In_ double input, _In_ double output) noexcept;

    // "Point 3 of 5, in 50.39%, out 72.44%", for a screen reader.
    winrt::hstring DescribeCurvePoint(_In_ size_t index, _In_ size_t count, _In_ double input, _In_ double output) noexcept;

    // What a message that came in reads as, whole numbers for a MIDI 1.0 message.
    winrt::hstring DescribeCurveLive(_In_ uint32_t raw, _In_ uint32_t maximum, _In_ double outputFraction) noexcept;

    // "0-100% (2 decimal places)", for the line that says which setting the editor follows.
    winrt::hstring DescribeCurveValuesSetting() noexcept;

    // A sentence worked out from the curve, such as what a note played at 31.50% leaves at.
    winrt::hstring DescribeCurveSentence(_In_ CurveReshape reshape, _In_ ResponseCurveEntry const& entry) noexcept;

    // Which notes or controllers a curve covers, such as "The black keys" or "Notes C3 to C4".
    winrt::hstring DescribeCurveScope(_In_ CurveReshape reshape, _In_ CurveScope const& scope) noexcept;

    // The name of a starting shape and the few words under it.
    winrt::hstring DescribeCurvePreset(_In_ midiapp::CurvePreset preset) noexcept;
    winrt::hstring DescribeCurvePresetNote(_In_ midiapp::CurvePreset preset) noexcept;
}
