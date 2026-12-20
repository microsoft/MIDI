// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

#include <map>

#include "MidiCiMessage.h"

// The rules a MIDI-CI transaction follows while it waits: deadlines and the extensions a device
// can ask for, the order Property Exchange chunks must arrive in, which acknowledgment belongs to
// which request, and the identifiers a request or a subscription can use. Nothing here reads a
// clock, and only the table of outgoing transfers allocates. Times are milliseconds on a monotonic
// clock that the caller supplies, so the same rules can be checked with made-up times.

namespace WindowsMidiServicesCapabilityInquiry
{
    // M2-101-UM section 5.10: an ACK with this status code asks the receiver to wait longer.
    inline constexpr uint8_t AcknowledgmentStatusTimeoutWait{ 0x10 };

    // Status Data on a Timeout Wait counts units of 100 milliseconds.
    inline constexpr uint64_t TimeoutWaitUnitMilliseconds{ 100 };

    // M2-101-UM NAK status codes that end a Property Exchange transaction. Message Malformed (0x41)
    // is NakStatusMessageMalformed in MidiCiMessage.h.
    inline constexpr uint8_t NakStatusTerminateInquiry{ 0x20 };
    inline constexpr uint8_t NakStatusChunksOutOfSequence{ 0x21 };
    inline constexpr uint8_t NakStatusHalfDuplex{ 0x42 };

    // A Property Exchange reply status that means the data ended before it was complete.
    inline constexpr int32_t PropertyStatusIncompleteData{ 342 };

    // The most Property Data one transfer may hold before the receiver gives up on it.
    inline constexpr size_t MaximumPropertyTransferByteCount{ 4 * 1024 * 1024 };

    inline uint64_t AddMillisecondsSaturating(
        _In_ uint64_t const value,
        _In_ uint64_t const milliseconds
    ) noexcept
    {
        return (UINT64_MAX - value < milliseconds) ? UINT64_MAX : value + milliseconds;
    }

    // The new deadline after a Timeout Wait. The extension adds to the deadline that was already
    // set, not to the time the ACK arrived, so a device asking early doesn't lose time by it.
    inline uint64_t ExtendDeadlineForTimeoutWait(
        _In_ uint64_t const currentDeadline,
        _In_ uint8_t const statusData
    ) noexcept
    {
        return AddMillisecondsSaturating(
            currentDeadline,
            static_cast<uint64_t>(statusData & 0x7F) * TimeoutWaitUnitMilliseconds);
    }

    // What a legacy Property Exchange Notify (Sub-ID#2 0x3F) does to the transaction it names.
    // These are not subscription "notify" commands.
    enum class PropertyNotifyAction
    {
        Ignore,

        // 144: the device stopped the transaction.
        Stop,

        // 100: the device is still working. It gives no duration, so the wait gets one more
        // configured interval.
        Extend,

        // 408: the device says the transaction timed out.
        TimedOut,
    };

    inline PropertyNotifyAction PropertyNotifyActionFor(_In_ int64_t const status) noexcept
    {
        switch (status)
        {
        case 144:
            return PropertyNotifyAction::Stop;
        case 100:
            return PropertyNotifyAction::Extend;
        case 408:
            return PropertyNotifyAction::TimedOut;
        default:
            return PropertyNotifyAction::Ignore;
        }
    }

    enum class ChunkAcceptance
    {
        // The chunk is the next one. More are coming.
        More,

        // The chunk is the next one, and the last.
        Complete,

        // Chunk number 0: the sender stopped and doesn't know whether what it sent is usable.
        // Not an ordering error, so it doesn't earn NAK 0x21.
        Incomplete,

        // A gap, a repeat, an inconsistent total, or anything after the end.
        OutOfSequence,

        // The transfer would hold more than the receiver allows.
        TooLarge,
    };

    // One Property Exchange transfer, checked chunk by chunk as it arrives (M2-101-UM section 8.3).
    // The total may be 0 (unknown) until the last chunk, and may shrink when the sender decides a
    // shorter set is enough, but it can't grow once given.
    struct ChunkSequence
    {
        uint16_t ChunksAccepted{ 0 };
        uint16_t DeclaredCount{ 0 };
        size_t ByteCount{ 0 };
        bool IsFinished{ false };

