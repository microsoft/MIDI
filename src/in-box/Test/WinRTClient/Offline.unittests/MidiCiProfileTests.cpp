// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "MidiCiProfileTests.h"

#include "MidiCiProfiles.h"

namespace native = ::WindowsMidiServicesCapabilityInquiry;

namespace
{
    native::ProfileCandidate Candidate(
        uint8_t const b0, uint8_t const b1, uint8_t const b2, uint8_t const b3, uint8_t const b4,
        bool const enabled)
    {
        native::ProfileCandidate candidate{};
        candidate.Id[0] = b0;
        candidate.Id[1] = b1;
        candidate.Id[2] = b2;
        candidate.Id[3] = b3;
        candidate.Id[4] = b4;
        candidate.Enabled = enabled;
        return candidate;
    }
}

void MidiCiProfileTests::TestMidiCiProfileLevelIsIgnoredOnlyForStandardProfiles()
{
    uint8_t const level1[5]{ 0x7E, 0x21, 0x00, 0x01, 0x01 };
    uint8_t const level7F[5]{ 0x7E, 0x21, 0x00, 0x01, 0x7F };
    uint8_t const version2[5]{ 0x7E, 0x21, 0x00, 0x02, 0x01 };

    VERIFY_IS_TRUE(native::IsSameProfileIgnoringLevel(level1, level7F));
    VERIFY_IS_FALSE(native::IsSameProfileIgnoringLevel(level1, version2), L"the version is byte 4 and is compared");
    VERIFY_IS_FALSE(native::IsSameProfileIgnoringLevel(level1, nullptr));

    uint8_t const manufacturerA[5]{ 0x41, 0x00, 0x00, 0x12, 0x34 };
    uint8_t const manufacturerB[5]{ 0x41, 0x00, 0x00, 0x12, 0x35 };

    VERIFY_IS_FALSE(native::IsSameProfileIgnoringLevel(manufacturerA, manufacturerB));
    VERIFY_IS_TRUE(native::IsSameProfileIgnoringLevel(manufacturerA, manufacturerA));
}

void MidiCiProfileTests::TestMidiCiProfileOnAtHighestLevelPicksTheHighest()
{
    native::ProfileCandidate const candidates[]
    {
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x01, false),
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x03, false),
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x02, true),
        Candidate(0x7E, 0x22, 0x00, 0x01, 0x05, false),
    };

    uint8_t const request[5]{ 0x7E, 0x21, 0x00, 0x01, 0x7F };

    VERIFY_ARE_EQUAL(native::SelectProfileForChange(request, true, candidates, 4), 1);

    // 0x7F means nothing special in Off, so the enabled level is turned off.
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(request, false, candidates, 4), 2);

    // The section 2 case: one registration at level 1, asked for at 0x7F.
    native::ProfileCandidate const single[]{ Candidate(0x7E, 0x21, 0x00, 0x01, 0x01, false) };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(request, true, single, 1), 0);
}

void MidiCiProfileTests::TestMidiCiProfileOnPrefersAnExactLevel()
{
    native::ProfileCandidate const candidates[]
    {
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x01, true),
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x03, false),
    };

    uint8_t const exact[5]{ 0x7E, 0x21, 0x00, 0x01, 0x03 };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(exact, true, candidates, 2), 1);

    // Level 2 isn't registered, so the level already enabled is used.
    uint8_t const missing[5]{ 0x7E, 0x21, 0x00, 0x01, 0x02 };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(missing, true, candidates, 2), 0);

    // With nothing enabled, the highest.
    native::ProfileCandidate const noneEnabled[]
    {
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x01, false),
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x03, false),
    };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(missing, true, noneEnabled, 2), 1);

    // Another version doesn't match at all.
    uint8_t const otherVersion[5]{ 0x7E, 0x21, 0x00, 0x02, 0x01 };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(otherVersion, true, candidates, 2), -1);
}

void MidiCiProfileTests::TestMidiCiProfileOffPrefersTheEnabledLevel()
{
    native::ProfileCandidate const candidates[]
    {
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x01, false),
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x02, true),
    };

    uint8_t const request[5]{ 0x7E, 0x21, 0x00, 0x01, 0x01 };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(request, false, candidates, 2), 1);

    native::ProfileCandidate const noneEnabled[]
    {
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x01, false),
        Candidate(0x7E, 0x21, 0x00, 0x01, 0x02, false),
    };
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(request, false, noneEnabled, 2), 0);
}

void MidiCiProfileTests::TestMidiCiManufacturerProfileNeedsAllFiveBytes()
{
    native::ProfileCandidate const candidates[]
    {
        Candidate(0x41, 0x00, 0x00, 0x12, 0x34, false),
    };

    uint8_t const exact[5]{ 0x41, 0x00, 0x00, 0x12, 0x34 };
    uint8_t const other[5]{ 0x41, 0x00, 0x00, 0x12, 0x7F };

    VERIFY_ARE_EQUAL(native::SelectProfileForChange(exact, true, candidates, 1), 0);
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(other, true, candidates, 1), -1, L"0x7F is the manufacturer's byte");
    VERIFY_ARE_EQUAL(native::SelectProfileForChange(exact, true, nullptr, 0), -1);
}

void MidiCiProfileTests::TestMidiCiProfileWidths()
{
    VERIFY_IS_TRUE(native::ProfileWidthIsSupported(0, 1, 0), L"zero asks for the registered width");
    VERIFY_IS_TRUE(native::ProfileWidthIsSupported(1, 1, 0));
    VERIFY_IS_FALSE(native::ProfileWidthIsSupported(4, 1, 0), L"a fixed width profile");
    VERIFY_IS_TRUE(native::ProfileWidthIsSupported(4, 1, 8));
    VERIFY_IS_FALSE(native::ProfileWidthIsSupported(9, 1, 8));
}

void MidiCiProfileTests::TestMidiCiProfileChannelCountDetails()
{
    uint8_t data[4]{};
    native::WriteChannelCountDetails(200, 300, data);

    VERIFY_ARE_EQUAL(data[0], (uint8_t)(200 & 0x7F));
    VERIFY_ARE_EQUAL(data[1], (uint8_t)(200 >> 7));

    uint16_t current{ 0 };
    uint16_t maximum{ 0 };

    VERIFY_IS_TRUE(native::TryReadChannelCountDetails(data, 4, &current, &maximum));
    VERIFY_ARE_EQUAL(current, (uint16_t)200);
    VERIFY_ARE_EQUAL(maximum, (uint16_t)300);

    VERIFY_IS_FALSE(native::TryReadChannelCountDetails(data, 3, &current, &maximum), L"exactly four bytes");

    uint8_t const eightBit[4]{ 0x80, 0x00, 0x01, 0x00 };
    VERIFY_IS_FALSE(native::TryReadChannelCountDetails(eightBit, 4, &current, &maximum));
}

void MidiCiProfileTests::TestMidiCiProfileDecisionBudget()
{
    auto const deadline = native::ProfileDecisionDeadline(10000);
    VERIFY_ARE_EQUAL(deadline, 12000ull);

    VERIFY_IS_FALSE(native::ProfileDecisionExpired(11999, deadline));
    VERIFY_IS_TRUE(native::ProfileDecisionExpired(12000, deadline));
    VERIFY_ARE_EQUAL(native::ProfileDecisionDeadline(UINT64_MAX - 1), UINT64_MAX);
}
