// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The monitor rail reads a message back rather than reporting what was asked for, so these check
// decoding against words that were captured on the wire in phase 4, not against the arithmetic
// that built them.

#include "MonitorFormatTests.h"

#include "MonitorFormat.h"
#include "HighResolutionValueSettings.h"

#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;

namespace
{
    glass::FormattedMessage Describe(
        _In_ std::initializer_list<uint32_t> words,
        _In_opt_ midiapp::HighResolutionValueFormatter formatter = nullptr)
    {
        std::vector<uint32_t> buffer{ words };

        return glass::DescribeMessage(buffer.data(), static_cast<uint32_t>(buffer.size()), formatter);
    }

    std::wstring SevenBit(_In_ uint32_t raw, _In_ uint32_t maximum)
    {
        return midiapp::FormatHighResolutionValue(raw, maximum, midiapp::ValueDisplayScale::SevenBit);
    }

    std::wstring Percent(_In_ uint32_t raw, _In_ uint32_t maximum)
    {
        return midiapp::FormatHighResolutionValue(raw, maximum, midiapp::ValueDisplayScale::Percent) + L"%";
    }
}

// ---- the bytes ----

void MonitorFormatTests::OneWordIsFourBytes()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"20 B0 07 7F" }, Describe({ 0x20B0077F }).Words);
}

void MonitorFormatTests::TwoWordsAreTwoGroupsOfFour()
{
    // Two spaces between the words, so a 64 bit message reads as two groups rather than eight
    // loose bytes.
    VERIFY_ARE_EQUAL(
        std::wstring{ L"40 90 3C 00  FF FF 00 00" },
        Describe({ 0x40903C00, 0xFFFF0000 }).Words);
}

void MonitorFormatTests::NothingIsNotACrash()
{
    auto const empty = glass::DescribeMessage(nullptr, 0);

    VERIFY_IS_TRUE(empty.Words.empty());
    VERIFY_IS_TRUE(empty.Meaning.empty());
}

// ---- MIDI 1.0 in a UMP ----

void MonitorFormatTests::AMidi1ControlChangeReadsBack()
{
    // Captured in phase 4: a fader limited to 0-127 pushed to the top.
    VERIFY_ARE_EQUAL(std::wstring{ L"CC 7 = 127" }, Describe({ 0x20B0077F }).Meaning);
}

void MonitorFormatTests::AMidi1NoteOnReadsBack()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"Note on 36 = 127" }, Describe({ 0x2090247F }).Meaning);
    VERIFY_ARE_EQUAL(std::wstring{ L"Note off 36 = 0" }, Describe({ 0x20802400 }).Meaning);
}

void MonitorFormatTests::AMidi1ProgramChangeHasNoValue()
{
    // A program number is an identity, not a position, so there is nothing after it to show.
    VERIFY_ARE_EQUAL(std::wstring{ L"Program 5" }, Describe({ 0x20C00500 }).Meaning);
}

void MonitorFormatTests::AMidi1PitchBendIsSignedAroundCenter()
{
    // 0x20E00040 is the captured center: low seven bits 0, high seven bits 64, so 8192.
    VERIFY_ARE_EQUAL(std::wstring{ L"Pitch bend = 0" }, Describe({ 0x20E00040 }).Meaning);

    // All the way down is -8192.
    VERIFY_ARE_EQUAL(std::wstring{ L"Pitch bend = -8192" }, Describe({ 0x20E00000 }).Meaning);
}

// ---- MIDI 2.0 ----

void MonitorFormatTests::AMidi2ControlChangeReadsAsAFraction()
{
    // Captured in phase 4: a fader at exactly half.
    VERIFY_ARE_EQUAL(std::wstring{ L"CC 8 = 0.500" }, Describe({ 0x40B00800, 0x80000000 }).Meaning);
}

void MonitorFormatTests::AMidi2NoteOnKeepsItsSixteenBitVelocity()
{
    // A velocity is not a percentage. 65535 has to read as 65535, the way the capture showed it.
    VERIFY_ARE_EQUAL(std::wstring{ L"Note on 60 = 65535" }, Describe({ 0x40903C00, 0xFFFF0000 }).Meaning);
    VERIFY_ARE_EQUAL(std::wstring{ L"Note on 60 = 30000" }, Describe({ 0x40903C00, 0x75300000 }).Meaning);
}

void MonitorFormatTests::AMidi2ControlChangeAtFullScaleIsOne()
{
    // 1.000 rather than 0.999: a fader pushed all the way up has to read as the top, because
    // one short is the kind of thing nobody reports and everybody notices.
    VERIFY_ARE_EQUAL(std::wstring{ L"CC 7 = 1.000" }, Describe({ 0x40B00700, 0xFFFFFFFF }).Meaning);
}

