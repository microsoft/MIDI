// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Whether a channel plays drums laid out by the MIDI-CI Default Drum Note Map profile (M2-125-UM),
// and which of its notes have a sound. Asked over MIDI-CI Profile Configuration.
//
// Written the way it would look in the Windows MIDI Services API, so it can move there later. The
// API has GetProfilesAsync but nothing for Profile Details Inquiry, so this builds that request
// with MidiCapabilityInquiryMessageBuilder, sends it on the connection, and takes the reply from
// the session's MessageReceived event.

#include <sal.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <stop_token>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.CapabilityInquiry.h>

#include "MidiCiApiSupport.h"

namespace midiapp
{
    struct DrumNoteMap
    {
        // The device says the profile is on for the channel.
        bool Offered{ false };

        // The device answered Profile Details Inquiry, so HasSound says which notes have a sound.
        // When it didn't, every note the profile maps is taken to have one.
        bool DetailsKnown{ false };

        std::array<bool, 128> HasSound{};

        // True when the note has a drum the profile names and the device has a sound on it.
        bool ShowsName(_In_ int32_t note) const noexcept;
    };

    // The notes the profile names, and the inquiry target that reports them.
    inline constexpr uint8_t DrumNoteMapFirstNote{ 27 };
    inline constexpr uint8_t DrumNoteMapLastNote{ 88 };
    inline constexpr uint8_t DrumNoteMapFeaturesTarget{ 0x01 };

    bool IsDrumNoteMapProfile(_In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId const& profile) noexcept;

    // Reads the data of a reply to Profile Details Inquiry with target 0x01, M2-125-UM table 11:
    // a byte of features, then one bit for each note from 27 to 88, seven a byte, lowest first.
    // False when there is too little data to read.
    bool ReadDrumNoteMapFeatures(_In_ std::span<uint8_t const> data, _Inout_ DrumNoteMap& map) noexcept;

    // Asks one channel about the profile. The session is borrowed and must already have found the
    // device with Discovery, which the program list query does; this asks only devices that said
    // they support profiles. Both inquiries use the session's response timeout. Results arrive
    // on a background thread.
    //
    // One instance handles one query. Create it with Start, and let it go once the handler fires.
    class MidiCiDrumNoteMapQuery : public std::enable_shared_from_this<MidiCiDrumNoteMapQuery>
    {
    public:
        using CompletedHandler = std::function<void(DrumNoteMap)>;

        // channel is the 0-15 index the app transmits on
        static std::shared_ptr<MidiCiDrumNoteMapQuery> Start(
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession const& session,
            _In_ winrt::Windows::Devices::Midi2::MidiEndpointConnection const& connection,
            _In_ uint8_t channel,
            _In_ CompletedHandler handler) noexcept;

        // Safe to call from any thread and more than once. The handler will not run afterwards.
        void Cancel() noexcept;

        ~MidiCiDrumNoteMapQuery() noexcept;

    private:
        void Run() noexcept;
        void Complete(_In_ DrumNoteMap map) noexcept;

        // Sends Profile Details Inquiry and waits for the reply. False when none came. Asks
        // through the session when Windows can, and by hand when it can't.
        bool AskDetails(
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession const& session,
            _In_ winrt::Windows::Devices::Midi2::MidiEndpointConnection const& connection,
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId const& muid,
            _In_ uint8_t functionBlockNumber,
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId const& profile,
            _Inout_ DrumNoteMap& map) noexcept;

        // The session's own Profile Details Inquiry. Answered or NotAnswered means done; AskByHand
        // means the session couldn't ask, and the caller sends the inquiry itself.
        ci::DetailsOutcome AskDetailsThroughSession(
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession const& session,
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId const& muid,
            _In_ uint8_t functionBlockNumber,
            _In_ winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId const& profile,
            _Inout_ DrumNoteMap& map) noexcept;

        std::mutex m_lock{};

        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession m_session{ nullptr };
        winrt::Windows::Devices::Midi2::MidiEndpointConnection m_connection{ nullptr };
        uint8_t m_channel{ 0 };
        CompletedHandler m_handler{};

        std::stop_source m_stop{};
        std::atomic<bool> m_completed{ false };

        // Keeps the object alive for the length of the exchange. Released by Complete.
        std::shared_ptr<MidiCiDrumNoteMapQuery> m_self{};
    };
}
