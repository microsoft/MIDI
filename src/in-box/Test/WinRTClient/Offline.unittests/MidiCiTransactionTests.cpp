// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "MidiCiTransactionTests.h"

#include <string>

#include "MidiCiTransaction.h"

namespace native = ::WindowsMidiServicesCapabilityInquiry;

void MidiCiTransactionTests::TestMidiCiTimeoutWaitExtendsFromCurrentDeadline()
{
    // A request sent at 1000 ms with a 3500 ms timeout is due at 4500 ms. An ACK asking for 20
    // units of 100 ms adds 2000 ms to that deadline, wherever in the wait it arrives.
    uint64_t deadline = native::AddMillisecondsSaturating(1000, 3500);
    VERIFY_ARE_EQUAL(deadline, 4500ull);

    deadline = native::ExtendDeadlineForTimeoutWait(deadline, 20);
    VERIFY_ARE_EQUAL(deadline, 6500ull);

    // A second wait stacks on the first.
    deadline = native::ExtendDeadlineForTimeoutWait(deadline, 1);
    VERIFY_ARE_EQUAL(deadline, 6600ull);

    // Zero asks for nothing more.
    VERIFY_ARE_EQUAL(native::ExtendDeadlineForTimeoutWait(deadline, 0), 6600ull);

    // Only seven bits are on the wire.
    VERIFY_ARE_EQUAL(native::ExtendDeadlineForTimeoutWait(0, 0xFF), 12700ull);
}

void MidiCiTransactionTests::TestMidiCiDeadlineArithmeticSaturates()
{
    VERIFY_ARE_EQUAL(native::AddMillisecondsSaturating(UINT64_MAX - 5, 10), UINT64_MAX);
    VERIFY_ARE_EQUAL(native::ExtendDeadlineForTimeoutWait(UINT64_MAX - 5, 127), UINT64_MAX);
}

void MidiCiTransactionTests::TestMidiCiPropertyNotifyActions()
{
    VERIFY_IS_TRUE(native::PropertyNotifyActionFor(144) == native::PropertyNotifyAction::Stop);
    VERIFY_IS_TRUE(native::PropertyNotifyActionFor(100) == native::PropertyNotifyAction::Extend);
    VERIFY_IS_TRUE(native::PropertyNotifyActionFor(408) == native::PropertyNotifyAction::TimedOut);
    VERIFY_IS_TRUE(native::PropertyNotifyActionFor(200) == native::PropertyNotifyAction::Ignore);
    VERIFY_IS_TRUE(native::PropertyNotifyActionFor(0) == native::PropertyNotifyAction::Ignore);
}