void MonitorFormatTests::ARegisteredControllerNamesBothHalves()
{
    // Captured in phase 4 as 0x40200509: bank 5, index 9.
    VERIFY_ARE_EQUAL(
        std::wstring{ L"RPN 5:9 = 0.071" },
        Describe({ 0x40200509, 0x12345678 }).Meaning);
}

void MonitorFormatTests::APerNoteControllerNamesItsNote()
{
    VERIFY_ARE_EQUAL(
        std::wstring{ L"Per-note controller 74 on note 60 = 1.000" },
        Describe({ 0x40003C4A, 0xFFFFFFFF }).Meaning);

    VERIFY_ARE_EQUAL(
        std::wstring{ L"Assignable per-note controller 200 on note 60 = 0.500" },
        Describe({ 0x40103CC8, 0x80000000 }).Meaning);
}

void MonitorFormatTests::ANoteShowsItsAttribute()
{
    VERIFY_ARE_EQUAL(
        std::wstring{ L"Note on 60 = 65535, attribute 02 1234" },
        Describe({ 0x40903C02, 0xFFFF1234 }).Meaning);

    VERIFY_ARE_EQUAL(
        std::wstring{ L"Note off 60 = 0, attribute 03 ABCD" },
        Describe({ 0x40803C03, 0x0000ABCD }).Meaning);
}

void MonitorFormatTests::HighResolutionMessagesRespectBothDisplayScales()
{
    for (auto const first : { 0x40003C4Au, 0x40103CC8u, 0x40200509u, 0x40300509u,
        0x40603C00u, 0x40A03C00u, 0x40B00800u, 0x40D00000u, 0x40E00000u })
    {
        VERIFY_IS_TRUE(Describe({ first, 0 }, SevenBit).Meaning.ends_with(L" = 0.00"));
        VERIFY_IS_TRUE(Describe({ first, UINT32_MAX }, SevenBit).Meaning.ends_with(L" = 127.00"));
        VERIFY_IS_TRUE(Describe({ first, 0x80040000 }, SevenBit).Meaning.ends_with(L" = 63.51"));
        VERIFY_IS_TRUE(Describe({ first, 0 }, Percent).Meaning.ends_with(L" = 0.00%"));
        VERIFY_IS_TRUE(Describe({ first, UINT32_MAX }, Percent).Meaning.ends_with(L" = 100.00%"));
        VERIFY_IS_TRUE(Describe({ first, 0x80040000 }, Percent).Meaning.ends_with(L" = 50.01%"));
    }

    for (auto const first : { 0x40803C00u, 0x40903C00u })
    {
        VERIFY_IS_TRUE(Describe({ first, 0 }, SevenBit).Meaning.ends_with(L" = 0.00"));
        VERIFY_IS_TRUE(Describe({ first, 0xFFFF0000 }, SevenBit).Meaning.ends_with(L" = 127.00"));
        VERIFY_IS_TRUE(Describe({ first, 0x80000000 }, SevenBit).Meaning.ends_with(L" = 63.50"));
        VERIFY_IS_TRUE(Describe({ first, 0 }, Percent).Meaning.ends_with(L" = 0.00%"));
        VERIFY_IS_TRUE(Describe({ first, 0xFFFF0000 }, Percent).Meaning.ends_with(L" = 100.00%"));
        VERIFY_IS_TRUE(Describe({ first, 0x80000000 }, Percent).Meaning.ends_with(L" = 50.00%"));
    }
}

void MonitorFormatTests::DisplayScalesLeaveOtherFieldsUnchanged()
{
    for (auto const first : { 0x20803C00u, 0x20903C7Fu, 0x20A03C7Fu, 0x20B0077Fu,
        0x20C00500u, 0x20D07F00u, 0x20E00040u, 0x40C00000u, 0x40400509u, 0x40500509u,
        0x10FA0000u, 0x30060102u })
    {
        auto const original = Describe({ first, 0x05000000 });
        for (auto const formatter : { SevenBit, Percent })
        {
            auto const formatted = Describe({ first, 0x05000000 }, formatter);
            VERIFY_ARE_EQUAL(original.Meaning, formatted.Meaning);
            VERIFY_ARE_EQUAL(original.Words, formatted.Words);
            VERIFY_ARE_EQUAL(original.Channel, formatted.Channel);
        }
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"Note on 60 = 127.00, attribute 02 1234" },
        Describe({ 0x40903C02, 0xFFFF1234 }, SevenBit).Meaning);
    VERIFY_ARE_EQUAL(std::wstring{ L"Note on 60 = 100.00%, attribute 02 1234" },
        Describe({ 0x40903C02, 0xFFFF1234 }, Percent).Meaning);
}

