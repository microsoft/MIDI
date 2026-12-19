// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiAllProfilesResponse.h"
#include "CapabilityInquiry.MidiAllProfilesResponse.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    foundation::Collections::IVectorView<ci::MidiProfileInquiryResponse> MidiAllProfilesResponse::Replies() const noexcept
    {
        try
        {
            return winrt::single_threaded_vector<ci::MidiProfileInquiryResponse>(
                std::vector<ci::MidiProfileInquiryResponse>(m_replies)).GetView();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }
}