        ChunkAcceptance Accept(
            _In_ uint16_t const thisChunk,
            _In_ uint16_t const chunkCount,
            _In_ size_t const byteCount,
            _In_ size_t const maximumByteCount
        ) noexcept
        {
            if (IsFinished)
            {
                return ChunkAcceptance::OutOfSequence;
            }

            if (ByteCount > maximumByteCount || byteCount > maximumByteCount - ByteCount)
            {
                IsFinished = true;
                return ChunkAcceptance::TooLarge;
            }

            // Checked before the sequence, because 0 is never the next number.
            if (thisChunk == 0)
            {
                ByteCount += byteCount;
                IsFinished = true;
                return ChunkAcceptance::Incomplete;
            }

            if (static_cast<uint32_t>(thisChunk) != static_cast<uint32_t>(ChunksAccepted) + 1)
            {
                IsFinished = true;
                return ChunkAcceptance::OutOfSequence;
            }

            if (chunkCount != 0)
            {
                if (chunkCount < thisChunk || (DeclaredCount != 0 && chunkCount > DeclaredCount))
                {
                    IsFinished = true;
                    return ChunkAcceptance::OutOfSequence;
                }

                DeclaredCount = chunkCount;
            }

            ChunksAccepted = thisChunk;
            ByteCount += byteCount;

            if (chunkCount != 0 && thisChunk == chunkCount)
            {
                IsFinished = true;
                return ChunkAcceptance::Complete;
            }

            return ChunkAcceptance::More;
        }
    };

    enum class AcknowledgmentMatch
    {
        No,
        Yes,

        // A version 1 NAK with no fields says nothing about what it answers. It can end only a
        // transaction that is the only one it could be for.
        Unidentified,
    };

    // Whether an ACK or NAK from the right device belongs to a transaction. The original Sub-ID#2
    // has to match for every kind of transaction. Only a Property Exchange transaction has a
    // Request ID, which the ACK or NAK carries in the first Status Details byte. Zero is a valid ID.
    inline AcknowledgmentMatch MatchAcknowledgment(
        _In_ uint8_t const transactionType,
        _In_ bool const transactionHasRequestId,
        _In_ uint8_t const transactionRequestId,
        _In_ bool const hasFields,
        _In_ uint8_t const originalType,
        _In_ uint8_t const firstStatusDetail
    ) noexcept
    {
        if (!hasFields)
        {
            return AcknowledgmentMatch::Unidentified;
        }

        if ((originalType & 0x7F) != (transactionType & 0x7F))
        {
            return AcknowledgmentMatch::No;
        }

        if (transactionHasRequestId && (firstStatusDetail & 0x7F) != (transactionRequestId & 0x7F))
        {
            return AcknowledgmentMatch::No;
        }

        return AcknowledgmentMatch::Yes;
    }

    // Property Exchange Request IDs for one pair of MUIDs in one direction (M2-101-UM section 8.4).
    // All 128 seven bit values are usable, including 0. An ID stays taken until it is released, so
    // a live ID is never handed out twice.
    struct RequestIdPool
    {
        uint64_t InUse[2]{ 0, 0 };
        uint8_t Next{ 1 };

        bool IsInUse(_In_ uint8_t const id) const noexcept
        {
            auto const value = id & 0x7F;
            return (InUse[value >> 6] & (1ull << (value & 0x3F))) != 0;
        }

        bool TryAllocate(_Out_ uint8_t& id) noexcept
        {
            id = 0;

            for (uint32_t i = 0; i < 128; i++)
            {
                auto const candidate = static_cast<uint8_t>((Next + i) & 0x7F);

                if (!IsInUse(candidate))
                {
                    InUse[candidate >> 6] |= (1ull << (candidate & 0x3F));
                    Next = static_cast<uint8_t>((candidate + 1) & 0x7F);
                    id = candidate;
                    return true;
                }
            }

            return false;
        }

        void Release(_In_ uint8_t const id) noexcept
        {
            auto const value = id & 0x7F;
            InUse[value >> 6] &= ~(1ull << (value & 0x3F));
        }

        uint32_t InUseCount() const noexcept
        {
            uint32_t count{ 0 };

            for (uint32_t i = 0; i < 128; i++)
            {
                count += IsInUse(static_cast<uint8_t>(i)) ? 1 : 0;
            }

            return count;
        }
    };

