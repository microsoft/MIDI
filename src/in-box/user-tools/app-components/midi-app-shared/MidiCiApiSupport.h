// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Which MIDI-CI calls this version of Windows has. Apps branch on what Windows can do, never on
// how it was built: the contract says the members exist, and what they return says whether they
// work. A member that exists but can't do its job returns a failure value, and the app keeps
// doing what it did before.

#include <sal.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>

namespace midiapp::ci
{
    // The second version of the MIDI-CI API: profile details, the session's own Discovery reply,
    // identifier changes and the subscription options. Checked once.
    inline bool CapabilityInquiryContract2Present() noexcept
    {
        static bool const present = []() noexcept
            {
                try
                {
                    return winrt::Windows::Foundation::Metadata::ApiInformation::IsApiContractPresent(
                        L"Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", 2);
                }
                catch (...)
                {
                    return false;
                }
            }();

        return present;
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
