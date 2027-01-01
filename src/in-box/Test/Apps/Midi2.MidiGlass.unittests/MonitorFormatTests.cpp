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
    std::wstring MonitorText(_In_ std::wstring_view key)
    {
        static constexpr std::pair<std::wstring_view, std::wstring_view> formats[]
        {
            { L"MonitorNoteOffFormat", L"Note off {0} = {1}{2}" },
            { L"MonitorNoteOnFormat", L"Note on {0} = {1}{2}" },
            { L"MonitorNotePressureFormat", L"Note pressure {0} = {1}" },
            { L"MonitorControlChangeFormat", L"CC {0} = {1}" },
            { L"MonitorAttributeFormat", L", attribute {0}" },
            { L"MonitorProgramFormat", L"Program {0}" },
            { L"MonitorPressureFormat", L"Pressure = {0}" },
            { L"MonitorPitchBendFormat", L"Pitch bend = {0}" },
            { L"MonitorPerNoteBendFormat", L"Per-note bend {0} = {1}" },
            { L"MonitorPerNoteControllerFormat", L"Per-note controller {0} on note {1} = {2}" },
            { L"MonitorAssignablePerNoteControllerFormat", L"Assignable per-note controller {0} on note {1} = {2}" },
            { L"MonitorRpnFormat", L"RPN {0}:{1} = {2}" },
            { L"MonitorNrpnFormat", L"NRPN {0}:{1} = {2}" },
            { L"MonitorSystemExclusive", L"System exclusive" },
        };

        for (auto const& [name, format] : formats)
        {
            if (key == name)
            {
                return std::wstring{ format };
            }
        }

        return std::wstring{ key };
    }

    glass::FormattedMessage Describe(
        _In_ std::initializer_list<uint32_t> words,
        _In_opt_ midiapp::HighResolutionValueFormatter formatter = nullptr)
    {
        std::vector<uint32_t> buffer{ words };

        return glass::DescribeMessage(buffer.data(), static_cast<uint32_t>(buffer.size()), MonitorText, formatter);
    }

    std::wstring SevenBit(_In_ uint32_t raw, _In_ uint32_t maximum)
    {
        return midiapp::FormatHighResolutionValue(raw, maximum, midiapp::ValueDisplayScale::SevenBit,
            midiapp::DefaultDecimalPlaces, L"en-US");
    }

    std::wstring Percent(_In_ uint32_t raw, _In_ uint32_t maximum)
    {
        auto const text = midiapp::FormatHighResolutionValue(raw, maximum, midiapp::ValueDisplayScale::Percent,
            midiapp::DefaultDecimalPlaces, L"en-US");
        return midiapp::ShowsPercentSign(midiapp::ValueDisplayScale::Percent, maximum) ? text + L"%" : text;
    }

    // en-US, so the answer doesn't depend on the PC the test runs on.
    std::wstring Fraction(_In_ double fraction, _In_ midiapp::ValueDisplayScale scale, _In_ int32_t decimals = 2)
    {
        return midiapp::FormatValueFraction(fraction, scale, decimals, L"en-US");
    }

    std::wstring Value(_In_ uint32_t raw, _In_ uint32_t maximum, _In_ midiapp::ValueDisplayScale scale,
        _In_ int32_t decimals = 2, _In_opt_z_ wchar_t const* locale = L"en-US")
    {
        return midiapp::FormatHighResolutionValue(raw, maximum, scale, decimals, locale);
    }

    constexpr auto Scale7 = midiapp::ValueDisplayScale::SevenBit;
    constexpr auto ScalePct = midiapp::ValueDisplayScale::Percent;
    constexpr auto ScaleRaw = midiapp::ValueDisplayScale::Raw;

    // A key of its own under the tool keys, so no real setting is read or changed.
    constexpr wchar_t TestToolKey[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midi-value-display-tests)";

    struct TestKeyCleanup
    {
        ~TestKeyCleanup() { ::RegDeleteTreeW(HKEY_CURRENT_USER, TestToolKey); }
    };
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
    auto const empty = glass::DescribeMessage(nullptr, 0, MonitorText);

    VERIFY_IS_TRUE(empty.Words.empty());
    VERIFY_IS_TRUE(empty.Meaning.empty());
}

