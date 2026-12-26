// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#include "pch.h"
#include "BleMidi1CodecTests.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;

namespace
{
    std::vector<MidiBleMidi1::DecodedSegment> Decode(
        MidiBleMidi1::PacketDecoder& decoder,
        std::vector<uint8_t> const& packet,
        bool expectedResult = true)
    {
        std::vector<MidiBleMidi1::DecodedSegment> segments;

        auto const result = decoder.DecodePacket(packet.data(), packet.size(), segments);

        VERIFY_ARE_EQUAL(expectedResult, result);

        return segments;
    }

    // Every byte in every segment, in order. Segment boundaries only carry timing, so this is
    // what a decoder consumer ultimately sees.
    std::vector<uint8_t> FlattenBytes(std::vector<MidiBleMidi1::DecodedSegment> const& segments)
    {
        std::vector<uint8_t> bytes;

        for (auto const& segment : segments)
        {
            bytes.insert(bytes.end(), segment.Bytes.begin(), segment.Bytes.end());
        }

        return bytes;
    }

    std::wstring FormatBytes(std::vector<uint8_t> const& bytes)
    {
        std::wstring text;

        for (auto const& b : bytes)
        {
            wchar_t buffer[6]{ };
            swprintf_s(buffer, ARRAYSIZE(buffer), L"%02X ", b);
            text += buffer;
        }

        return text;
    }

    void VerifyBytes(std::vector<uint8_t> const& expected, std::vector<uint8_t> const& actual)
    {
        Log::Comment((L"Expected: " + FormatBytes(expected)).c_str());
        Log::Comment((L"Actual:   " + FormatBytes(actual)).c_str());

        VERIFY_ARE_EQUAL(expected.size(), actual.size());

        for (size_t i = 0; i < expected.size() && i < actual.size(); i++)
        {
            VERIFY_ARE_EQUAL(expected[i], actual[i]);
        }
    }

    constexpr uint8_t Header(uint16_t const timestamp)
    {
        return static_cast<uint8_t>(0x80 | ((timestamp >> 7) & 0x3F));
    }

    constexpr uint8_t Timestamp(uint16_t const timestamp)
    {
        return static_cast<uint8_t>(0x80 | (timestamp & 0x7F));
    }
}


void BleMidi1CodecTests::TestEmptyPayloadIsAccepted()
{
    // the Peripheral answers the initial Characteristic read with a packet that has no payload
    MidiBleMidi1::PacketDecoder decoder;
    std::vector<MidiBleMidi1::DecodedSegment> segments;

    VERIFY_IS_TRUE(decoder.DecodePacket(nullptr, 0, segments));
    VERIFY_IS_TRUE(segments.empty());
}

void BleMidi1CodecTests::TestPacketWithoutHeaderBitIsRejected()
{
    MidiBleMidi1::PacketDecoder decoder;

    // bit 7 of the Header Byte is always set
    auto segments = Decode(decoder, { 0x00, 0x80, 0x90, 0x40, 0x7F }, false);

    VERIFY_IS_TRUE(segments.empty());
}

void BleMidi1CodecTests::TestSingleFullMessageIsDecoded()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, { Header(4660), Timestamp(4660), 0x90, 0x40, 0x7F });

    VERIFY_ARE_EQUAL((size_t)1, segments.size());
    VERIFY_ARE_EQUAL((uint32_t)0, segments[0].RelativeMilliseconds);
    VerifyBytes({ 0x90, 0x40, 0x7F }, segments[0].Bytes);
}

void BleMidi1CodecTests::TestTruncatedMessageDoesNotOverrun()
{
    MidiBleMidi1::PacketDecoder decoder;

    // a note on missing its velocity byte
    auto segments = Decode(decoder, { Header(0), Timestamp(0), 0x90, 0x40 });

    VerifyBytes({ 0x90, 0x40 }, FlattenBytes(segments));
}

void BleMidi1CodecTests::TestTrailingTimestampByteIsIgnored()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, { Header(0), Timestamp(0), 0x90, 0x40, 0x7F, Timestamp(5) });

    VerifyBytes({ 0x90, 0x40, 0x7F }, FlattenBytes(segments));
}