void MonitorFormatTests::NormalizedReadoutsKeepTwoDecimalPlaces()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"0.00" }, midiapp::FormatValueFraction(0.0, midiapp::ValueDisplayScale::SevenBit));
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, midiapp::FormatValueFraction(0.5, midiapp::ValueDisplayScale::SevenBit));
    VERIFY_ARE_EQUAL(std::wstring{ L"127.00" }, midiapp::FormatValueFraction(1.0, midiapp::ValueDisplayScale::SevenBit));
    VERIFY_ARE_EQUAL(std::wstring{ L"0.00" }, midiapp::FormatValueFraction(0.0, midiapp::ValueDisplayScale::Percent));
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, midiapp::FormatValueFraction(0.5, midiapp::ValueDisplayScale::Percent));
    VERIFY_ARE_EQUAL(std::wstring{ L"100.00" }, midiapp::FormatValueFraction(1.0, midiapp::ValueDisplayScale::Percent));
}

void MonitorFormatTests::AnAppOverrideWinsUntilItFollowsTheDefault()
{
    using namespace midiapp;
    using namespace midiapp::valuedisplay;
    Settings settings{};
    settings.Default = { ValueState::Valid, ValueDisplayScale::Percent };
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, FormatValueFraction(0.5, settings.EffectiveScale()));
    settings.Override = { ValueState::Valid, ValueDisplayScale::SevenBit };
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, FormatValueFraction(0.5, settings.EffectiveScale()));
    settings.Default = { ValueState::Valid, ValueDisplayScale::SevenBit };
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, FormatValueFraction(0.5, settings.EffectiveScale()));
    settings.Default = { ValueState::Valid, ValueDisplayScale::Percent };
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, FormatValueFraction(0.5, settings.EffectiveScale()));
    settings.Override = {};
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, FormatValueFraction(0.5, settings.EffectiveScale()));
}

void MonitorFormatTests::InvalidChoicesFallBackWithoutHidingTheirState()
{
    using namespace midiapp;
    using namespace midiapp::valuedisplay;
    Settings settings{};
    settings.Default.State = ValueState::Invalid;
    settings.Override.State = ValueState::Invalid;
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, FormatValueFraction(0.5, settings.EffectiveScale()));
    settings.Default = { ValueState::Valid, ValueDisplayScale::Percent };
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, FormatValueFraction(0.5, settings.EffectiveScale()));
    VERIFY_IS_TRUE(settings.Override.State == ValueState::Invalid);
    settings.Default.State = ValueState::Invalid;
    settings.Override = { ValueState::Valid, ValueDisplayScale::Percent };
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, FormatValueFraction(0.5, settings.EffectiveScale()));
}

// ---- group and channel ----

void MonitorFormatTests::GroupAndChannelAreCountedFromOne()
{
    // A customer counts from one. Group nibble 0 and channel nibble 0 are group 1, channel 1.
    auto const first = Describe({ 0x20B0077F });

    VERIFY_ARE_EQUAL(1, first.Group);
    VERIFY_ARE_EQUAL(1, first.Channel);

    // 0x20990015 was captured as channel 10.
    auto const tenth = Describe({ 0x20990015 });

    VERIFY_ARE_EQUAL(1, tenth.Group);
    VERIFY_ARE_EQUAL(10, tenth.Channel);
}

// ---- anything else ----

void MonitorFormatTests::SystemExclusiveIsNamedNotDecoded()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"System exclusive" }, Describe({ 0x30060001, 0x02030405 }).Meaning);
}

void MonitorFormatTests::SomethingUnknownStillShowsItsBytes()
{
    // No decoder for a stream message, but the hex is still worth showing.
    auto const unknown = Describe({ 0xF0000000 });

    VERIFY_IS_TRUE(unknown.Meaning.empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"F0 00 00 00" }, unknown.Words);
}

// ---- the elapsed column ----

void MonitorFormatTests::ElapsedAlwaysHasThreeDecimals()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"+0.000" }, glass::FormatElapsed(0));
    VERIFY_ARE_EQUAL(std::wstring{ L"+0.012" }, glass::FormatElapsed(12));
    VERIFY_ARE_EQUAL(std::wstring{ L"+0.900" }, glass::FormatElapsed(900));
}

void MonitorFormatTests::ElapsedCountsPastASecond()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"+1.000" }, glass::FormatElapsed(1000));
    VERIFY_ARE_EQUAL(std::wstring{ L"+12.345" }, glass::FormatElapsed(12345));
}