void MonitorFormatTests::TranslatedNoteCanReorderItsFields()
{
    uint32_t const words[]{ 0x40903C02, 0xFFFF1234 };
    auto const message = glass::DescribeMessage(words, 2,
        [](std::wstring_view key)
        {
            if (key == L"MonitorNoteOnFormat") { return std::wstring{ L"{1} to {0}{2}" }; }
            if (key == L"MonitorAttributeFormat") { return std::wstring{ L" [{0}]" }; }
            return std::wstring{ key };
        });

    VERIFY_ARE_EQUAL(std::wstring{ L"65535 to 60 [02 1234]" }, message.Meaning);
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
    VERIFY_ARE_EQUAL(std::wstring{ L"0.00" }, Fraction(0.0, Scale7));
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Fraction(0.5, Scale7));
    VERIFY_ARE_EQUAL(std::wstring{ L"127.00" }, Fraction(1.0, Scale7));
    VERIFY_ARE_EQUAL(std::wstring{ L"0.00" }, Fraction(0.0, ScalePct));
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, Fraction(0.5, ScalePct));
    VERIFY_ARE_EQUAL(std::wstring{ L"100.00" }, Fraction(1.0, ScalePct));
}

void MonitorFormatTests::AnAppOverrideWinsUntilItFollowsTheDefault()
{
    using namespace midiapp;
    using namespace midiapp::valuedisplay;
    Settings settings{};
    settings.Default = { ValueState::Valid, ValueDisplayScale::SevenBit };
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Fraction(0.5, settings.EffectiveScale()));
    settings.Override = { ValueState::Valid, ValueDisplayScale::Percent };
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, Fraction(0.5, settings.EffectiveScale()));
    settings.Default = { ValueState::Valid, ValueDisplayScale::Percent };
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, Fraction(0.5, settings.EffectiveScale()));
    settings.Default = { ValueState::Valid, ValueDisplayScale::SevenBit };
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, Fraction(0.5, settings.EffectiveScale()));
    settings.Override = {};
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Fraction(0.5, settings.EffectiveScale()));
}

void MonitorFormatTests::InvalidChoicesFallBackWithoutHidingTheirState()
{
    using namespace midiapp;
    using namespace midiapp::valuedisplay;
    Settings settings{};
    settings.Default.State = ValueState::Invalid;
    settings.Override.State = ValueState::Invalid;
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, Fraction(0.5, settings.EffectiveScale()));
    settings.Default = { ValueState::Valid, ValueDisplayScale::SevenBit };
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Fraction(0.5, settings.EffectiveScale()));
    VERIFY_IS_TRUE(settings.Override.State == ValueState::Invalid);
    settings.Default.State = ValueState::Invalid;
    settings.Override = { ValueState::Valid, ValueDisplayScale::SevenBit };
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Fraction(0.5, settings.EffectiveScale()));
}

void MonitorFormatTests::TheDefaultIsZeroToOneHundredWithTwoDecimalPlaces()
{
    using namespace midiapp::valuedisplay;
    Settings const settings{};
    VERIFY_IS_TRUE(settings.EffectiveScale() == ScalePct);
    VERIFY_ARE_EQUAL(2, settings.EffectivePlaces());
    VERIFY_IS_TRUE(settings.EffectiveFormat() == (DisplayFormat{ ScalePct, 2 }));
}

void MonitorFormatTests::DecimalPlacesFollowTheDefaultUntilAnAppChoosesItsOwn()
{
    using namespace midiapp::valuedisplay;
    Settings settings{};
    settings.DefaultDecimals = { ValueState::Valid, 3 };
    VERIFY_ARE_EQUAL(3, settings.EffectivePlaces());
    settings.OverrideDecimals = { ValueState::Valid, 0 };
    VERIFY_ARE_EQUAL(0, settings.EffectivePlaces());
    settings.OverrideDecimals = {};
    VERIFY_ARE_EQUAL(3, settings.EffectivePlaces());

    // An invalid choice is ignored, and stays marked so the settings panel can say so.
    settings.OverrideDecimals.State = ValueState::Invalid;
    settings.DefaultDecimals.State = ValueState::Invalid;
    VERIFY_ARE_EQUAL(2, settings.EffectivePlaces());
    VERIFY_IS_TRUE(settings.OverrideDecimals.State == ValueState::Invalid);

    // The range and the decimal places are separate choices.
    settings.Override = { ValueState::Valid, ScaleRaw };
    settings.OverrideDecimals = { ValueState::Valid, 4 };
    VERIFY_IS_TRUE(settings.EffectiveFormat() == (DisplayFormat{ ScaleRaw, 4 }));
}

