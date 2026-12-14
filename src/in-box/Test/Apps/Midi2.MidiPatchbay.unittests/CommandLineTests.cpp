// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "CommandLineTests.h"

#include "MidiAppCommandLine.h"

using namespace midiapp::commandline;

void CommandLineTests::ASwitchMatchesWithAnyPrefixInAnyCase()
{
    VERIFY_IS_TRUE(IsSwitchNamed(L"-endpoint", L"endpoint"));
    VERIFY_IS_TRUE(IsSwitchNamed(L"--endpoint", L"endpoint"));
    VERIFY_IS_TRUE(IsSwitchNamed(L"/endpoint", L"endpoint"));
    VERIFY_IS_TRUE(IsSwitchNamed(L"/ENDPOINT", L"endpoint"));
    VERIFY_IS_TRUE(IsSwitchNamed(L"-EndPoint", L"endpoint"));
    VERIFY_IS_TRUE(IsSwitchNamed(L"-?", L"?"));

    VERIFY_IS_FALSE(IsSwitchNamed(L"endpoint", L"endpoint"));
    VERIFY_IS_FALSE(IsSwitchNamed(L"--endpoints", L"endpoint"));
    VERIFY_IS_FALSE(IsSwitchNamed(L"---endpoint", L"endpoint"));
    VERIFY_IS_FALSE(IsSwitchNamed(L"--end", L"endpoint"));

    VERIFY_IS_TRUE(SwitchName(L"--group") == L"group");
    VERIFY_IS_TRUE(SwitchName(L"/group") == L"group");
    VERIFY_IS_TRUE(SwitchName(L"group").empty());
}

void CommandLineTests::ALoneDashOrSlashIsNotASwitch()
{
    VERIFY_IS_FALSE(IsSwitch(L"-"));
    VERIFY_IS_FALSE(IsSwitch(L"/"));
    VERIFY_IS_FALSE(IsSwitch(L""));
    VERIFY_IS_FALSE(IsSwitch(L"song.mid"));
    VERIFY_IS_FALSE(IsSwitchNamed(L"-", L""));

    // "--" on its own is a switch whose name is "-", not an empty name
    VERIFY_IS_TRUE(IsSwitch(L"--"));
    VERIFY_IS_TRUE(SwitchName(L"--") == L"-");
}

void CommandLineTests::WholeNumbersOutsideTheRangeOrWithJunkAreRefused()
{
    VERIFY_ARE_EQUAL(1u, ParseNumberInRange(L"1", 1, 16).value_or(0));
    VERIFY_ARE_EQUAL(16u, ParseNumberInRange(L"16", 1, 16).value_or(0));
    VERIFY_ARE_EQUAL(4294967295u, ParseNumberInRange(L"4294967295", 0, UINT32_MAX).value_or(0));

    VERIFY_IS_FALSE(ParseNumberInRange(L"0", 1, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"17", 1, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"4294967296", 0, UINT32_MAX).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"99999999999", 0, UINT32_MAX).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"", 0, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"-1", 0, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"+1", 0, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L" 1", 0, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"1x", 0, 16).has_value());
    VERIFY_IS_FALSE(ParseNumberInRange(L"0x1", 0, 16).has_value());
}

void CommandLineTests::DecimalsOutsideTheRangeOrWithJunkAreRefused()
{
    VERIFY_ARE_EQUAL(120.5, ParseDecimalInRange(L"120.5", 1.0, 1000.0).value_or(0.0));
    VERIFY_ARE_EQUAL(1.0, ParseDecimalInRange(L"1", 1.0, 1000.0).value_or(0.0));
    VERIFY_ARE_EQUAL(1000.0, ParseDecimalInRange(L"1000", 1.0, 1000.0).value_or(0.0));

    VERIFY_IS_FALSE(ParseDecimalInRange(L"0.99", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"1000.01", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"fast", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"120bpm", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"nan", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"inf", 1.0, 1000.0).has_value());
    VERIFY_IS_FALSE(ParseDecimalInRange(L"1e999", 1.0, 1000.0).has_value());
}
