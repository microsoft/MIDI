// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiMessageReportResponse.h"
#include "CapabilityInquiry.MidiMessageReportResponse.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    foundation::Collections::IVectorView<midi2::IMidiUniversalPacket> MidiMessageReportResponse::Messages() const noexcept
    {
        try
        {
            std::vector<midi2::IMidiUniversalPacket> packets{};
            packets.reserve(m_messages.size());

            for (auto const& message : m_messages)
            {
                auto const& w = message.Words;

                switch (message.WordCount)
                {
                case 1:
                    packets.push_back(midi2::MidiMessage32(message.Timestamp, w[0]));
                    break;
                case 2:
                    packets.push_back(midi2::MidiMessage64(message.Timestamp, w[0], w[1]));
                    break;
                case 3:
                    packets.push_back(midi2::MidiMessage96(message.Timestamp, w[0], w[1], w[2]));
                    break;
                case 4:
                    packets.push_back(midi2::MidiMessage128(message.Timestamp, w[0], w[1], w[2], w[3]));
                    break;
                default:
                    break;
                }
            }

            return winrt::single_threaded_vector<midi2::IMidiUniversalPacket>(std::move(packets)).GetView();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }
}
