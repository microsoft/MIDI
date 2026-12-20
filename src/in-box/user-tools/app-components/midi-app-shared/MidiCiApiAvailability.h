// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiCiApiSupport.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Devices.Midi2.CapabilityInquiry.h>

namespace midiapp::ci
{
    inline bool CapabilityInquiryContract2Present()
    {
        namespace api = winrt::Windows::Devices::Midi2::CapabilityInquiry;

        static bool const present = HasCapabilityInquiryVersion2(
            [](uint16_t version)
            {
                return winrt::Windows::Foundation::Metadata::ApiInformation::IsApiContractPresent(
                    L"Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryApiContract", version);
            },
            []()
            {
                // Windows doesn't list contracts from the SDK beside an unpackaged tool.
                // Ask the same factory that handles version 1, not a different copy of the SDK.
                auto const builder = winrt::try_get_activation_factory<api::MidiCapabilityInquiryMessageBuilder,
                    api::IMidiCapabilityInquiryMessageBuilderStatics>();
                return builder != nullptr && builder.try_as<api::IMidiCapabilityInquiryMessageBuilderStatics2>() != nullptr;
            });

        return present;
    }

    inline bool SupportsExtendedTransactions(
        _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession const& session)
    {
        namespace api = winrt::Windows::Devices::Midi2::CapabilityInquiry;
        return session != nullptr && CapabilityInquiryContract2Present() &&
            session.try_as<api::IMidiCapabilityInquirySession2>() != nullptr && session.SupportsExtendedTransactions();
    }
}