void BleMidi1CodecTests::TestTimestampSpacingIsRelativeToFirstMessage()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, {
        Header(1000),
        Timestamp(1000), 0x90, 0x40, 0x7F,
        Timestamp(1007), 0x90, 0x41, 0x7F });

    VERIFY_ARE_EQUAL((size_t)2, segments.size());
    VERIFY_ARE_EQUAL((uint32_t)0, segments[0].RelativeMilliseconds);
    VERIFY_ARE_EQUAL((uint32_t)7, segments[1].RelativeMilliseconds);
}

void BleMidi1CodecTests::TestTimestampLowWrapIncrementsTimestampHigh()
{
    MidiBleMidi1::PacketDecoder decoder;

    // The increment is never transmitted. A timestampLow smaller than the preceding one is the
    // only signal that the 13 bit value crossed a 128 ms boundary inside this packet.
    auto segments = Decode(decoder, {
        0x80,           // timestampHigh 0
        0xFF, 0x90, 0x40, 0x7F,     // timestampLow 127 -> 127 ms
        0x80, 0x90, 0x41, 0x7F });  // timestampLow 0   -> 128 ms

    VERIFY_ARE_EQUAL((size_t)2, segments.size());
    VERIFY_ARE_EQUAL((uint32_t)0, segments[0].RelativeMilliseconds);
    VERIFY_ARE_EQUAL((uint32_t)1, segments[1].RelativeMilliseconds);
}

void BleMidi1CodecTests::TestRunningStatusWithTimestampIsExpanded()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, {
        Header(0),
        Timestamp(0), 0x90, 0x40, 0x7F,
        Timestamp(1), 0x41, 0x7F });

    // the omitted status byte is restored, because everything downstream expects whole messages
    VerifyBytes({ 0x90, 0x40, 0x7F, 0x90, 0x41, 0x7F }, FlattenBytes(segments));
}

void BleMidi1CodecTests::TestRunningStatusWithoutTimestampInheritsTimestamp()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, {
        Header(0),
        Timestamp(4), 0x90, 0x40, 0x7F,
        0x41, 0x7F });

    VerifyBytes({ 0x90, 0x40, 0x7F, 0x90, 0x41, 0x7F }, FlattenBytes(segments));

    // no timestamp byte means the timestamp of the most recent preceding message applies
    VERIFY_ARE_EQUAL((size_t)1, segments.size());
}

void BleMidi1CodecTests::TestRunningStatusIsCanceledByEndOfPacket()
{
    MidiBleMidi1::PacketDecoder decoder;

    Decode(decoder, { Header(0), Timestamp(0), 0x90, 0x40, 0x7F });

    // the second packet's data bytes have no status to attach to and are dropped
    auto segments = Decode(decoder, { Header(0), Timestamp(1), 0x41, 0x7F });

    VERIFY_IS_TRUE(FlattenBytes(segments).empty());
}

void BleMidi1CodecTests::TestSystemCommonDoesNotCancelRunningStatus()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, {
        Header(0),
        Timestamp(0), 0x90, 0x40, 0x7F,
        Timestamp(1), 0xF3, 0x05,           // song select
        Timestamp(2), 0x41, 0x7F,
        Timestamp(3), 0xF2, 0x10, 0x20,     // song position pointer
        Timestamp(4), 0x42, 0x7F });

    if (Feature_Servicing_MIDI2BluetoothMidiConformance::IsEnabled())
    {
        VerifyBytes({
            0x90, 0x40, 0x7F,
            0xF3, 0x05,
            0x90, 0x41, 0x7F,
            0xF2, 0x10, 0x20,
            0x90, 0x42, 0x7F }, FlattenBytes(segments));
    }
    else
    {
        // the data bytes after each System Common message have nothing to expand into
        VerifyBytes({ 0x90, 0x40, 0x7F, 0xF3, 0x05, 0xF2, 0x10, 0x20 }, FlattenBytes(segments));
    }
}

void BleMidi1CodecTests::TestSystemRealTimeDoesNotCancelRunningStatus()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, {
        Header(0),
        Timestamp(0), 0x90, 0x40, 0x7F,
        Timestamp(1), 0xF8,             // timing clock
        Timestamp(2), 0x41, 0x7F });

    VerifyBytes({ 0x90, 0x40, 0x7F, 0xF8, 0x90, 0x41, 0x7F }, FlattenBytes(segments));
}

