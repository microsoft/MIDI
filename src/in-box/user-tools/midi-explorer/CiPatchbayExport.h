// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiCiDocument.h"

namespace midiapp::ci
{
    class MidiCapabilityInquiryCatalog;
    class MidiCapabilityInquiryConversation;
}

namespace midiexplorer
{
    // Extract one device's replies without the page or a live MIDI connection.
    bool BuildPatchbayFile(
        _In_ midiapp::ci::MidiCapabilityInquiryConversation const& conversation,
        _In_ midiapp::ci::MidiCapabilityInquiryCatalog const& catalog,
        _In_ uint32_t muid,
        _Out_ std::string& bytes,
        _Out_ std::vector<midiapp::ci::CiFileProblem>& problems) noexcept;
}