    // Replies and subscription updates a responder sends a chunk at a time, so the other side can
    // end one part way (M2-103-UM sections 12.1.2, 12.1.3, 12.2.3 and 12.2.4). Each is keyed by
    // the peer's MUID, the message type of the inquiry it answers or is, and its Request ID. A
    // sender registers before its first chunk and checks it is still live before each chunk. The
    // caller provides the locking.
    class OutgoingTransferStops
    {
    public:
        // Starts tracking a transfer and returns the generation its sender checks. A transfer
        // already registered with the same key is stopped, because the new one replaces it.
        uint64_t Register(
            _In_ uint32_t const muid,
            _In_ uint8_t const messageType,
            _In_ uint8_t const requestId)
        {
            auto const generation = m_nextGeneration++;
            m_live.insert_or_assign(Key(muid, messageType, requestId), generation);
            return generation;
        }

        bool IsLive(
            _In_ uint32_t const muid,
            _In_ uint8_t const messageType,
            _In_ uint8_t const requestId,
            _In_ uint64_t const generation) const noexcept
        {
            auto const entry = m_live.find(Key(muid, messageType, requestId));
            return entry != m_live.end() && entry->second == generation;
        }

        // Returns true when a transfer with this key was being sent.
        bool Stop(
            _In_ uint32_t const muid,
            _In_ uint8_t const messageType,
            _In_ uint8_t const requestId) noexcept
        {
            return m_live.erase(Key(muid, messageType, requestId)) > 0;
        }

        // A sender that finishes removes its own entry, and never one that replaced it.
        void Remove(
            _In_ uint32_t const muid,
            _In_ uint8_t const messageType,
            _In_ uint8_t const requestId,
            _In_ uint64_t const generation) noexcept
        {
            auto const entry = m_live.find(Key(muid, messageType, requestId));

            if (entry != m_live.end() && entry->second == generation)
            {
                m_live.erase(entry);
            }
        }

        void StopAll() noexcept
        {
            m_live.clear();
        }

        size_t Count() const noexcept
        {
            return m_live.size();
        }

    private:
        static uint64_t Key(
            _In_ uint32_t const muid,
            _In_ uint8_t const messageType,
            _In_ uint8_t const requestId) noexcept
        {
            return (static_cast<uint64_t>(muid & 0x0FFFFFFF) << 16) |
                (static_cast<uint64_t>(messageType) << 8) |
                (requestId & 0x7F);
        }

        std::map<uint64_t, uint64_t> m_live{};
        uint64_t m_nextGeneration{ 1 };
    };

    // True when a transfer whose last chunk arrived at lastChunkAt has waited longer than
    // waitMilliseconds for its next one. A time from before lastChunkAt is not stalled.
    inline bool IsStalledTransfer(
        _In_ uint64_t const lastChunkAt,
        _In_ uint64_t const now,
        _In_ uint64_t const waitMilliseconds) noexcept
    {
        return now >= lastChunkAt && now - lastChunkAt > waitMilliseconds;
    }

    // M2-103-UM Table 15: the receiver can't take another request now.
    inline constexpr int32_t PropertyStatusTooManyRequests{ 343 };

    // M2-103-UM Table 39 allows a subscribeId of up to 8 characters. IDs this SDK makes use only
    // a-z, 0-9 and _. Longer IDs from other devices are still accepted, up to a bound.
    inline constexpr size_t GeneratedSubscribeIdMaximumLength{ 8 };
    inline constexpr size_t AcceptedSubscribeIdMaximumLength{ 64 };

    inline bool IsGeneratedSubscribeIdCharacter(_In_ wchar_t const character) noexcept
    {
        return (character >= L'a' && character <= L'z') ||
            (character >= L'0' && character <= L'9') ||
            character == L'_';
    }

    // An ID a device assigned, usable for matching its updates: printable ASCII with no spaces,
    // and not empty.
    inline bool IsUsableAssignedSubscribeId(
        _In_reads_(length) wchar_t const* const text,
        _In_ size_t const length
    ) noexcept
    {
        if (text == nullptr || length == 0 || length > AcceptedSubscribeIdMaximumLength)
        {
            return false;
        }

        for (size_t i = 0; i < length; i++)
        {
            if (text[i] < 0x21 || text[i] > 0x7E)
            {
                return false;
            }
        }

        return true;
    }

