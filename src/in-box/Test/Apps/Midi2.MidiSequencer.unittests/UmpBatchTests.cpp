// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "UmpBatchTests.h"

#include "UmpBatch.h"

#include <initializer_list>
#include <set>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    using Message = std::vector<uint32_t>;

    // MIDI 2.0 note ons on group 0, channel 0.
    Message const NoteC{ 0x40903C00, 0xC0000000 };
    Message const NoteE{ 0x40904000, 0xC0000000 };
    Message const NoteG{ 0x40904300, 0xC0000000 };
    Message const NoteB{ 0x40904700, 0xC0000000 };
    Message const NoteD{ 0x40904A00, 0xC0000000 };

    // A timing clock, one word, and a flex data message, four.
    Message const Clock{ 0x10F80000 };
    Message const Flex{ 0xD0100000, 0x00000001, 0x00000002, 0x00000003 };

    // 7-bit SysEx packets on groups 0 and 1.
    Message const SysEx7Start{ 0x30160000, 0x00000000 };
    Message const SysEx7Continue{ 0x30260000, 0x00000000 };
    Message const SysEx7End{ 0x30360000, 0x00000000 };
    Message const SysEx7Complete{ 0x30060000, 0x00000000 };
    Message const SysEx7StartGroup1{ 0x31160000, 0x00000000 };
    Message const SysEx7EndGroup1{ 0x31360000, 0x00000000 };

    // 8-bit SysEx packets on group 0, streams 1 and 2.
    Message const SysEx8Start1{ 0x501E0100, 0, 0, 0 };
    Message const SysEx8Continue1{ 0x502E0100, 0, 0, 0 };
    Message const SysEx8End1{ 0x503E0100, 0, 0, 0 };
    Message const SysEx8Start2{ 0x501E0200, 0, 0, 0 };
    Message const SysEx8Continue2{ 0x502E0200, 0, 0, 0 };
    Message const SysEx8End2{ 0x503E0200, 0, 0, 0 };

    struct Call
    {
        uint64_t Timestamp{ 0 };
        std::vector<uint32_t> Words{};
        bool Taken{ false };
    };

    // Records every call, and turns down the ones it's told to.
    class FakeSink final : public IUmpSink
    {
    public:
        bool SendWords(_In_ uint64_t timestamp, _In_ uint32_t wordCount,
            _In_reads_(wordCount) uint32_t const* words) noexcept override
        {
            try
            {
                auto const taken = !Refuse.contains(Calls.size());
                Calls.push_back(Call{ timestamp, std::vector<uint32_t>(words, words + wordCount), taken });
                return taken;
            }
            catch (...)
            {
                return false;
            }
        }

        // What the service took, in order.
        std::vector<uint32_t> Taken() const
        {
            std::vector<uint32_t> words{};

            for (auto const& call : Calls)
            {
                if (call.Taken)
                {
                    words.insert(words.end(), call.Words.begin(), call.Words.end());
                }
            }

            return words;
        }

        std::set<size_t> Refuse{};
        std::vector<Call> Calls{};
    };

    bool Add(_Inout_ UmpBatcher& batch, _In_ uint64_t timestamp, _In_ Message const& message)
    {
        return batch.Add(timestamp, message.data(), static_cast<uint32_t>(message.size()));
    }

    std::vector<uint32_t> Join(_In_ std::initializer_list<Message> messages)
    {
        std::vector<uint32_t> words{};

        for (auto const& message : messages)
        {
            words.insert(words.end(), message.begin(), message.end());
        }

        return words;
    }

    // The sizes of the messages these tests use.
    size_t SizeOf(_In_ uint32_t word0)
    {
        switch (word0 >> 28)
        {
        case 0x1: return 1;
        case 0x3:
        case 0x4: return 2;
        default: return 4;
        }
    }

    // Whether a call holds whole messages only.
    bool HoldsWholeMessages(_In_ Call const& call)
    {
        size_t at{ 0 };

        while (at < call.Words.size())
        {
            at += SizeOf(call.Words[at]);
        }

        return at == call.Words.size();
    }
}

