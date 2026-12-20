// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>
#include <cstdint>

namespace midiapp::ci
{
    // A Windows contract takes precedence over any SDK beside the app, even when it's older.
    template<typename ContractCheck, typename LocalCheck>
    bool HasCapabilityInquiryVersion2(_In_ ContractCheck hasContract, _In_ LocalCheck hasLocalInterface)
    {
        return hasContract(2) || (!hasContract(1) && hasLocalInterface());
    }

    // What to do with the answer to the session's Profile Details Inquiry.
    enum class DetailsOutcome
    {
        // the device answered; read what it sent
        Answered,

        // the device was asked and said no, or said nothing; asking again by hand would only
        // wait twice
        NotAnswered,

        // the session couldn't ask; ask by hand as before
        AskByHand,
    };

    // The status values are the ones in MidiCapabilityInquiryStatus. Passed as numbers so this can
    // be tested without Windows. A status this code doesn't know is treated as not asked.
    inline DetailsOutcome ChooseDetailsOutcome(_In_ bool haveResponse, _In_ int32_t status) noexcept
    {
        if (!haveResponse)
        {
            return DetailsOutcome::AskByHand;
        }

        switch (status)
        {
        case 0: // Success
            return DetailsOutcome::Answered;

        case 1: // NoResponse
        case 2: // NegativeAcknowledgment
        case 3: // InvalidResponse
        case 5: // Canceled
            return DetailsOutcome::NotAnswered;

        default: // NotSupported, Failed
            return DetailsOutcome::AskByHand;
        }
    }
}