void MonitorFormatTests::RawValuesAreWholeNumbersGroupedByRegion()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"41,287" }, Value(41287, 0xFFFF, ScaleRaw));
    VERIFY_ARE_EQUAL(std::wstring{ L"65,535" }, Value(0xFFFF, 0xFFFF, ScaleRaw));
    VERIFY_ARE_EQUAL(std::wstring{ L"2,147,745,792" }, Value(0x80040000u, UINT32_MAX, ScaleRaw));
    VERIFY_ARE_EQUAL(std::wstring{ L"4,294,967,295" }, Value(UINT32_MAX, UINT32_MAX, ScaleRaw));
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, Value(0, UINT32_MAX, ScaleRaw));

    // Decimal places never apply to a count.
    VERIFY_ARE_EQUAL(std::wstring{ L"41,287" }, Value(41287, 0xFFFF, ScaleRaw, 4));

    // The person's own separators, here German ones.
    VERIFY_ARE_EQUAL(std::wstring{ L"2.147.745.792" }, Value(0x80040000u, UINT32_MAX, ScaleRaw, 2, L"de-DE"));
}

void MonitorFormatTests::DecimalPlacesAreHonoredForBothRanges()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"63" }, Value(41287, 0xFFFF, ScalePct, 0));
    VERIFY_ARE_EQUAL(std::wstring{ L"80" }, Value(41287, 0xFFFF, Scale7, 0));
    VERIFY_ARE_EQUAL(std::wstring{ L"63.00" }, Value(41287, 0xFFFF, ScalePct, 2));
    VERIFY_ARE_EQUAL(std::wstring{ L"80.01" }, Value(41287, 0xFFFF, Scale7, 2));
    VERIFY_ARE_EQUAL(std::wstring{ L"62.9999" }, Value(41287, 0xFFFF, ScalePct, 4));
    VERIFY_ARE_EQUAL(std::wstring{ L"80.0099" }, Value(41287, 0xFFFF, Scale7, 4));

    // The smallest 16-bit step above zero only shows up with enough places.
    VERIFY_ARE_EQUAL(std::wstring{ L"0.00" }, Value(1, 0xFFFF, ScalePct, 2));
    VERIFY_ARE_EQUAL(std::wstring{ L"0.0015" }, Value(1, 0xFFFF, ScalePct, 4));
    VERIFY_ARE_EQUAL(std::wstring{ L"0.0019" }, Value(1, 0xFFFF, Scale7, 4));

    // A pitch bend with 14 bits is a high-resolution value too.
    VERIFY_ARE_EQUAL(std::wstring{ L"50.00" }, Value(8192, 16383, ScalePct));
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Value(8192, 16383, Scale7));

    // Full scale, and a request for more places than are offered.
    VERIFY_ARE_EQUAL(std::wstring{ L"100.00" }, Value(UINT32_MAX, UINT32_MAX, ScalePct));
    VERIFY_ARE_EQUAL(std::wstring{ L"127.0000" }, Value(UINT32_MAX, UINT32_MAX, Scale7, 9));

    // The decimal separator is the person's own.
    VERIFY_ARE_EQUAL(std::wstring{ L"63,00" }, Value(41287, 0xFFFF, ScalePct, 2, L"de-DE"));
}

void MonitorFormatTests::SevenBitValuesAreAlwaysWholeNumbers()
{
    for (auto const scale : { Scale7, ScalePct, ScaleRaw })
    {
        for (auto const places : { 0, 2, 4 })
        {
            VERIFY_ARE_EQUAL(std::wstring{ L"64" }, Value(64, 127, scale, places));
            VERIFY_ARE_EQUAL(std::wstring{ L"127" }, Value(127, 127, scale, places));
            VERIFY_ARE_EQUAL(std::wstring{ L"0" }, Value(0, 127, scale, places));
        }

        VERIFY_IS_FALSE(midiapp::ShowsPercentSign(scale, 127));
    }

    VERIFY_IS_TRUE(midiapp::ShowsPercentSign(ScalePct, 0xFFFF));
    VERIFY_IS_FALSE(midiapp::ShowsPercentSign(Scale7, 0xFFFF));
    VERIFY_IS_FALSE(midiapp::ShowsPercentSign(ScaleRaw, 0xFFFF));
}

void MonitorFormatTests::AFractionHasNoCountSoRawReadsAs0To127()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"63.50" }, Fraction(0.5, ScaleRaw));
    VERIFY_ARE_EQUAL(std::wstring{ L"63.5" }, Fraction(0.5, ScaleRaw, 1));
}