void MidiCiTransactionTests::TestMidiCiChunksInOrderComplete()
{
    native::ChunkSequence sequence{};

    VERIFY_IS_TRUE(sequence.Accept(1, 3, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(sequence.Accept(2, 3, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(sequence.Accept(3, 3, 10, 100) == native::ChunkAcceptance::Complete);
    VERIFY_ARE_EQUAL(sequence.ByteCount, static_cast<size_t>(30));

    // Nothing may follow the last chunk.
    VERIFY_IS_TRUE(sequence.Accept(4, 4, 10, 100) == native::ChunkAcceptance::OutOfSequence);

    // A single chunk is a complete transfer.
    native::ChunkSequence single{};
    VERIFY_IS_TRUE(single.Accept(1, 1, 0, 100) == native::ChunkAcceptance::Complete);

    // The total can be unknown until the last chunk.
    native::ChunkSequence unknown{};
    VERIFY_IS_TRUE(unknown.Accept(1, 0, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(unknown.Accept(2, 0, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(unknown.Accept(3, 3, 10, 100) == native::ChunkAcceptance::Complete);
}

void MidiCiTransactionTests::TestMidiCiChunkCountMayShrinkButNotGrow()
{
    // "1 of 4, then 2 of 2" ends the transfer early, which M2-101-UM allows.
    native::ChunkSequence shrinking{};
    VERIFY_IS_TRUE(shrinking.Accept(1, 4, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(shrinking.Accept(2, 2, 10, 100) == native::ChunkAcceptance::Complete);

    native::ChunkSequence growing{};
    VERIFY_IS_TRUE(growing.Accept(1, 2, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(growing.Accept(2, 5, 10, 100) == native::ChunkAcceptance::OutOfSequence);

    // A total smaller than the chunk's own number can't be right.
    native::ChunkSequence behind{};
    VERIFY_IS_TRUE(behind.Accept(1, 0, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(behind.Accept(2, 1, 10, 100) == native::ChunkAcceptance::OutOfSequence);
}

void MidiCiTransactionTests::TestMidiCiChunkGapOrRepeatIsOutOfSequence()
{
    native::ChunkSequence gap{};
    VERIFY_IS_TRUE(gap.Accept(1, 3, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(gap.Accept(3, 3, 10, 100) == native::ChunkAcceptance::OutOfSequence);

    // Once out of order, the transfer stays finished.
    VERIFY_IS_TRUE(gap.Accept(2, 3, 10, 100) == native::ChunkAcceptance::OutOfSequence);

    native::ChunkSequence repeat{};
    VERIFY_IS_TRUE(repeat.Accept(1, 3, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(repeat.Accept(1, 3, 10, 100) == native::ChunkAcceptance::OutOfSequence);

    native::ChunkSequence late{};
    VERIFY_IS_TRUE(late.Accept(2, 2, 10, 100) == native::ChunkAcceptance::OutOfSequence);
}

void MidiCiTransactionTests::TestMidiCiChunkZeroIsIncomplete()
{
    native::ChunkSequence first{};
    VERIFY_IS_TRUE(first.Accept(0, 0, 10, 100) == native::ChunkAcceptance::Incomplete);

    native::ChunkSequence later{};
    VERIFY_IS_TRUE(later.Accept(1, 3, 10, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(later.Accept(0, 3, 10, 100) == native::ChunkAcceptance::Incomplete);
    VERIFY_ARE_EQUAL(later.ByteCount, static_cast<size_t>(20));
    VERIFY_IS_TRUE(later.IsFinished);
}

void MidiCiTransactionTests::TestMidiCiChunkTransferSizeIsBounded()
{
    native::ChunkSequence sequence{};
    VERIFY_IS_TRUE(sequence.Accept(1, 0, 60, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(sequence.Accept(2, 0, 41, 100) == native::ChunkAcceptance::TooLarge);

    native::ChunkSequence exact{};
    VERIFY_IS_TRUE(exact.Accept(1, 0, 60, 100) == native::ChunkAcceptance::More);
    VERIFY_IS_TRUE(exact.Accept(2, 2, 40, 100) == native::ChunkAcceptance::Complete);

    native::ChunkSequence huge{};
    VERIFY_IS_TRUE(huge.Accept(1, 1, SIZE_MAX, 100) == native::ChunkAcceptance::TooLarge);
}

void MidiCiTransactionTests::TestMidiCiAcknowledgmentMatching()
{
    // Request ID 0 is a real ID and has to match exactly.
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x34, true, 0, true, 0x34, 0) == native::AcknowledgmentMatch::Yes);
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x34, true, 0, true, 0x34, 1) == native::AcknowledgmentMatch::No);
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x34, true, 5, true, 0x34, 0) == native::AcknowledgmentMatch::No);

    // The original Sub-ID#2 has to match for every kind of transaction.
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x34, true, 5, true, 0x36, 5) == native::AcknowledgmentMatch::No);
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x20, false, 0, true, 0x20, 9) == native::AcknowledgmentMatch::Yes);
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x20, false, 0, true, 0x30, 0) == native::AcknowledgmentMatch::No);

    // A NAK with no fields can't be matched by its content.
    VERIFY_IS_TRUE(native::MatchAcknowledgment(0x34, true, 5, false, 0, 0) == native::AcknowledgmentMatch::Unidentified);
}

void MidiCiTransactionTests::TestMidiCiRequestIdPoolUsesAllIdsOnce()
{
    native::RequestIdPool pool{};
    bool seen[128]{};

    for (uint32_t i = 0; i < 128; i++)
    {
        uint8_t id{ 0xFF };
        VERIFY_IS_TRUE(pool.TryAllocate(id));
        VERIFY_IS_TRUE(id < 128);
        VERIFY_IS_FALSE(seen[id]);
        seen[id] = true;
    }

    VERIFY_IS_TRUE(seen[0]);
    VERIFY_ARE_EQUAL(pool.InUseCount(), 128u);

    uint8_t none{ 0xFF };
    VERIFY_IS_FALSE(pool.TryAllocate(none));

    pool.Release(17);
    VERIFY_IS_FALSE(pool.IsInUse(17));

    uint8_t again{ 0xFF };
    VERIFY_IS_TRUE(pool.TryAllocate(again));
    VERIFY_ARE_EQUAL(again, static_cast<uint8_t>(17));
}

void MidiCiTransactionTests::TestMidiCiAssignedSubscribeIdValidation()
{
    std::wstring const valid{ L"sub-1" };
    VERIFY_IS_TRUE(native::IsUsableAssignedSubscribeId(valid.data(), valid.size()));

    VERIFY_IS_FALSE(native::IsUsableAssignedSubscribeId(nullptr, 0));
    VERIFY_IS_FALSE(native::IsUsableAssignedSubscribeId(L"", 0));

    std::wstring const space{ L"a b" };
    VERIFY_IS_FALSE(native::IsUsableAssignedSubscribeId(space.data(), space.size()));

    std::wstring const control{ L"a\tb" };
    VERIFY_IS_FALSE(native::IsUsableAssignedSubscribeId(control.data(), control.size()));

    std::wstring const accented{ L"caf\u00e9" };
    VERIFY_IS_FALSE(native::IsUsableAssignedSubscribeId(accented.data(), accented.size()));

    std::wstring const longest(native::AcceptedSubscribeIdMaximumLength, L'x');
    VERIFY_IS_TRUE(native::IsUsableAssignedSubscribeId(longest.data(), longest.size()));

    std::wstring const tooLong(native::AcceptedSubscribeIdMaximumLength + 1, L'x');
    VERIFY_IS_FALSE(native::IsUsableAssignedSubscribeId(tooLong.data(), tooLong.size()));
}

void MidiCiTransactionTests::TestMidiCiGeneratedSubscribeIds()
{
    wchar_t buffer[native::GeneratedSubscribeIdMaximumLength + 1]{};

    VERIFY_ARE_EQUAL(native::FormatSubscribeId(1, buffer, _countof(buffer)), static_cast<size_t>(2));
    VERIFY_ARE_EQUAL(std::wstring{ buffer }, std::wstring{ L"s1" });

    VERIFY_ARE_EQUAL(native::FormatSubscribeId(0, buffer, _countof(buffer)), static_cast<size_t>(2));
    VERIFY_ARE_EQUAL(std::wstring{ buffer }, std::wstring{ L"s0" });

    VERIFY_ARE_EQUAL(native::FormatSubscribeId(36, buffer, _countof(buffer)), static_cast<size_t>(3));
    VERIFY_ARE_EQUAL(std::wstring{ buffer }, std::wstring{ L"s10" });

    auto const length = native::FormatSubscribeId(UINT32_MAX, buffer, _countof(buffer));
    VERIFY_IS_TRUE(length <= native::GeneratedSubscribeIdMaximumLength);
    VERIFY_ARE_EQUAL(std::wstring{ buffer }, std::wstring{ L"s1z141z3" });

    for (size_t i = 0; i < length; i++)
    {
        VERIFY_IS_TRUE(native::IsGeneratedSubscribeIdCharacter(buffer[i]));
    }

    wchar_t tiny[4]{};
    VERIFY_ARE_EQUAL(native::FormatSubscribeId(1, tiny, _countof(tiny)), static_cast<size_t>(0));
}

void MidiCiTransactionTests::TestMidiCiPropertySetTimeoutWaitSchedule()
{
    // The final chunk arrived at 5000 ms. Timeout Wait goes out at 1, 11 and 21 seconds.
    uint64_t const start = 5000;

    VERIFY_ARE_EQUAL(native::PropertySetNextTimeoutWait(start, 0), 6000ull);
    VERIFY_ARE_EQUAL(native::PropertySetNextTimeoutWait(start, 1), 16000ull);
    VERIFY_ARE_EQUAL(native::PropertySetNextTimeoutWait(start, 2), 26000ull);
    VERIFY_ARE_EQUAL(native::PropertySetNextTimeoutWait(start, 3), UINT64_MAX);

    // With no extension, or before the first one is sent, the decision has 2 seconds.
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, false, 0), 7000ull);
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, false, 3), 7000ull);
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, true, 0), 7000ull);

    // Each sent extension adds 10 seconds, and the decision ends at 30 seconds whatever happens.
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, true, 1), 17000ull);
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, true, 2), 27000ull);
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, true, 3), 35000ull);
    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(start, true, 9), 35000ull);

    // A failed send at 1 second buys nothing: the next attempt would be at 11 seconds, which is
    // after the unextended deadline.
    VERIFY_IS_TRUE(native::PropertySetNextTimeoutWait(start, 1) > native::PropertySetDecisionDeadline(start, true, 0));

    VERIFY_ARE_EQUAL(native::PropertySetDecisionDeadline(UINT64_MAX - 5, true, 2), UINT64_MAX);
}