void BleMidi1CodecTests::TestSysExInSinglePacketIsDecoded()
{
    MidiBleMidi1::PacketDecoder decoder;

    auto segments = Decode(decoder, {
        Header(0),
        Timestamp(0), 0xF0, 0x7E, 0x00, 0x09, 0x01,
        Timestamp(1), 0xF7 });

    VerifyBytes({ 0xF0, 0x7E, 0x00, 0x09, 0x01, 0xF7 }, FlattenBytes(segments));
    VERIFY_IS_FALSE(decoder.IsInSysex());
}

void BleMidi1CodecTests::TestSysExSpanningPacketsIsDecoded()
{
    MidiBleMidi1::PacketDecoder decoder;

    std::vector<uint8_t> bytes;

    auto append = [&bytes](std::vector<MidiBleMidi1::DecodedSegment> const& segments)
        {
            auto flattened = FlattenBytes(segments);
            bytes.insert(bytes.end(), flattened.begin(), flattened.end());
        };

    append(Decode(decoder, { Header(0), Timestamp(0), 0xF0, 0x01, 0x02, 0x03 }));
    VERIFY_IS_TRUE(decoder.IsInSysex());

    // a continuation packet has a header byte but no timestamp byte, which is the only signal
    // that these are SysEx data bytes rather than the start of a message
    append(Decode(decoder, { Header(0), 0x04, 0x05, 0x06 }));
    VERIFY_IS_TRUE(decoder.IsInSysex());

    append(Decode(decoder, { Header(0), 0x07, Timestamp(3), 0xF7 }));
    VERIFY_IS_FALSE(decoder.IsInSysex());

    VerifyBytes({ 0xF0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0xF7 }, bytes);
}

void BleMidi1CodecTests::TestSystemRealTimeInsideSysExDoesNotEndIt()
{
    MidiBleMidi1::PacketDecoder decoder;

    Decode(decoder, { Header(0), Timestamp(0), 0xF0, 0x01, 0x02 });

    auto segments = Decode(decoder, { Header(0), 0x03, Timestamp(1), 0xFE, 0x04 });

    VerifyBytes({ 0x03, 0xFE, 0x04 }, FlattenBytes(segments));
    VERIFY_IS_TRUE(decoder.IsInSysex());
}

void BleMidi1CodecTests::TestBuilderWritesHeaderAndTimestampBytes()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<uint8_t> message{ 0x90, 0x40, 0x7F };
    builder.AppendMessage(message.data(), message.size(), 4660);

    auto packets = builder.TakePackets();

    VERIFY_ARE_EQUAL((size_t)1, packets.size());
    VerifyBytes({ Header(4660), Timestamp(4660), 0x90, 0x40, 0x7F }, packets[0]);
}

void BleMidi1CodecTests::TestBuilderPacksMultipleMessagesIntoOnePacket()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<uint8_t> first{ 0x90, 0x40, 0x7F };
    std::vector<uint8_t> second{ 0x90, 0x41, 0x7F };

    builder.AppendMessage(first.data(), first.size(), 10);
    builder.AppendMessage(second.data(), second.size(), 12);

    auto packets = builder.TakePackets();

    VERIFY_ARE_EQUAL((size_t)1, packets.size());
    VerifyBytes({ Header(10), Timestamp(10), 0x90, 0x40, 0x7F, Timestamp(12), 0x90, 0x41, 0x7F }, packets[0]);
}

void BleMidi1CodecTests::TestBuilderNeverSplitsANonSysExMessage()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<uint8_t> message{ 0x90, 0x40, 0x7F };

    // header plus four messages is 17 bytes, so the fifth cannot fit
    for (int i = 0; i < 6; i++)
    {
        builder.AppendMessage(message.data(), message.size(), 10);
    }

    auto packets = builder.TakePackets();

    VERIFY_ARE_EQUAL((size_t)2, packets.size());
    VERIFY_ARE_EQUAL((size_t)17, packets[0].size());
    VERIFY_ARE_EQUAL((size_t)9, packets[1].size());

    for (auto const& packet : packets)
    {
        VERIFY_IS_TRUE(packet.size() <= 20);
    }
}

void BleMidi1CodecTests::TestBuilderStartsNewPacketWhenTimestampHighChanges()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<uint8_t> message{ 0x90, 0x40, 0x7F };

    // a packet carries a single timestampHigh, so crossing a 128 ms boundary needs a new one
    builder.AppendMessage(message.data(), message.size(), 127);
    builder.AppendMessage(message.data(), message.size(), 128);

    auto packets = builder.TakePackets();

    VERIFY_ARE_EQUAL((size_t)2, packets.size());
    VERIFY_ARE_EQUAL(Header(127), packets[0][0]);
    VERIFY_ARE_EQUAL(Header(128), packets[1][0]);
}