void UmpBatchTests::OneMomentLeavesInOneCall()
{
    FakeSink sink{};
    UmpBatcher batch{ sink, 684 };

    VERIFY_IS_TRUE(Add(batch, 1000, NoteC));
    VERIFY_IS_TRUE(Add(batch, 1000, NoteE));
    VERIFY_IS_TRUE(Add(batch, 1000, NoteG));

    // Nothing leaves until the moment is over.
    VERIFY_ARE_EQUAL(size_t{ 0 }, sink.Calls.size());
    VERIFY_IS_TRUE(batch.HasPending());

    batch.Flush();

    VERIFY_ARE_EQUAL(size_t{ 1 }, sink.Calls.size());
    VERIFY_ARE_EQUAL(uint64_t{ 1000 }, sink.Calls[0].Timestamp);
    VERIFY_IS_TRUE(sink.Calls[0].Words == Join({ NoteC, NoteE, NoteG }));
    VERIFY_IS_FALSE(batch.HasPending());
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, batch.Calls());
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, batch.Sent());
    VERIFY_ARE_EQUAL(uint64_t{ 0 }, batch.Dropped());

    // A flush with nothing waiting makes no call.
    batch.Flush();
    VERIFY_ARE_EQUAL(size_t{ 1 }, sink.Calls.size());
}

void UmpBatchTests::ANewMomentStartsANewCall()
{
    FakeSink sink{};
    UmpBatcher batch{ sink, 684 };

    VERIFY_IS_TRUE(Add(batch, 1000, NoteC));
    VERIFY_IS_TRUE(Add(batch, 1000, NoteE));
    VERIFY_IS_TRUE(Add(batch, 2000, NoteG));

    // The first moment left as soon as the next one began.
    VERIFY_ARE_EQUAL(size_t{ 1 }, sink.Calls.size());

    VERIFY_IS_TRUE(Add(batch, 2000, NoteB));

    // A later message with an earlier time is still a new moment, and keeps its place.
    VERIFY_IS_TRUE(Add(batch, 1000, NoteD));
    batch.Flush();

    VERIFY_ARE_EQUAL(size_t{ 3 }, sink.Calls.size());
    VERIFY_ARE_EQUAL(uint64_t{ 1000 }, sink.Calls[0].Timestamp);
    VERIFY_IS_TRUE(sink.Calls[0].Words == Join({ NoteC, NoteE }));
    VERIFY_ARE_EQUAL(uint64_t{ 2000 }, sink.Calls[1].Timestamp);
    VERIFY_IS_TRUE(sink.Calls[1].Words == Join({ NoteG, NoteB }));
    VERIFY_ARE_EQUAL(uint64_t{ 1000 }, sink.Calls[2].Timestamp);
    VERIFY_IS_TRUE(sink.Calls[2].Words == Join({ NoteD }));
    VERIFY_IS_TRUE(sink.Taken() == Join({ NoteC, NoteE, NoteG, NoteB, NoteD }));
}

void UmpBatchTests::MessagesOfEverySizeStayWhole()
{
    FakeSink sink{};
    UmpBatcher batch{ sink, 4 };

    VERIFY_IS_TRUE(Add(batch, 500, Clock));
    VERIFY_IS_TRUE(Add(batch, 500, NoteC));
    VERIFY_IS_TRUE(Add(batch, 500, Flex));
    VERIFY_IS_TRUE(Add(batch, 500, Clock));
    VERIFY_IS_TRUE(Add(batch, 500, Clock));
    VERIFY_IS_TRUE(Add(batch, 500, NoteE));
    batch.Flush();

    // Four words a call: the flex data message doesn't fit after the first two, so it goes on
    // its own rather than being split.
    VERIFY_ARE_EQUAL(size_t{ 3 }, sink.Calls.size());
    VERIFY_IS_TRUE(sink.Calls[0].Words == Join({ Clock, NoteC }));
    VERIFY_IS_TRUE(sink.Calls[1].Words == Join({ Flex }));
    VERIFY_IS_TRUE(sink.Calls[2].Words == Join({ Clock, Clock, NoteE }));

    for (auto const& call : sink.Calls)
    {
        VERIFY_ARE_EQUAL(uint64_t{ 500 }, call.Timestamp);
        VERIFY_IS_TRUE(HoldsWholeMessages(call));
    }

    VERIFY_ARE_EQUAL(uint64_t{ 6 }, batch.Sent());
}