void MidiCiTransactionTests::TestMidiCiPropertySetTimeoutWaitPolicy()
{
    using policy = native::PropertySetTimeoutWaitPolicy;

    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x02, false, false, 0) == policy::Allowed);
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x03, false, false, 0) == policy::Allowed);
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x02, false, true, 0x02) == policy::Allowed);
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x01, false, false, 0) == policy::NotAllowed);
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x01, false, true, 0x01) == policy::NotAllowed);

    // The Set disagrees with what the same peer said in Discovery.
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x02, false, true, 0x01) == policy::NotAllowed);

    // Not a usable Set: no format, reserved bits, or a format change between chunks.
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x00, false, false, 0) == policy::Invalid);
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x12, false, false, 0) == policy::Invalid);
    VERIFY_IS_TRUE(native::PropertySetTimeoutWaitPolicyFor(0x02, true, true, 0x02) == policy::Invalid);
}

namespace
{
    struct SetProposal
    {
        int32_t Status;
        bool Apply;
    };

    // Runs proposals in order and returns what each call returned.
    std::wstring RunSetProposals(
        _In_ native::PropertySetDecision& decision,
        _In_ std::initializer_list<SetProposal> const proposals)
    {
        std::wstring results{};

        for (auto const& proposal : proposals)
        {
            auto const result = decision.Propose(proposal.Status, proposal.Apply, true, true);
            results += (result == native::PropertySetProposalResult::Selected) ? L'T' : L'F';
        }

        return results;
    }
}