void BleMidi1CodecTests::TestBuilderSplitsSysExAcrossPacketsWithoutTimestampBytes()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(8);

    std::vector<uint8_t> start{ 0xF0, 0x01, 0x02, 0x03, 0x04, 0x05 };
    std::vector<uint8_t> more{ 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B };

    builder.AppendMessage(start.data(), start.size(), 0);
    builder.AppendMessage(more.data(), more.size(), 0);

    auto packets = builder.TakePackets();

    VERIFY_IS_TRUE(packets.size() >= 2);

    // the first packet carries the timestamp byte and the SysEx start byte
    VERIFY_ARE_EQUAL(Header(0), packets[0][0]);
    VERIFY_ARE_EQUAL(Timestamp(0), packets[0][1]);
    VERIFY_ARE_EQUAL((uint8_t)0xF0, packets[0][2]);

    // every continuation packet is a header byte followed immediately by data
    for (size_t i = 1; i < packets.size(); i++)
    {
        VERIFY_ARE_EQUAL(Header(0), packets[i][0]);
        VERIFY_IS_TRUE(packets[i].size() > 1);
        VERIFY_ARE_EQUAL(0, packets[i][1] & 0x80);
    }
}

void BleMidi1CodecTests::TestBuilderGivesSysExEndByteItsOwnTimestampByte()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<uint8_t> start{ 0xF0, 0x7E, 0x00 };
    std::vector<uint8_t> end{ 0x09, 0x01, 0xF7 };

    builder.AppendMessage(start.data(), start.size(), 3);
    builder.AppendMessage(end.data(), end.size(), 3);

    auto packets = builder.TakePackets();

    VERIFY_ARE_EQUAL((size_t)1, packets.size());
    VerifyBytes({ Header(3), Timestamp(3), 0xF0, 0x7E, 0x00, 0x09, 0x01, Timestamp(3), 0xF7 }, packets[0]);
}

void BleMidi1CodecTests::TestBuilderGivesRealTimeInsideSysExItsOwnTimestampByte()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<uint8_t> start{ 0xF0, 0x01, 0x02 };
    std::vector<uint8_t> clock{ 0xF8 };
    std::vector<uint8_t> more{ 0x03, 0xF7 };

    builder.AppendMessage(start.data(), start.size(), 1);
    builder.AppendMessage(clock.data(), clock.size(), 2);
    builder.AppendMessage(more.data(), more.size(), 3);

    auto packets = builder.TakePackets();

    VERIFY_ARE_EQUAL((size_t)1, packets.size());
    VerifyBytes({ Header(1), Timestamp(1), 0xF0, 0x01, 0x02, Timestamp(2), 0xF8, 0x03, Timestamp(3), 0xF7 }, packets[0]);
}

void BleMidi1CodecTests::TestRoundTripOfChannelMessages()
{
    MidiBleMidi1::PacketBuilder builder;
    builder.SetMaxPacketByteCount(20);

    std::vector<std::vector<uint8_t>> messages
    {
        { 0x90, 0x40, 0x7F },
        { 0xB0, 0x07, 0x64 },
        { 0xC1, 0x20 },
        { 0xE0, 0x00, 0x40 },
        { 0xF8 },
        { 0x80, 0x40, 0x00 },
    };

    for (auto const& message : messages)
    {
        builder.AppendMessage(message.data(), message.size(), 100);
    }

    std::vector<uint8_t> expected;

    for (auto const& message : messages)
    {
        expected.insert(expected.end(), message.begin(), message.end());
    }

    MidiBleMidi1::PacketDecoder decoder;
    std::vector<uint8_t> actual;

    for (auto const& packet : builder.TakePackets())
    {
        std::vector<MidiBleMidi1::DecodedSegment> segments;
        VERIFY_IS_TRUE(decoder.DecodePacket(packet.data(), packet.size(), segments));

        auto flattened = FlattenBytes(segments);
        actual.insert(actual.end(), flattened.begin(), flattened.end());
    }

    VerifyBytes(expected, actual);
}