void UmpBatchTests::ACallNeverGoesOverTheLimit()
{
    FakeSink sink{};
    UmpBatcher batch{ sink, 10 };
    std::vector<uint32_t> expected{};

    for (int i = 0; i < 25; ++i)
    {
        auto const& message = i % 3 == 0 ? Clock : i % 3 == 1 ? NoteC : Flex;
        VERIFY_IS_TRUE(Add(batch, 7000, message));
        expected.insert(expected.end(), message.begin(), message.end());
    }

    batch.Flush();

    VERIFY_IS_TRUE(sink.Calls.size() > 1);

    for (auto const& call : sink.Calls)
    {
        VERIFY_IS_TRUE(call.Words.size() <= 10);
        VERIFY_IS_TRUE(HoldsWholeMessages(call));
        VERIFY_ARE_EQUAL(uint64_t{ 7000 }, call.Timestamp);
    }

    VERIFY_IS_TRUE(sink.Taken() == expected);
    VERIFY_ARE_EQUAL(uint64_t{ 25 }, batch.Sent());
    VERIFY_ARE_EQUAL(static_cast<uint64_t>(sink.Calls.size()), batch.Calls());
}

void UmpBatchTests::TheLimitAlwaysFitsAMessage()
{
    for (uint32_t const limit : { 0u, 1u, 3u })
    {
        FakeSink sink{};
        UmpBatcher batch{ sink, limit };

        VERIFY_ARE_EQUAL(UmpBatcher::LargestMessageWords, batch.MaxWords());
        VERIFY_IS_TRUE(Add(batch, 1, Flex));
        batch.Flush();

        VERIFY_ARE_EQUAL(size_t{ 1 }, sink.Calls.size());
        VERIFY_IS_TRUE(sink.Calls[0].Words == Flex);
    }

    FakeSink sink{};
    UmpBatcher batch{ sink, 684 };
    VERIFY_ARE_EQUAL(684u, batch.MaxWords());
}

void UmpBatchTests::AFailedCallDropsTheRestOfItsMoment()
{
    FakeSink sink{};
    sink.Refuse = { 0 };
    UmpBatcher batch{ sink, 4 };

    VERIFY_IS_TRUE(Add(batch, 1000, NoteC));
    VERIFY_IS_TRUE(Add(batch, 1000, NoteE));

    // The first call, holding C and E, fails, so the rest of the chord would arrive without them.
    VERIFY_IS_FALSE(Add(batch, 1000, NoteG));
    VERIFY_IS_FALSE(Add(batch, 1000, NoteB));
    VERIFY_ARE_EQUAL(size_t{ 1 }, sink.Calls.size());

    // The next moment goes as usual.
    VERIFY_IS_TRUE(Add(batch, 2000, NoteD));
    batch.Flush();

    VERIFY_ARE_EQUAL(size_t{ 2 }, sink.Calls.size());
    VERIFY_IS_FALSE(sink.Calls[0].Taken);
    VERIFY_IS_TRUE(sink.Calls[1].Taken);
    VERIFY_ARE_EQUAL(uint64_t{ 2000 }, sink.Calls[1].Timestamp);
    VERIFY_IS_TRUE(sink.Taken() == Join({ NoteD }));

    VERIFY_ARE_EQUAL(uint64_t{ 2 }, batch.Calls());
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, batch.Sent());
    VERIFY_ARE_EQUAL(uint64_t{ 4 }, batch.Dropped());
}