void MidiCiTransactionTests::TestMidiCiPropertySetDecisionTable()
{
    using refusal = native::PropertySetSdkRefusal;

    struct Row
    {
        std::initializer_list<SetProposal> Proposals;
        wchar_t const* Returns;
        int32_t Status;
        bool Apply;
        refusal Refusal;
    };

    // The rows of the decision table, in order.
    Row const rows[] =
    {
        { { { 200, true }, { 200, false } }, L"TF", 500, false, refusal::ConflictingResponses },
        { { { 200, false }, { 200, true } }, L"TF", 500, false, refusal::ConflictingResponses },
        { { { 200, true }, { 200, true } }, L"TF", 200, true, refusal::None },
        { { { 200, false }, { 200, false } }, L"TF", 200, false, refusal::None },
        { { { 200, true }, { 201, false } }, L"TT", 201, false, refusal::None },
        { { { 201, false }, { 200, true } }, L"TF", 201, false, refusal::None },
        { { { 200, true }, { 201, false }, { 200, false } }, L"TTF", 500, false, refusal::ConflictingResponses },
        { { { 201, false }, { 200, false }, { 200, true } }, L"TFF", 500, false, refusal::ConflictingResponses },
        { { { 200, true }, { 405, false }, { 200, false } }, L"TTF", 405, false, refusal::None },
    };

    for (auto const& row : rows)
    {
        native::PropertySetDecision decision{};

        VERIFY_ARE_EQUAL(RunSetProposals(decision, row.Proposals), std::wstring{ row.Returns });
        VERIFY_IS_TRUE(decision.HasSelection);
        VERIFY_ARE_EQUAL(decision.Status, row.Status);
        VERIFY_ARE_EQUAL(decision.Apply, row.Apply);
        VERIFY_IS_TRUE(decision.SdkRefusal == row.Refusal);
    }

    // The first refusal keeps its place. A second refusal and a failing handler don't replace it.
    {
        native::PropertySetDecision decision{};
        VERIFY_ARE_EQUAL(RunSetProposals(decision, { { 403, false }, { 400, false } }), std::wstring{ L"TF" });
        decision.RecordHandlerFailure();
        VERIFY_ARE_EQUAL(decision.Status, 403);
        VERIFY_IS_TRUE(decision.SdkRefusal == refusal::None);
    }

    // A handler that fails before any refusal gives 500, which then can't be replaced.
    {
        native::PropertySetDecision decision{};
        VERIFY_ARE_EQUAL(RunSetProposals(decision, { { 200, true } }), std::wstring{ L"T" });
        decision.RecordHandlerFailure();
        VERIFY_ARE_EQUAL(decision.Status, 500);
        VERIFY_IS_TRUE(decision.SdkRefusal == refusal::HandlerFailed);
        VERIFY_ARE_EQUAL(RunSetProposals(decision, { { 405, false } }), std::wstring{ L"F" });
        VERIFY_ARE_EQUAL(decision.Status, 500);
    }

    // Nothing is accepted once the decision is closed.
    {
        native::PropertySetDecision decision{};
        decision.Closed = true;
        VERIFY_IS_TRUE(decision.Propose(200, false, true, true) == native::PropertySetProposalResult::Closed);
        VERIFY_IS_FALSE(decision.HasSelection);
    }
}