void BleMidi1CodecTests::TestRoundTripOfSysExAcrossPackets()
{
    MidiBleMidi1::PacketBuilder builder;

    // small enough to force several continuation packets
    builder.SetMaxPacketByteCount(10);

    std::vector<uint8_t> expected;
    expected.push_back(0xF0);

    for (uint8_t i = 0; i < 40; i++)
    {
        expected.push_back(i);
    }

    expected.push_back(0xF7);

    // sent the way the UMP translator produces it: a few bytes at a time
    for (size_t i = 0; i < expected.size(); i += 6)
    {
        auto const count = (std::min)((size_t)6, expected.size() - i);
        builder.AppendMessage(expected.data() + i, count, 55);
    }

    MidiBleMidi1::PacketDecoder decoder;
    std::vector<uint8_t> actual;

    for (auto const& packet : builder.TakePackets())
    {
        VERIFY_IS_TRUE(packet.size() <= 10);

        std::vector<MidiBleMidi1::DecodedSegment> segments;
        VERIFY_IS_TRUE(decoder.DecodePacket(packet.data(), packet.size(), segments));

        auto flattened = FlattenBytes(segments);
        actual.insert(actual.end(), flattened.begin(), flattened.end());
    }

    VerifyBytes(expected, actual);
    VERIFY_IS_FALSE(decoder.IsInSysex());
}

// ---------------------------------------------------------------------------
// Timestamp correlation across packets
//
// Anchoring each packet to its own arrival time produced timestamps that went
// backwards at packet boundaries, which is what these cover.
// ---------------------------------------------------------------------------

namespace
{
    // 10,000 ticks per millisecond keeps the arithmetic easy to read.
    constexpr uint64_t TestTicksPerMillisecond = 10000;

    std::vector<MidiBleMidi1::DecodedSegment> MakeSegments(std::vector<uint16_t> const& senderTimestamps)
    {
        std::vector<MidiBleMidi1::DecodedSegment> segments;

        for (auto const& timestamp : senderTimestamps)
        {
            MidiBleMidi1::DecodedSegment segment{};
            segment.SenderTimestamp = timestamp;
            segment.Bytes.push_back(0x90);
            segments.push_back(std::move(segment));
        }

        return segments;
    }

    std::vector<uint64_t> MapPacket(
        MidiBleMidi1::TimestampCorrelator& correlator,
        std::vector<uint16_t> const& senderTimestamps,
        uint64_t localArrival)
    {
        auto const segments = MakeSegments(senderTimestamps);

        std::vector<uint64_t> mapped;
        correlator.MapPacket(segments, localArrival, TestTicksPerMillisecond, mapped);

        return mapped;
    }
}

void BleMidi1CodecTests::TestCorrelatorKeepsSpacingWithinAPacket()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // one packet carrying three messages 10 ms and 20 ms apart
    auto const mapped = MapPacket(correlator, { 100, 110, 130 }, 1000 * TestTicksPerMillisecond);

    VERIFY_ARE_EQUAL((size_t)3, mapped.size());
    VERIFY_ARE_EQUAL(10 * TestTicksPerMillisecond, mapped[1] - mapped[0]);
    VERIFY_ARE_EQUAL(20 * TestTicksPerMillisecond, mapped[2] - mapped[1]);
}

void BleMidi1CodecTests::TestCorrelatorIsMonotonicAcrossPackets()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // The reported defect: the earliest message of a later packet landed before
    // the last message of the packet before it.
    auto const first = MapPacket(correlator, { 100, 130, 170 }, 1000 * TestTicksPerMillisecond);
    auto const second = MapPacket(correlator, { 175, 225 }, 1080 * TestTicksPerMillisecond);

    VERIFY_IS_TRUE(first[1] > first[0]);
    VERIFY_IS_TRUE(first[2] > first[1]);
    VERIFY_IS_TRUE(second[0] > first[2]);
    VERIFY_IS_TRUE(second[1] > second[0]);

    // spacing must survive the packet boundary too
    VERIFY_ARE_EQUAL(50 * TestTicksPerMillisecond, second[1] - second[0]);
}

void BleMidi1CodecTests::TestCorrelatorHandlesSenderClockWrap()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    auto const before = MapPacket(correlator, { 8180 }, 1000 * TestTicksPerMillisecond);

    // 8191 -> 0 is a wrap, not a jump backwards of 8,180 ms
    auto const after = MapPacket(correlator, { 8 }, 1020 * TestTicksPerMillisecond);

    VERIFY_IS_TRUE(after[0] > before[0]);
    VERIFY_ARE_EQUAL(20 * TestTicksPerMillisecond, after[0] - before[0]);
}

