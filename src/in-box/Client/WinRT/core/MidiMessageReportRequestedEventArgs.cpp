// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiMessageReportRequestedEventArgs.h"
#include "CapabilityInquiry.MidiMessageReportRequestedEventArgs.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    foundation::Collections::IVectorView<ci::MidiMessageReportGroup> MidiMessageReportRequestedEventArgs::ReportGroups() const noexcept
    {
        try
        {
            return winrt::single_threaded_vector<ci::MidiMessageReportGroup>(
                std::vector<ci::MidiMessageReportGroup>(m_reportGroups)).GetView();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    bool MidiMessageReportRequestedEventArgs::TrySetMessages(
        foundation::Collections::IIterable<midi2::IMidiUniversalPacket> const& /*messages*/) noexcept
    {
        return false;
    }

    bool MidiMessageReportRequestedEventArgs::Abort() noexcept
    {
        return false;
    }
}
