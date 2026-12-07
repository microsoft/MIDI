// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Decodes Universal MIDI Packets into synthesizer calls, and answers MIDI-CI exactly as the in-box
// General MIDI synthesizer transport does: the shared responder in MidiCiResponder.h does the work.
// Adapted from MidiSynthLib's UmpDispatcher, which is bound to the DLS engine.

#pragma once

#include "Synthesizer.h"

#include <windows.h>

#include "MidiCiResponder.h"

#include <array>
#include <atomic>

namespace SoundFontSynth
{
    // One synthesizer is one function block over one group, the shape the UMP specification
    // recommends for an input and output that work as a pair.
    namespace SynthEndpointShape
    {
        constexpr uint8_t FirstGroupIndex = 0;
        constexpr uint8_t GroupCount = 1;
        constexpr uint8_t FunctionBlockNumber = 0;

        constexpr size_t MaximumProductInstanceIdBytes = 42;
    }

    // Who this synthesizer says it is. The MIDI 1.0 identity reply, the MIDI-CI discovery reply,
    // the UMP device identity notification and the DeviceInfo resource are all built from this one
    // value, so they cannot disagree.
    struct SynthIdentity
    {
        uint8_t ManufacturerSysExId[3]{ 0x00, 0x00, 0x41 };

        uint16_t FamilyCode{ 11 };
        uint16_t FamilyMemberCode{ 3 };

        uint8_t SoftwareRevision[4]{ 1, 0, 0, 0 };

        uint8_t DeviceId{ 0 };

        bool IsConfigured() const noexcept
        {
            return ManufacturerSysExId[0] != 0 || ManufacturerSysExId[1] != 0 || ManufacturerSysExId[2] != 0;
        }
    };

    // Takes whole System Exclusive messages, without F0 and F7. Whole messages, because packets of
    // two different messages must never be interleaved on one group.
    struct ISysExSink
    {
        virtual ~ISysExSink() = default;

        virtual void SendSysEx(_In_reads_(count) uint8_t const* payload, _In_ size_t count) noexcept = 0;
    };

    // Takes Universal MIDI Packets ready for the wire. A MIDI Message Report mixes system
    // exclusive with channel voice messages, and the whole report goes out in one call so nothing
    // else can land in the middle of it.
    struct IUmpSink
    {
        virtual ~IUmpSink() = default;

        virtual void SendWords(_In_reads_(count) uint32_t const* words, _In_ size_t count) noexcept = 0;
    };

    struct DispatcherStatistics
    {
        uint64_t Midi1ChannelVoice{ 0 };
        uint64_t Midi2ChannelVoice{ 0 };
        uint64_t SystemMessages{ 0 };
        uint64_t SystemExclusive{ 0 };
        uint64_t Ignored{ 0 };
        uint64_t Malformed{ 0 };
        uint64_t IdentityRepliesSent{ 0 };
        uint64_t DiscoveryRepliesSent{ 0 };
        uint64_t MuidInvalidations{ 0 };
        uint64_t PropertyRequests{ 0 };
        uint64_t MessageReportRequests{ 0 };
        uint64_t ProfileRepliesSent{ 0 };
    };

    // The MIDI-CI Default Drum Note Map profile, M2-125-UM. A single channel profile, declared at
    // level 0x01 on every channel that plays a drum kit.
    namespace DrumNoteMapProfile
    {
        constexpr uint8_t Id[WindowsMidiServicesCapabilityInquiry::ProfileIdByteCount]{ 0x7E, 0x20, 0x03, 0x01, 0x01 };

        // Profile Details Inquiry target for the optional features and the notes that have sounds.
        constexpr uint8_t FeaturesTarget = 0x01;
        constexpr size_t FeaturesByteCount = 10;

        // The notes the profile maps a sound to, which the features bitmap reports on.
        constexpr uint8_t FirstNote = 27;
        constexpr uint8_t LastNote = 88;

        // Byte 1 of the features: D0 MIDI 2.0 Registered Per-Note Controllers, D1 the MIDI 1.0
        // Key-Based Instrument Controllers.
        constexpr uint8_t SupportsPerNoteControllers = 0x01;
    }