void BleMidi1CodecTests::TestCorrelatorNeverReturnsAFutureTimestamp()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t const arrival = 1000 * TestTicksPerMillisecond;
    auto const mapped = MapPacket(correlator, { 500 }, arrival);

    VERIFY_IS_TRUE(mapped[0] <= arrival);

    // a sender whose clock races ahead must still not be scheduled in the future
    uint64_t const laterArrival = arrival + (5 * TestTicksPerMillisecond);
    auto const racing = MapPacket(correlator, { 4000 }, laterArrival);

    VERIFY_IS_TRUE(racing[0] <= laterArrival);
}

void BleMidi1CodecTests::TestCorrelatorIgnoresImplausibleBackwardsJump()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t const arrival = 1000 * TestTicksPerMillisecond;

    auto const first = MapPacket(correlator, { 4000 }, arrival);

    // 4000 -> 3000 is a 7,192 ms forward wrap, which is not credible between two packets, so the
    // correlation is rebuilt against the arrival time rather than believed
    auto const second = MapPacket(correlator, { 3000 }, arrival);

    VERIFY_IS_TRUE(second[0] >= first[0]);
    VERIFY_IS_TRUE(second[0] - first[0] < TestTicksPerMillisecond);
}

void BleMidi1CodecTests::TestCorrelatorRecoversAfterALongSilence()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t const arrival = 1000 * TestTicksPerMillisecond;

    MapPacket(correlator, { 4000 }, arrival);

    // A device that is idle while an app is closed and reopened comes back with a gap that cannot
    // be told apart from a wrap. Treating that as no elapsed time froze the sender clock and left
    // every later message stamped tens of seconds in the past.
    uint64_t const laterArrival = arrival + (30000 * TestTicksPerMillisecond);
    auto const afterSilence = MapPacket(correlator, { 100 }, laterArrival);

    VERIFY_ARE_EQUAL(laterArrival, afterSilence[0]);

    // and normal spacing has to work again straight away
    auto const next = MapPacket(correlator, { 140 }, laterArrival + (40 * TestTicksPerMillisecond));

    VERIFY_ARE_EQUAL(40 * TestTicksPerMillisecond, next[0] - afterSilence[0]);
}

void BleMidi1CodecTests::TestCorrelatorRecoversWhenASilenceHidesUnderTheGapThreshold()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t const arrival = 1000 * TestTicksPerMillisecond;

    MapPacket(correlator, { 1000 }, arrival);

    // 20 s of real silence reaches a 13-bit millisecond clock as 20000 % 8192 = 3616 ms, which is
    // below the implausible-gap threshold and reads as an ordinary short delta. Only the local
    // arrival clock can tell that 20 s really passed.
    uint16_t const senderTimestamp = static_cast<uint16_t>((1000 + 3616) & MidiBleMidi1::TimestampMask);
    uint64_t const laterArrival = arrival + (20000 * TestTicksPerMillisecond);

    auto const afterSilence = MapPacket(correlator, { senderTimestamp }, laterArrival);

    VERIFY_ARE_EQUAL(laterArrival, afterSilence[0]);
}

void BleMidi1CodecTests::TestCorrelatorSnapsBackFromALargeDrift()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t arrival = 1000 * TestTicksPerMillisecond;

    MapPacket(correlator, { 1000 }, arrival);

    // A sender whose clock barely advances while real time runs on leaves the offset seconds
    // behind, and creeping back a millisecond per packet would take one packet per millisecond.
    arrival += 5000 * TestTicksPerMillisecond;

    auto const mapped = MapPacket(correlator, { 1010 }, arrival);

    VERIFY_ARE_EQUAL(arrival, mapped[0]);
}

void BleMidi1CodecTests::TestCorrelatorForgetsAStaleMinimumAfterTheWindow()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // one packet arrives with no measurable delay, which is not representative of the link
    MapPacket(correlator, { 1000 }, 1000 * TestTicksPerMillisecond);

    // every later packet carries a steady 50 ms of transport delay
    MapPacket(correlator, { 1050 }, 1100 * TestTicksPerMillisecond);
    MapPacket(correlator, { 3450 }, 3500 * TestTicksPerMillisecond);

    // Past the window the unrepresentative sample is forgotten. A minimum taken over all history
    // would still be anchored to it and would stamp this message 50 ms early.
    uint64_t const arrival = 6200 * TestTicksPerMillisecond;

    auto const mapped = MapPacket(correlator, { 6150 }, arrival);

    VERIFY_ARE_EQUAL(arrival, mapped[0]);
}