    // "s" followed by the value in base 36, which is at most 8 characters for any 32 bit value.
    // Returns the length written, not counting the terminating null, or 0 if the buffer is too small.
    inline size_t FormatSubscribeId(
        _In_ uint32_t const value,
        _Out_writes_(capacity) wchar_t* const buffer,
        _In_ size_t const capacity
    ) noexcept
    {
        if (buffer == nullptr || capacity < GeneratedSubscribeIdMaximumLength + 1)
        {
            return 0;
        }

        wchar_t digits[8]{};
        size_t digitCount{ 0 };
        uint32_t remaining{ value };

        do
        {
            auto const digit = static_cast<wchar_t>(remaining % 36);
            digits[digitCount++] = digit < 10 ? static_cast<wchar_t>(L'0' + digit) : static_cast<wchar_t>(L'a' + digit - 10);
            remaining /= 36;
        } while (remaining != 0 && digitCount < 7);

        size_t length{ 0 };

        buffer[length++] = L's';

        while (digitCount > 0)
        {
            buffer[length++] = digits[--digitCount];
        }

        buffer[length] = L'\0';

        return length;
    }

    // A Property Exchange Set the responder decides on (M2-103-UM section 12.2, and the SDK budget
    // for an app's decision). Every time is milliseconds after the final chunk of the request.
    inline constexpr uint64_t PropertySetDecisionMilliseconds{ 2000 };
    inline constexpr uint64_t PropertySetFirstTimeoutWaitMilliseconds{ 1000 };
    inline constexpr uint64_t PropertySetTimeoutWaitIntervalMilliseconds{ 10000 };
    inline constexpr uint32_t PropertySetTimeoutWaitMaximumCount{ 3 };
    inline constexpr uint64_t PropertySetCutoffMilliseconds{ 30000 };

    // Status Data on each Timeout Wait the responder sends: 100 units of 100 ms.
    inline constexpr uint8_t PropertySetTimeoutWaitUnits{ 0x64 };

    // A Property Exchange reply status that means the responder ran out of time.
    inline constexpr int32_t PropertyStatusTimeout{ 341 };

    // When the next Timeout Wait for a pending Set is due, after attemptedCount earlier attempts.
    // UINT64_MAX once every extension has been tried.
    inline uint64_t PropertySetNextTimeoutWait(
        _In_ uint64_t const start,
        _In_ uint32_t const attemptedCount
    ) noexcept
    {
        if (attemptedCount >= PropertySetTimeoutWaitMaximumCount)
        {
            return UINT64_MAX;
        }

        return AddMillisecondsSaturating(start,
            PropertySetFirstTimeoutWaitMilliseconds + PropertySetTimeoutWaitIntervalMilliseconds * attemptedCount);
    }

    // When the decision on a pending Set ends. Only a Timeout Wait that was actually sent buys
    // time, and never past the cutoff.
    inline uint64_t PropertySetDecisionDeadline(
        _In_ uint64_t const start,
        _In_ bool const timeoutWaitAllowed,
        _In_ uint32_t const sentTimeoutWaitCount
    ) noexcept
    {
        if (!timeoutWaitAllowed || sentTimeoutWaitCount == 0)
        {
            return AddMillisecondsSaturating(start, PropertySetDecisionMilliseconds);
        }

        auto const count = sentTimeoutWaitCount < PropertySetTimeoutWaitMaximumCount ? sentTimeoutWaitCount : PropertySetTimeoutWaitMaximumCount;
        auto const extended = PropertySetDecisionMilliseconds + PropertySetTimeoutWaitIntervalMilliseconds * count;

        return AddMillisecondsSaturating(start, extended < PropertySetCutoffMilliseconds ? extended : PropertySetCutoffMilliseconds);
    }

    enum class PropertySetTimeoutWaitPolicy
    {
        // Not a usable Set. Don't hand it to the app.
        Invalid,

        // Decide within the 2 second budget.
        NotAllowed,

        // Send Timeout Wait while the decision is pending.
        Allowed,
    };