    class SynthDispatcher
    {
    public:
        // Zero disables MIDI-CI.
        void Initialize(_In_ Synthesizer* synthesizer, _In_ uint8_t group, _In_ uint32_t muid) noexcept;

        void SetOutput(_In_opt_ ISysExSink* output, _In_ SynthIdentity const& identity) noexcept;

        // What MIDI-CI Inquiry: Endpoint answers with. It must match the UMP product instance id.
        void SetProductInstanceId(_In_opt_z_ char const* productInstanceId) noexcept;

        // Returns the words consumed. A trailing partial packet is left for the caller.
        uint32_t ProcessWords(_In_reads_(wordCount) uint32_t const* words, _In_ uint32_t wordCount) noexcept;

        static uint32_t PacketWordCount(_In_ uint32_t firstWord) noexcept;

        DispatcherStatistics Statistics() const noexcept { return m_statistics; }

        // The 28 bit identifier this device uses in MIDI-CI exchanges. Safe on any thread.
        uint32_t Muid() const noexcept;

        // Set when another device withdrew our identifier, or claimed it too. MIDI-CI stays silent
        // until the host supplies a replacement, because answering with a known duplicate is worse.
        // Safe on any thread, and false again as soon as a replacement has been handed over.
        bool MuidNeedsReplacement() const noexcept;

        // Safe on any thread. The responder belongs to the thread that dispatches messages, which is
        // the audio thread while there is audio, so the identifier is handed over and that thread
        // takes it up before it next handles MIDI-CI. Muid() reports it from now on.
        void SetMuid(_In_ uint32_t muid) noexcept;

        static constexpr size_t MaximumPropertyHeaderBytes = 256;

        struct PendingPropertyRequest
        {
            uint32_t InitiatorMuid{ 0 };
            uint8_t RequestId{ 0 };
            uint16_t HeaderByteCount{ 0 };
            uint8_t Header[MaximumPropertyHeaderBytes]{};
            bool IsSubscription{ false };
        };

        // A property request is parked for a worker thread: answering it parses JSON and builds
        // kilobytes of reply, neither of which belongs on the thread that renders audio.
        bool TakePendingPropertyRequest(_Out_ PendingPropertyRequest& request) noexcept;

        bool TakeInvalidatedInitiatorMuid(_Out_ uint32_t& muid) noexcept;

        // Inquiry: MIDI Message Report, M2-101-UM section 9. The channels are copied on the thread
        // that owns them when the inquiry arrives, so the report describes one moment even though
        // the worker sends it later.
        struct PendingMessageReport
        {
            uint32_t InitiatorMuid{ 0 };
            uint8_t DeviceId{ 0 };
            uint8_t MessageVersion{ 0 };
            WindowsMidiServicesCapabilityInquiry::MidiMessageReportFields Requested{};
            std::array<ChannelReport, MidiChannelCount> Channels{};
        };

        _Success_(return) bool TakePendingMessageReport(_Out_ PendingMessageReport& report) noexcept;

        // Pitch bend, the reported controllers, three registered controllers, the program and
        // channel pressure, for each channel.
        static constexpr size_t MidiMessageReportMessagesPerChannel = 1 + ReportedControllerCount + 3 + 1 + 1;

        // Everything on all sixteen channels between a reply and an end, two words a packet.
        static constexpr size_t MidiMessageReportMaximumWords = 2 * (
            (WindowsMidiServicesCapabilityInquiry::MidiMessageReportReplyByteCount + 5) / 6 +
            MidiChannelCount * MidiMessageReportMessagesPerChannel +
            (WindowsMidiServicesCapabilityInquiry::MidiMessageReportEndByteCount + 5) / 6);

        // The reply, the MIDI 2.0 Protocol messages that carry the values, and the end, in order.
        // Returns the words written, or zero when they do not fit.
        static size_t WriteMidiMessageReport(
            _In_ PendingMessageReport const& report,
            _In_ uint8_t group,
            _In_ uint32_t sourceMuid,
            _Out_writes_to_(capacity, return) uint32_t* words,
            _In_ size_t capacity) noexcept;

        // The specification's min-center-max scaling, which keeps the center value centered.
        static uint32_t ScaleUp(_In_ uint32_t value, _In_ uint8_t sourceBits, _In_ uint8_t destinationBits) noexcept;

