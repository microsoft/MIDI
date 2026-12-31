// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SysExFileFactsTests.h"

#include "SysExFileFacts.h"

#include <initializer_list>
#include <vector>

using namespace midisysextool;

namespace
{
    SysExFileFacts Scan(std::initializer_list<uint8_t> bytes)
    {
        std::vector<uint8_t> const data{ bytes };

        SysExFileScanner scanner{};
        scanner.Append(data);

        return scanner.Finish();
    }

    void VerifyBytes(std::vector<uint8_t> const& actual, std::initializer_list<uint8_t> expected)
    {
        VERIFY_ARE_EQUAL(expected.size(), actual.size());

        size_t i{ 0 };

        for (auto const value : expected)
        {
            VERIFY_ARE_EQUAL(value, actual[i++]);
        }
    }

    void VerifyProblem(SysExFileFacts const& facts, SysExFileProblem problem, uint64_t offset)
    {
        VERIFY_ARE_EQUAL(static_cast<int>(problem), static_cast<int>(facts.Problem));
        VERIFY_ARE_EQUAL(offset, facts.ProblemOffset);
        VERIFY_IS_FALSE(facts.IsSendable());
    }
}

void SysExFileFactsTests::CountsMessagesAndBytesInAManufacturerDump()
{
    auto const facts = Scan({
        0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41, 0xF7,
        0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x01, 0x30, 0x0F, 0xF7 });

    VERIFY_ARE_EQUAL(21ull, facts.FileBytes);
    VERIFY_ARE_EQUAL(2u, facts.Messages);

    // everything between each F0 and F7
    VERIFY_ARE_EQUAL(17ull, facts.DataBytes);
    VERIFY_ARE_EQUAL(11ull, facts.LargestMessageBytes);

    VERIFY_ARE_EQUAL(static_cast<int>(SysExIdKind::Manufacturer), static_cast<int>(facts.IdKind));
    VerifyBytes(facts.Id, { 0x41 });
    VERIFY_ARE_EQUAL(1u, facts.DistinctIds);
    VerifyBytes(facts.CommonHeader, { 0x10, 0x42, 0x12 });

    VERIFY_IS_TRUE(facts.IsSendable());
}

void SysExFileFactsTests::ReadsAThreeByteIdAndKeepsOnlyTheHeaderBytesEveryMessageShares()
{
    auto const facts = Scan({
        0xF0, 0x00, 0x20, 0x33, 0x01, 0x02, 0x03, 0xF7,
        0xF0, 0x00, 0x20, 0x33, 0x01, 0x05, 0x03, 0xF7 });

    VERIFY_ARE_EQUAL(static_cast<int>(SysExIdKind::Manufacturer), static_cast<int>(facts.IdKind));
    VerifyBytes(facts.Id, { 0x00, 0x20, 0x33 });
    VERIFY_ARE_EQUAL(1u, facts.DistinctIds);

    // the second byte differs, so only the first is common to both
    VerifyBytes(facts.CommonHeader, { 0x01 });
}

void SysExFileFactsTests::ReadsTheDeviceIdAndSubIdsOfAUniversalMessage()
{
    // Identity Request to all devices
    auto const facts = Scan({ 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 });

    VERIFY_ARE_EQUAL(static_cast<int>(SysExIdKind::UniversalNonRealTime), static_cast<int>(facts.IdKind));
    VerifyBytes(facts.Id, { 0x7E });

    VERIFY_IS_TRUE(facts.HasDeviceId);
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0x7F), facts.DeviceId);
    VERIFY_IS_TRUE(facts.HasSubId1);
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0x06), facts.SubId1);
    VERIFY_IS_TRUE(facts.HasSubId2);
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0x01), facts.SubId2);

    VERIFY_IS_FALSE(facts.DeviceIdsDiffer);
    VERIFY_IS_FALSE(facts.SubIdsDiffer);
    VERIFY_IS_TRUE(facts.CommonHeader.empty());
}

void SysExFileFactsTests::NoticesWhenUniversalMessagesDisagree()
{
    // Master Volume to device 10, then GM System On to all devices
    auto const facts = Scan({
        0xF0, 0x7F, 0x10, 0x04, 0x01, 0x00, 0x7F, 0xF7,
        0xF0, 0x7F, 0x7F, 0x09, 0x01, 0xF7 });

    VERIFY_ARE_EQUAL(static_cast<int>(SysExIdKind::UniversalRealTime), static_cast<int>(facts.IdKind));
    VERIFY_IS_TRUE(facts.DeviceIdsDiffer);
    VERIFY_IS_TRUE(facts.SubIdsDiffer);
}