void BleMidi1CodecTests::TestCorrelatorRejectsJitterFromASlowConnectionInterval()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    MapPacket(correlator, { 1000 }, 1000 * TestTicksPerMillisecond);

    // Nothing may assume a connection interval. Some devices negotiate 40 ms, and a
    // retransmission doubles that, but none of it is a clock change so the offset must not move.
    auto const mapped = MapPacket(correlator, { 1015 }, 1095 * TestTicksPerMillisecond);

    VERIFY_ARE_EQUAL(1015 * TestTicksPerMillisecond, mapped[0]);
}

void BleMidi1CodecTests::TestCorrelatorFallsBackToArrivalWhenTheSenderClockNeverMoves()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // An SMC-PAD Pocket behaves like this: every packet carries the same timestamp no matter how
    // much time really passed, so correlating against it pins everything to one instant.
    uint64_t arrival = 1000 * TestTicksPerMillisecond;

    for (int i = 0; i < 4; i++)
    {
        MapPacket(correlator, { 500 }, arrival);
        arrival += 200 * TestTicksPerMillisecond;
    }

    VERIFY_IS_TRUE(correlator.SenderClockIsStalled());

    auto const mapped = MapPacket(correlator, { 500 }, arrival);

    VERIFY_ARE_EQUAL(arrival, mapped[0]);

    // and real spacing has to come back, not collapse onto the previous instant
    arrival += 200 * TestTicksPerMillisecond;

    auto const next = MapPacket(correlator, { 500 }, arrival);

    VERIFY_ARE_EQUAL(200 * TestTicksPerMillisecond, next[0] - mapped[0]);
}

void BleMidi1CodecTests::TestCorrelatorKeepsUsingASenderClockThatDoesMove()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // A LUMI Keys advances its clock with real time, so nothing here may be abandoned.
    uint64_t arrival = 1000 * TestTicksPerMillisecond;
    uint16_t senderTimestamp{ 500 };

    for (int i = 0; i < 8; i++)
    {
        MapPacket(correlator, { senderTimestamp }, arrival);

        arrival += 200 * TestTicksPerMillisecond;
        senderTimestamp = static_cast<uint16_t>((senderTimestamp + 200) & MidiBleMidi1::TimestampMask);
    }

    VERIFY_IS_FALSE(correlator.SenderClockIsStalled());
    VERIFY_IS_TRUE(correlator.HaveSeenSenderClockAdvance());
}

void BleMidi1CodecTests::TestCorrelatorJudgesASteadilyStreamingDeviceWithoutLongGaps()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // A wind controller on a 15 ms connection interval never leaves a gap long enough to prove a
    // clock is stopped, but its timestamps do move, and that alone settles the question.
    uint64_t arrival = 1000 * TestTicksPerMillisecond;
    uint16_t senderTimestamp{ 500 };

    for (int i = 0; i < 6; i++)
    {
        MapPacket(correlator, { senderTimestamp }, arrival);

        arrival += 15 * TestTicksPerMillisecond;
        senderTimestamp = static_cast<uint16_t>((senderTimestamp + 15) & MidiBleMidi1::TimestampMask);
    }

    VERIFY_IS_TRUE(correlator.HaveSeenSenderClockAdvance());
    VERIFY_IS_FALSE(correlator.SenderClockIsStalled());
}

void BleMidi1CodecTests::TestCorrelatorResumesCorrelatingWhenASenderClockStartsMoving()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t arrival = 1000 * TestTicksPerMillisecond;

    for (int i = 0; i < 4; i++)
    {
        MapPacket(correlator, { 500 }, arrival);
        arrival += 200 * TestTicksPerMillisecond;
    }

    VERIFY_IS_TRUE(correlator.SenderClockIsStalled());

    // A firmware update can fix this, so giving up has to be a runtime judgment rather than a
    // permanent verdict on the device.
    uint16_t senderTimestamp{ 500 };

    for (int i = 0; i < 3; i++)
    {
        senderTimestamp = static_cast<uint16_t>((senderTimestamp + 200) & MidiBleMidi1::TimestampMask);
        arrival += 200 * TestTicksPerMillisecond;

        MapPacket(correlator, { senderTimestamp }, arrival);
    }

    VERIFY_IS_FALSE(correlator.SenderClockIsStalled());
}