void MonitorFormatTests::DecimalPlaceChoicesReadLikeTheNumbersTheyMake()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, midiapp::FormatDecimalPlacesExample(0, L"en-US"));
    VERIFY_ARE_EQUAL(std::wstring{ L"1.0" }, midiapp::FormatDecimalPlacesExample(1, L"en-US"));
    VERIFY_ARE_EQUAL(std::wstring{ L"1.00" }, midiapp::FormatDecimalPlacesExample(2, L"en-US"));
    VERIFY_ARE_EQUAL(std::wstring{ L"1.0000" }, midiapp::FormatDecimalPlacesExample(4, L"en-US"));
    VERIFY_ARE_EQUAL(std::wstring{ L"1,00" }, midiapp::FormatDecimalPlacesExample(2, L"de-DE"));
}

void MonitorFormatTests::AnAppChoiceIsSavedAndReadBackFromItsOwnKey()
{
    using namespace midiapp::valuedisplay;
    TestKeyCleanup const cleanup{};

    VERIFY_SUCCEEDED(Initialize(TestToolKey));
    VERIFY_SUCCEEDED(SetOverride(ScaleRaw));
    VERIFY_SUCCEEDED(SetOverrideDecimalPlaces(4));

    VERIFY_SUCCEEDED(Initialize(TestToolKey));
    auto const saved = Current();
    VERIFY_IS_TRUE(saved.Override.State == ValueState::Valid);
    VERIFY_IS_TRUE(saved.Override.Scale == ScaleRaw);
    VERIFY_IS_TRUE(saved.OverrideDecimals.State == ValueState::Valid);
    VERIFY_ARE_EQUAL(4, saved.OverrideDecimals.Places);
    VERIFY_IS_TRUE(Format() == (DisplayFormat{ ScaleRaw, 4 }));

    // Following the default again removes the choice.
    VERIFY_SUCCEEDED(SetOverride(std::nullopt));
    VERIFY_SUCCEEDED(SetOverrideDecimalPlaces(std::nullopt));
    VERIFY_SUCCEEDED(Initialize(TestToolKey));
    VERIFY_IS_TRUE(Current().Override.State == ValueState::Missing);
    VERIFY_IS_TRUE(Current().OverrideDecimals.State == ValueState::Missing);

    // Only the choices that exist can be saved.
    VERIFY_ARE_EQUAL(E_INVALIDARG, SetOverrideDecimalPlaces(midiapp::MaximumDecimalPlaces + 1));
    VERIFY_ARE_EQUAL(E_INVALIDARG, SetOverrideDecimalPlaces(-1));
    VERIFY_ARE_EQUAL(E_INVALIDARG, SetOverride(static_cast<midiapp::ValueDisplayScale>(3)));
    VERIFY_IS_TRUE(Current().OverrideDecimals.State == ValueState::Missing);
}

void MonitorFormatTests::ASavedValueThatMeansNothingIsMarkedInvalid()
{
    using namespace midiapp::valuedisplay;
    TestKeyCleanup const cleanup{};

    DWORD const outOfRange{ 9 };
    VERIFY_ARE_EQUAL(static_cast<LSTATUS>(ERROR_SUCCESS), ::RegSetKeyValueW(HKEY_CURRENT_USER, TestToolKey,
        OverrideValueName, REG_DWORD, &outOfRange, sizeof(outOfRange)));
    VERIFY_ARE_EQUAL(static_cast<LSTATUS>(ERROR_SUCCESS), ::RegSetKeyValueW(HKEY_CURRENT_USER, TestToolKey,
        OverrideDecimalsValueName, REG_SZ, L"two", sizeof(L"two")));

    Initialize(TestToolKey);
    auto const read = Current();
    VERIFY_IS_TRUE(read.Override.State == ValueState::Invalid);
    VERIFY_IS_TRUE(read.OverrideDecimals.State == ValueState::Invalid);

    // Anything left over from before Raw existed still means what it did.
    DWORD const percent{ 1 };
    VERIFY_ARE_EQUAL(static_cast<LSTATUS>(ERROR_SUCCESS), ::RegSetKeyValueW(HKEY_CURRENT_USER, TestToolKey,
        OverrideValueName, REG_DWORD, &percent, sizeof(percent)));
    Initialize(TestToolKey);
    VERIFY_IS_TRUE(Current().Override.State == ValueState::Valid);
    VERIFY_IS_TRUE(Current().Override.Scale == ScalePct);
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