void UmpBatchTests::AFlushLetsAFailedMomentSendAgain()
{
    FakeSink sink{};
    sink.Refuse = { 0 };
    UmpBatcher batch{ sink, 684 };

    VERIFY_IS_TRUE(Add(batch, 1000, NoteC));
    batch.Flush();
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, batch.Dropped());

    // A send now after a failed one isn't part of the lost chord.
    VERIFY_IS_TRUE(Add(batch, 1000, NoteE));
    batch.Flush();

    VERIFY_ARE_EQUAL(size_t{ 2 }, sink.Calls.size());
    VERIFY_IS_TRUE(sink.Taken() == Join({ NoteE }));
    VERIFY_ARE_EQUAL(uint64_t{ 1 }, batch.Sent());
}

void UmpBatchTests::ASysExMessageThatLostAPacketIsCutShort()
{
    FakeSink sink{};
    sink.Refuse = { 1 };
    UmpBatcher batch{ sink, 684 };

    VERIFY_IS_TRUE(Add(batch, 1, SysEx7Start));
    VERIFY_IS_TRUE(Add(batch, 2, SysEx7Continue));

    // The call with the first continue fails, so the rest of that message is dropped, end and
    // all. Sequencer doesn't make up an end of its own.
    VERIFY_IS_FALSE(Add(batch, 3, SysEx7Continue));
    VERIFY_IS_TRUE(Add(batch, 3, NoteC));
    VERIFY_IS_FALSE(Add(batch, 4, SysEx7End));

    // The next message on the group starts clean.
    VERIFY_IS_TRUE(Add(batch, 5, SysEx7Complete));
    batch.Flush();

    VERIFY_IS_TRUE(sink.Taken() == Join({ SysEx7Start, NoteC, SysEx7Complete }));
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, batch.Sent());
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, batch.Dropped());
}

void UmpBatchTests::OtherSysExStreamsKeepGoing()
{
    {
        FakeSink sink{};
        sink.Refuse = { 0 };
        UmpBatcher batch{ sink, 684 };

        VERIFY_IS_TRUE(Add(batch, 1, SysEx8Start1));
        VERIFY_IS_TRUE(Add(batch, 2, SysEx8Start2));
        VERIFY_IS_FALSE(Add(batch, 3, SysEx8Continue1));
        VERIFY_IS_TRUE(Add(batch, 3, SysEx8Continue2));
        VERIFY_IS_FALSE(Add(batch, 4, SysEx8End1));
        VERIFY_IS_TRUE(Add(batch, 4, SysEx8End2));
        VERIFY_IS_TRUE(Add(batch, 5, SysEx8Start1));
        batch.Flush();

        VERIFY_IS_TRUE(sink.Taken() == Join({ SysEx8Start2, SysEx8Continue2, SysEx8End2, SysEx8Start1 }));
        VERIFY_ARE_EQUAL(uint64_t{ 3 }, batch.Dropped());
    }

    {
        FakeSink sink{};
        sink.Refuse = { 0 };
        UmpBatcher batch{ sink, 684 };

        VERIFY_IS_TRUE(Add(batch, 1, SysEx7Start));
        VERIFY_IS_TRUE(Add(batch, 2, SysEx7StartGroup1));
        VERIFY_IS_FALSE(Add(batch, 3, SysEx7End));
        VERIFY_IS_TRUE(Add(batch, 3, SysEx7EndGroup1));
        batch.Flush();

        VERIFY_IS_TRUE(sink.Taken() == Join({ SysEx7StartGroup1, SysEx7EndGroup1 }));
        VERIFY_ARE_EQUAL(uint64_t{ 2 }, batch.Dropped());
    }
}

void UmpBatchTests::MalformedMessagesAreDropped()
{
    FakeSink sink{};
    UmpBatcher batch{ sink, 684 };
    uint32_t const words[5]{ 0x40903C00, 0xC0000000, 0, 0, 0 };

    VERIFY_IS_FALSE(batch.Add(1, nullptr, 2));
    VERIFY_IS_FALSE(batch.Add(1, words, 0));
    VERIFY_IS_FALSE(batch.Add(1, words, 5));
    batch.Flush();

    VERIFY_IS_FALSE(batch.HasPending());
    VERIFY_ARE_EQUAL(size_t{ 0 }, sink.Calls.size());
    VERIFY_ARE_EQUAL(uint64_t{ 3 }, batch.Dropped());
}