void BleMidi1CodecTests::TestCorrelatorDoesNotAbandonASenderClockOverOneCoalescedBurst()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    uint64_t arrival = 1000 * TestTicksPerMillisecond;

    MapPacket(correlator, { 500 }, arrival);

    // Two packets sharing a timestamp is a device coalescing a burst, not a stopped clock.
    arrival += 200 * TestTicksPerMillisecond;
    MapPacket(correlator, { 500 }, arrival);

    arrival += 200 * TestTicksPerMillisecond;
    MapPacket(correlator, { 500 }, arrival);

    VERIFY_IS_FALSE(correlator.SenderClockIsStalled());
}

void BleMidi1CodecTests::TestCorrelatorAbandonsASenderClockThatWrapsEarly()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // A Numark Party Mix III's timestamp wraps at about 6554 ms instead of 8192, so every wrap
    // reads as the clock leaping 1.6 seconds ahead.
    uint64_t const start = 1000 * TestTicksPerMillisecond;
    std::vector<uint64_t> mapped;
    uint64_t arrival{ 0 };

    for (uint64_t t = 0; t < 25000; t += 15)
    {
        arrival = start + (t + 3) * TestTicksPerMillisecond;
        mapped = MapPacket(correlator, { static_cast<uint16_t>((t % 6554) & MidiBleMidi1::TimestampMask) }, arrival);
    }

    VERIFY_IS_TRUE(correlator.SenderClockIsUnreliable());
    VERIFY_IS_TRUE(correlator.SenderClockIsUnusable());
    VERIFY_IS_FALSE(correlator.SenderClockIsStalled());
    VERIFY_ARE_EQUAL(arrival, mapped[0]);

    // only a new link gets a fresh judgment
    correlator.Reset();
    VERIFY_IS_FALSE(correlator.SenderClockIsUnreliable());
}

void BleMidi1CodecTests::TestCorrelatorKeepsASenderClockThroughRetransmissions()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    // On a 40 ms connection interval, a retransmitted packet arrives 80 ms late. That isn't the
    // clock jumping, however often it happens, and neither is the very first packet being late.
    uint64_t const start = 1000 * TestTicksPerMillisecond;

    for (uint64_t i = 0; i < 4500; i++)
    {
        uint64_t const t = i * 40;
        uint64_t const transit = (i % 10 == 0) ? 80 : 2;

        MapPacket(correlator, { static_cast<uint16_t>(t & MidiBleMidi1::TimestampMask) }, start + (t + transit) * TestTicksPerMillisecond);
    }

    VERIFY_IS_FALSE(correlator.SenderClockIsUnreliable());
    VERIFY_IS_FALSE(correlator.SenderClockIsUnusable());
}

void BleMidi1CodecTests::TestCorrelatorResetRebuildsMapping()
{
    MidiBleMidi1::TimestampCorrelator correlator;

    MapPacket(correlator, { 5000 }, 1000 * TestTicksPerMillisecond);

    correlator.Reset();

    // after a link drop the remote clock has no continuity, so a much smaller
    // sender timestamp must still map near the new arrival time
    uint64_t const arrival = 9000 * TestTicksPerMillisecond;
    auto const afterReset = MapPacket(correlator, { 10 }, arrival);

    VERIFY_ARE_EQUAL(arrival, afterReset[0]);
}

void BleMidi1CodecTests::TestDecoderReportsSenderTimestamp()
{
    MidiBleMidi1::PacketDecoder decoder;
    std::vector<MidiBleMidi1::DecodedSegment> segments;

    // timestampHigh = 3 -> 3 << 7 = 384; timestampLow = 20 -> 404 ms
    std::vector<uint8_t> packet{ 0x83, (uint8_t)(0x80 | 20), 0x90, 0x40, 0x7F };

    VERIFY_IS_TRUE(decoder.DecodePacket(packet.data(), packet.size(), segments));
    VERIFY_ARE_EQUAL((size_t)1, segments.size());
    VERIFY_ARE_EQUAL((uint16_t)404, segments[0].SenderTimestamp);
}