        // Largest reassembled System Exclusive message. Anything longer is dropped.
        static constexpr size_t MaximumSysExBytes = 1024;

    private:
        void HandleMidi1ChannelVoice(_In_ uint32_t word) noexcept;
        void HandleMidi2ChannelVoice(_In_ uint32_t word0, _In_ uint32_t word1) noexcept;
        void HandleSystem(_In_ uint32_t word) noexcept;
        void HandleSysEx7(_In_ uint32_t word0, _In_ uint32_t word1) noexcept;
        void HandleCompletedSysEx() noexcept;
        void HandleMidiCi(_In_reads_(size) uint8_t const* message, _In_ size_t size) noexcept;

        // Profile Inquiry, Set Profile On and Off, and Profile Details Inquiry. False when the
        // message is none of those, so the shared responder handles it as before.
        bool HandleProfileMessage(_In_ WindowsMidiServicesCapabilityInquiry::ParsedMessage const& parsed) noexcept;
        void SendProfileInquiryReply(_In_ uint8_t deviceId, _In_ uint32_t destinationMuid, _In_ bool drumNoteMap) noexcept;
        void SendProfileNak(_In_ WindowsMidiServicesCapabilityInquiry::ParsedMessage const& parsed, _In_ uint8_t statusCode) noexcept;

        // True when the channel plays a drum kit the loaded SoundFont has.
        bool OffersDrumNoteMap(_In_ uint8_t deviceId) const noexcept;

        // The reply to the features inquiry for a channel that offers the profile.
        void DrumNoteMapFeatures(
            _In_ uint8_t channel,
            _Out_writes_(DrumNoteMapProfile::FeaturesByteCount) uint8_t* features) const noexcept;
        void HandleGlobalParameterControl(_In_reads_(size) uint8_t const* message, _In_ size_t size) noexcept;
        void SendIdentityReply(_In_ uint8_t requestedDeviceId) noexcept;
        void SendSysEx(_In_reads_(count) uint8_t const* payload, _In_ size_t count) noexcept;
        void ConfigureResponder(_In_ uint32_t muid) noexcept;

        // On the dispatching thread: makes a handed over identifier the responder's.
        void TakeUpReplacementMuid() noexcept;

        // On the dispatching thread: tells other threads what the responder now holds.
        void PublishMuid() noexcept;

        void ParkPropertyRequest(
            _In_ WindowsMidiServicesCapabilityInquiry::ParsedMessage const& parsed,
            _In_ uint8_t const* message,
            _In_ bool isSubscription) noexcept;

        void ParkMessageReport(_In_ WindowsMidiServicesCapabilityInquiry::ParsedMessage const& parsed) noexcept;

        Synthesizer* m_synthesizer{ nullptr };
        ISysExSink* m_output{ nullptr };
        SynthIdentity m_identity{};
        uint8_t m_group{ 0 };

        char m_productInstanceId[SynthEndpointShape::MaximumProductInstanceIdBytes + 1]{};

        WindowsMidiServicesCapabilityInquiry::Responder m_responder{};

        // What other threads know of the responder's identifier, and a replacement handed over to
        // it. Zero is not a legal identifier, so it means none. Only the dispatching thread writes
        // the first two, and only it clears the replacement, which SetMuid sets.
        std::atomic<uint32_t> m_publishedMuid{ 0 };
        std::atomic<bool> m_muidNeedsReplacement{ false };
        std::atomic<uint32_t> m_replacementMuid{ 0 };

        // Written only by the dispatching thread while the flag is clear, read and cleared only by
        // the worker, so neither sees a half written request.
        PendingPropertyRequest m_propertyRequest{};
        std::atomic<bool> m_propertyRequestPending{ false };

        // Same handoff as the property request above.
        PendingMessageReport m_messageReport{};
        std::atomic<bool> m_messageReportPending{ false };

        std::atomic<uint32_t> m_invalidatedInitiatorMuid{ 0 };

        uint8_t m_sysex[MaximumSysExBytes]{};
        size_t m_sysexLength{ 0 };

        DispatcherStatistics m_statistics{};
    };
}