    // Whether a peer understands Timeout Wait, from the message format of its Set. A cached
    // Discovery format from the same peer MUID that disagrees with the Set means nothing is known.
    inline PropertySetTimeoutWaitPolicy PropertySetTimeoutWaitPolicyFor(
        _In_ uint8_t const setFormat,
        _In_ bool const formatChangedBetweenChunks,
        _In_ bool const hasDiscoveryFormat,
        _In_ uint8_t const discoveryFormat
    ) noexcept
    {
        if (setFormat == 0 || VersionFormatHasReservedBits(setFormat) || formatChangedBetweenChunks)
        {
            return PropertySetTimeoutWaitPolicy::Invalid;
        }

        if (hasDiscoveryFormat && discoveryFormat != setFormat)
        {
            return PropertySetTimeoutWaitPolicy::NotAllowed;
        }

        if (setFormat >= MessageVersion12)
        {
            return PropertySetTimeoutWaitPolicy::Allowed;
        }

        return PropertySetTimeoutWaitPolicy::NotAllowed;
    }

    // The reply statuses an app may choose for a Set.
    inline bool IsPropertySetResponseStatus(_In_ int32_t const status) noexcept
    {
        switch (status)
        {
        case 200: case 201:
        case 400: case 403: case 404: case 405: case 413: case 415:
        case 500:
            return true;
        default:
            return false;
        }
    }

    enum class PropertySetProposalResult
    {
        // This proposal is now the reply.
        Selected,

        // A duplicate, or lower priority than the reply already chosen.
        NotSelected,

        // The proposal isn't valid. The reply is now 500.
        Invalid,

        // The proposal disagrees with an earlier 200 about who applies the value. The reply is now 500.
        Conflict,

        // The decision is over, or a refusal already won.
        Closed,
    };

    // Why the SDK itself chose 500.
    enum class PropertySetSdkRefusal
    {
        None,
        InvalidResponse,
        ConflictingResponses,
        HandlerFailed,
    };

    // Combines the answers every handler gives to one Set. The first refusal is final. Two 200
    // answers that disagree about applying the value give 500, even with a 201 between them.
    // Otherwise 201 beats 200, and for equal answers the first one stands.
    struct PropertySetDecision
    {
        bool Closed{ false };
        bool HasSelection{ false };
        int32_t Status{ 0 };
        bool Apply{ false };
        PropertySetSdkRefusal SdkRefusal{ PropertySetSdkRefusal::None };

        bool HasExplicitSuccess{ false };
        bool ExplicitSuccessApply{ false };

        bool IsRefused() const noexcept
        {
            return HasSelection && Status != 200 && Status != 201;
        }

        PropertySetProposalResult Propose(
            _In_ int32_t const status,
            _In_ bool const apply,
            _In_ bool const messageIsValid,
            _In_ bool const resourceCanBeApplied
        ) noexcept
        {
            if (Closed || IsRefused())
            {
                return PropertySetProposalResult::Closed;
            }

            if (!IsPropertySetResponseStatus(status) || !messageIsValid || (apply && (status != 200 || !resourceCanBeApplied)))
            {
                Refuse(PropertySetSdkRefusal::InvalidResponse);
                return PropertySetProposalResult::Invalid;
            }

            if (status == 200)
            {
                if (!HasExplicitSuccess)
                {
                    HasExplicitSuccess = true;
                    ExplicitSuccessApply = apply;
                }
                else if (ExplicitSuccessApply != apply)
                {
                    Refuse(PropertySetSdkRefusal::ConflictingResponses);
                    return PropertySetProposalResult::Conflict;
                }
            }

            if ((status != 200 && status != 201) ||
                !HasSelection ||
                (status == 201 && Status == 200))
            {
                HasSelection = true;
                Status = status;
                Apply = apply;
                return PropertySetProposalResult::Selected;
            }

            return PropertySetProposalResult::NotSelected;
        }

        void RecordHandlerFailure() noexcept
        {
            if (!Closed && !IsRefused())
            {
                Refuse(PropertySetSdkRefusal::HandlerFailed);
            }
        }

    private:
        void Refuse(_In_ PropertySetSdkRefusal const reason) noexcept
        {
            HasSelection = true;
            Status = 500;
            Apply = false;
            SdkRefusal = reason;
        }
    };
}