void SysExFileFactsTests::CountsEachDifferentIdInAMixedFile()
{
    auto const facts = Scan({
        0xF0, 0x43, 0x10, 0x4C, 0xF7,
        0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7,
        0xF0, 0x43, 0x10, 0x4C, 0xF7,
        0xF0, 0x00, 0x00, 0x43, 0xF7 });

    VERIFY_ARE_EQUAL(4u, facts.Messages);

    // 43, 7E, and the three byte 00 00 43, which isn't the same manufacturer as 43
    VERIFY_ARE_EQUAL(3u, facts.DistinctIds);

    // the first message decides which ID is reported
    VerifyBytes(facts.Id, { 0x43 });
}

void SysExFileFactsTests::GivesTheSameAnswerWhenAMessageIsSplitAcrossReads()
{
    std::vector<uint8_t> const data{
        0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41, 0xF7,
        0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 };

    auto const whole = Scan({
        0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41, 0xF7,
        0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 });

    for (size_t split = 1; split < data.size(); ++split)
    {
        SysExFileScanner scanner{};
        scanner.Append(std::span<uint8_t const>{ data }.first(split));
        scanner.Append(std::span<uint8_t const>{ data }.subspan(split));

        auto const parts = scanner.Finish();

        VERIFY_ARE_EQUAL(whole.Messages, parts.Messages);
        VERIFY_ARE_EQUAL(whole.DataBytes, parts.DataBytes);
        VERIFY_ARE_EQUAL(whole.LargestMessageBytes, parts.LargestMessageBytes);
        VERIFY_ARE_EQUAL(whole.DistinctIds, parts.DistinctIds);
        VERIFY_IS_TRUE(whole.CommonHeader == parts.CommonHeader);
        VERIFY_IS_TRUE(parts.IsSendable());
    }
}

void SysExFileFactsTests::RealTimeBytesAreAllowedAnywhere()
{
    auto const facts = Scan({ 0xFE, 0xF0, 0x43, 0xF8, 0x10, 0xF7, 0xFC });

    VERIFY_IS_TRUE(facts.IsSendable());
    VERIFY_ARE_EQUAL(1u, facts.Messages);
    VERIFY_ARE_EQUAL(3ull, facts.RealTimeBytes);

    // clock isn't part of the message
    VERIFY_ARE_EQUAL(2ull, facts.DataBytes);
    VERIFY_ARE_EQUAL(4ull, facts.LargestMessageBytes);
    VerifyBytes(facts.CommonHeader, { 0x10 });
}

void SysExFileFactsTests::ReportsAnEmptyFileAndAFileWithNoMessages()
{
    auto const empty = Scan({});
    VerifyProblem(empty, SysExFileProblem::Empty, 0);

    auto const clockOnly = Scan({ 0xF8, 0xF8 });
    VerifyProblem(clockOnly, SysExFileProblem::NoMessages, 0);
}

void SysExFileFactsTests::ReportsAByteOutsideAnyMessage()
{
    // a note on between two messages
    auto const facts = Scan({ 0xF0, 0x43, 0x10, 0xF7, 0x90, 0x3C, 0x64, 0xF0, 0x43, 0x10, 0xF7 });

    VerifyProblem(facts, SysExFileProblem::OutsideMessage, 4);
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0x90), facts.ProblemByte);

    // the messages around it are still counted
    VERIFY_ARE_EQUAL(2u, facts.Messages);
}

void SysExFileFactsTests::ReportsAStatusByteInsideAMessage()
{
    auto const facts = Scan({ 0xF0, 0x43, 0x10, 0xB0, 0x07, 0xF7 });

    VerifyProblem(facts, SysExFileProblem::StatusInsideMessage, 3);
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0xB0), facts.ProblemByte);
    VERIFY_ARE_EQUAL(0u, facts.Messages);
}

void SysExFileFactsTests::ReportsAStartBeforeTheOpenMessageEnded()
{
    auto const facts = Scan({ 0xF0, 0x43, 0x10, 0xF0, 0x43, 0x10, 0xF7 });

    VerifyProblem(facts, SysExFileProblem::StartInsideMessage, 3);

    // the second F0 starts a message of its own
    VERIFY_ARE_EQUAL(1u, facts.Messages);
}

void SysExFileFactsTests::ReportsAnEndWithNoStart()
{
    auto const facts = Scan({ 0xF0, 0x43, 0xF7, 0xF7 });

    VerifyProblem(facts, SysExFileProblem::EndOutsideMessage, 3);
}

void SysExFileFactsTests::ReportsAFileThatStopsPartWayThroughAMessage()
{
    auto const facts = Scan({ 0xF0, 0x43, 0x10, 0xF7, 0xF0, 0x43, 0x10, 0x4C });

    VerifyProblem(facts, SysExFileProblem::Unterminated, 8);
    VERIFY_ARE_EQUAL(1u, facts.Messages);
}