void MidiCiTransactionTests::TestMidiCiPropertySetDecisionValidation()
{
    using result = native::PropertySetProposalResult;
    using refusal = native::PropertySetSdkRefusal;

    struct Case
    {
        int32_t Status;
        bool Apply;
        bool MessageIsValid;
        bool ResourceCanBeApplied;
    };

    Case const invalid[] =
    {
        { 201, true, true, true },      // only 200 can apply
        { 405, true, true, true },
        { 200, true, true, false },     // nothing in the store to apply to
        { 200, false, false, true },    // the message can't be sent
        { 342, false, true, true },     // not a status an app chooses
        { 341, false, true, true },
        { 0, false, true, true },
        { 999, false, true, true },
    };

    for (auto const& entry : invalid)
    {
        native::PropertySetDecision decision{};
        VERIFY_IS_TRUE(decision.Propose(entry.Status, entry.Apply, entry.MessageIsValid, entry.ResourceCanBeApplied) == result::Invalid);
        VERIFY_ARE_EQUAL(decision.Status, 500);
        VERIFY_IS_FALSE(decision.Apply);
        VERIFY_IS_TRUE(decision.SdkRefusal == refusal::InvalidResponse);

        // The 500 is a refusal, so it's final.
        VERIFY_IS_TRUE(decision.Propose(200, false, true, true) == result::Closed);
    }

    int32_t const valid[] = { 200, 201, 400, 403, 404, 405, 413, 415, 500 };

    for (auto const status : valid)
    {
        native::PropertySetDecision decision{};
        VERIFY_IS_TRUE(decision.Propose(status, false, true, false) == result::Selected);
        VERIFY_ARE_EQUAL(decision.Status, status);
        VERIFY_IS_TRUE(decision.SdkRefusal == refusal::None);
    }
}
void MidiCiTransactionTests::TestMidiCiOutgoingTransferStops()
{
    constexpr uint32_t peer{ 0x0123456 };
    constexpr uint32_t otherPeer{ 0x0654321 };
    constexpr uint8_t get{ 0x34 };
    constexpr uint8_t subscription{ 0x38 };

    native::OutgoingTransferStops stops{};

    auto const first = stops.Register(peer, get, 5);
    VERIFY_IS_TRUE(stops.IsLive(peer, get, 5, first));
    VERIFY_ARE_EQUAL(stops.Count(), size_t{ 1 });

    // Another MUID, Request ID or message type names a different transfer.
    VERIFY_IS_FALSE(stops.Stop(otherPeer, get, 5));
    VERIFY_IS_FALSE(stops.Stop(peer, get, 6));
    VERIFY_IS_FALSE(stops.Stop(peer, subscription, 5));
    VERIFY_IS_TRUE(stops.IsLive(peer, get, 5, first));

    // A match stops it, and a second stop finds nothing.
    VERIFY_IS_TRUE(stops.Stop(peer, get, 5));
    VERIFY_IS_FALSE(stops.IsLive(peer, get, 5, first));
    VERIFY_IS_FALSE(stops.Stop(peer, get, 5));

    // A new transfer with the same key replaces the old one, which reads as stopped. The old
    // sender's removal leaves the new entry alone.
    auto const older = stops.Register(peer, get, 7);
    auto const newer = stops.Register(peer, get, 7);
    VERIFY_ARE_NOT_EQUAL(older, newer);
    VERIFY_IS_FALSE(stops.IsLive(peer, get, 7, older));
    VERIFY_IS_TRUE(stops.IsLive(peer, get, 7, newer));

    stops.Remove(peer, get, 7, older);
    VERIFY_IS_TRUE(stops.IsLive(peer, get, 7, newer));

    stops.Remove(peer, get, 7, newer);
    VERIFY_IS_FALSE(stops.IsLive(peer, get, 7, newer));
    VERIFY_ARE_EQUAL(stops.Count(), size_t{ 0 });

    // Only seven bits of a Request ID are on the wire.
    auto const masked = stops.Register(peer, subscription, 0x85);
    VERIFY_IS_TRUE(stops.IsLive(peer, subscription, 0x05, masked));

    stops.Register(otherPeer, get, 1);
    VERIFY_ARE_EQUAL(stops.Count(), size_t{ 2 });

    stops.StopAll();
    VERIFY_ARE_EQUAL(stops.Count(), size_t{ 0 });
    VERIFY_IS_FALSE(stops.IsLive(peer, subscription, 0x05, masked));
}

void MidiCiTransactionTests::TestMidiCiStalledTransferExpiry()
{
    // The wait is measured from the last chunk, and a transfer is stalled only once it's over.
    VERIFY_IS_FALSE(native::IsStalledTransfer(1000, 1000, 3000));
    VERIFY_IS_FALSE(native::IsStalledTransfer(1000, 4000, 3000));
    VERIFY_IS_TRUE(native::IsStalledTransfer(1000, 4001, 3000));

    // A clock reading from before the last chunk is never stalled.
    VERIFY_IS_FALSE(native::IsStalledTransfer(5000, 1000, 3000));

    VERIFY_IS_TRUE(native::IsStalledTransfer(0, UINT64_MAX, 3000));
}
