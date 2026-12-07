// Copyright (c) Microsoft Corporation. All rights reserved.

#include "pch.h"

#include "MidiSynthDrumNoteMapTests.h"
#include "MidiSynthTestRig.h"

#include "Feature_Servicing_MIDI2SynthDrumNoteMapProfile.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace MidiSynth;
using namespace MidiSynthTestRig;

namespace ci = WindowsMidiServicesCapabilityInquiry;

namespace
{
    constexpr uint32_t SynthMuid = 0x0123456;
    constexpr uint32_t InitiatorMuid = 0x4A75301;

    constexpr uint8_t DrumChannel = 9;
    constexpr uint8_t PianoChannel = 0;

    constexpr uint8_t DrumNoteMapId[5]{ 0x7E, 0x20, 0x03, 0x01, 0x01 };

    struct CaptureOutput final : IUmpOutput
    {
        std::vector<uint32_t> Words;

        void SendUmp(_In_reads_(wordCount) const uint32_t* words, _In_ uint32_t wordCount) noexcept override
        {
            for (uint32_t i = 0; i < wordCount; i++)
            {
                Words.push_back(words[i]);
            }
        }

        // Every whole system exclusive message that went out, in order.
        std::vector<std::vector<uint8_t>> Messages() const
        {
            std::vector<std::vector<uint8_t>> messages;
            std::vector<uint8_t> current;

            for (size_t i = 0; i + 1 < Words.size(); i += 2)
            {
                const uint32_t w0 = Words[i];
                const uint32_t w1 = Words[i + 1];

                if (((w0 >> 28) & 0xF) != 0x3)
                {
                    continue;
                }

                const auto status = (w0 >> 20) & 0xF;
                const auto count = (std::min)((w0 >> 16) & 0xFu, 6u);

                const uint8_t bytes[6]
                {
                    static_cast<uint8_t>((w0 >> 8) & 0x7F),
                    static_cast<uint8_t>(w0 & 0x7F),
                    static_cast<uint8_t>((w1 >> 24) & 0x7F),
                    static_cast<uint8_t>((w1 >> 16) & 0x7F),
                    static_cast<uint8_t>((w1 >> 8) & 0x7F),
                    static_cast<uint8_t>(w1 & 0x7F),
                };

                if (status == 0 || status == 1)
                {
                    current.clear();
                }

                current.insert(current.end(), bytes, bytes + count);

                if (status == 0 || status == 3)
                {
                    messages.push_back(current);
                }
            }

            return messages;
        }
    };

    void Receive(_Inout_ UmpDispatcher& dispatcher, _In_reads_(count) const uint8_t* payload, _In_ size_t count)
    {
        CaptureOutput packets;
        UmpDispatcher::PacketizeSysEx7(packets, 0, payload, count);

        dispatcher.ProcessWords(packets.Words.data(), static_cast<uint32_t>(packets.Words.size()));
    }

    // Sends a profile message and returns what came back, parsed.
    std::vector<std::pair<ci::ParsedMessage, std::vector<uint8_t>>> Ask(
        _Inout_ UmpDispatcher& dispatcher,
        _Inout_ CaptureOutput& output,
        _In_ ci::MessageType type,
        _In_ uint8_t deviceId,
        _In_ uint8_t inquiryTarget = 0)
    {
        ci::ProfileMessageFields fields{};
        fields.Type = type;
        fields.DeviceId = deviceId;
        fields.SourceMuid = InitiatorMuid;
        fields.DestinationMuid = SynthMuid;
        std::copy(std::begin(DrumNoteMapId), std::end(DrumNoteMapId), fields.ProfileId);
        fields.ChannelCount = 1;
        fields.InquiryTarget = inquiryTarget;

        uint8_t buffer[64]{};
        const auto size = ci::BuildProfileMessage(fields, buffer, sizeof(buffer));
        VERIFY_IS_TRUE(size > 0);

        output.Words.clear();
        Receive(dispatcher, buffer, size);

        std::vector<std::pair<ci::ParsedMessage, std::vector<uint8_t>>> replies;

        for (auto const& message : output.Messages())
        {
            ci::ParsedMessage parsed{};
            VERIFY_IS_TRUE(ci::Parse(message.data(), message.size(), parsed) == ci::ParseStatus::Ok);
            replies.emplace_back(parsed, message);
        }

        return replies;
    }

    bool SkipWhenGateIsOff()
    {
        if (!Feature_Servicing_MIDI2SynthDrumNoteMapProfile::IsEnabled())
        {
            Log::Comment(L"Feature_Servicing_MIDI2SynthDrumNoteMapProfile is disabled. Skipping.");
            return true;
        }

        return false;
    }
}

void MidiSynthDrumNoteMapTests::TestDiscoveryDeclaresProfiles()
{
    if (SkipWhenGateIsOff())
    {
        return;
    }

    // No sound set: what Discovery declares doesn't depend on one.
    SynthEngine engine;
    UmpDispatcher dispatcher;
    dispatcher.Initialize(&engine, 0, SynthMuid);

    CaptureOutput output;
    dispatcher.SetOutput(&output, SynthIdentity{});

    ci::DiscoveryReplyFields fields{};
    fields.SourceMuid = InitiatorMuid;
    fields.ManufacturerSysExId[0] = 0x7D;
    fields.ReceivableMaximumSysExSize = 4096;
    fields.MessageVersion = 0x02;

    uint8_t buffer[64]{};
    const auto size = ci::BuildDiscovery(fields, buffer, sizeof(buffer));
    VERIFY_IS_TRUE(size > 0);

    Receive(dispatcher, buffer, size);

    const auto messages = output.Messages();
    VERIFY_ARE_EQUAL(size_t{ 1 }, messages.size());

    // Byte 24 is the capability category, after the preamble, two MUIDs and the identity.
    VERIFY_IS_TRUE(messages[0].size() > 24);
    VERIFY_ARE_EQUAL(static_cast<int>(ci::CategoryProfileConfiguration), messages[0][24] & ci::CategoryProfileConfiguration);
    VERIFY_ARE_EQUAL(static_cast<int>(ci::CategoryPropertyExchange), messages[0][24] & ci::CategoryPropertyExchange);
}

void MidiSynthDrumNoteMapTests::TestProfileInquiryListsTheDrumChannel()
{
    if (SkipWhenGateIsOff())
    {
        return;
    }

    const auto collection = RequireSoundSet();

    if (collection == nullptr)
    {
        return;
    }

    SynthEngine engine;
    VERIFY_IS_TRUE(engine.Initialize(collection, TestConfig()));

    UmpDispatcher dispatcher;
    dispatcher.Initialize(&engine, 0, SynthMuid);

    CaptureOutput output;
    dispatcher.SetOutput(&output, SynthIdentity{});

    // M2-102-U section 2.4: the drum channel's own reply first, then an empty one on the function
    // block to say nothing more follows.
    const auto replies = Ask(dispatcher, output, ci::MessageType::ProfileInquiry, ci::DeviceIdFunctionBlock);
    VERIFY_ARE_EQUAL(size_t{ 2 }, replies.size());

    auto const& [channel, channelBytes] = replies[0];
    VERIFY_IS_TRUE(channel.Type == ci::MessageType::ProfileInquiryReply);
    VERIFY_ARE_EQUAL(static_cast<int>(DrumChannel), static_cast<int>(channel.DeviceId));
    VERIFY_ARE_EQUAL(InitiatorMuid, channel.DestinationMuid);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, channel.Profile.EnabledProfileCount);
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, channel.Profile.DisabledProfileCount);
    VERIFY_IS_TRUE(std::equal(std::begin(DrumNoteMapId), std::end(DrumNoteMapId), channelBytes.begin() + channel.Profile.EnabledProfileOffset));

    auto const& last = replies[1].first;
    VERIFY_IS_TRUE(last.Type == ci::MessageType::ProfileInquiryReply);
    VERIFY_ARE_EQUAL(static_cast<int>(ci::DeviceIdFunctionBlock), static_cast<int>(last.DeviceId));
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, last.Profile.EnabledProfileCount);
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, last.Profile.DisabledProfileCount);
}

void MidiSynthDrumNoteMapTests::TestProfileDetailsListTheKitsNotes()
{
    if (SkipWhenGateIsOff())
    {
        return;
    }

    const auto collection = RequireSoundSet();

    if (collection == nullptr)
    {
        return;
    }

    SynthEngine engine;
    VERIFY_IS_TRUE(engine.Initialize(collection, TestConfig()));

    UmpDispatcher dispatcher;
    dispatcher.Initialize(&engine, 0, SynthMuid);

    CaptureOutput output;
    dispatcher.SetOutput(&output, SynthIdentity{});

    const auto replies = Ask(dispatcher, output, ci::MessageType::ProfileDetailsInquiry, DrumChannel, 0x01);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());

    auto const& [reply, bytes] = replies[0];
    VERIFY_IS_TRUE(reply.Type == ci::MessageType::ProfileDetailsInquiryReply);
    VERIFY_ARE_EQUAL(static_cast<int>(DrumChannel), static_cast<int>(reply.DeviceId));
    VERIFY_ARE_EQUAL(0x01, static_cast<int>(reply.Profile.InquiryTarget));
    VERIFY_ARE_EQUAL(10u, reply.Profile.TargetDataByteCount);

    const auto data = bytes.data() + reply.Profile.TargetDataOffset;

    // Per-note volume and pan are acted on; the Key-Based Instrument Controllers are not.
    VERIFY_ARE_EQUAL(0x01, static_cast<int>(data[0]));

    // M2-125-UM table 11: notes 27 to 88, seven a byte, lowest in bit 0. A General MIDI kit has a
    // sound on every note from 35 to 81.
    for (uint8_t note = 35; note <= 81; note++)
    {
        const auto index = note - 27;
        VERIFY_IS_TRUE((data[1 + index / 7] & (1 << (index % 7))) != 0, String().Format(L"note %d", note));
    }

    VERIFY_ARE_EQUAL(0, data[9] & 0x40, L"the last bit is reserved");
}

void MidiSynthDrumNoteMapTests::TestMelodyChannelRefusesTheProfile()
{
    if (SkipWhenGateIsOff())
    {
        return;
    }

    const auto collection = RequireSoundSet();

    if (collection == nullptr)
    {
        return;
    }

    SynthEngine engine;
    VERIFY_IS_TRUE(engine.Initialize(collection, TestConfig()));

    UmpDispatcher dispatcher;
    dispatcher.Initialize(&engine, 0, SynthMuid);

    CaptureOutput output;
    dispatcher.SetOutput(&output, SynthIdentity{});

    // A melody channel lists nothing, rather than refusing the question.
    auto replies = Ask(dispatcher, output, ci::MessageType::ProfileInquiry, PianoChannel);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
    VERIFY_IS_TRUE(replies[0].first.Type == ci::MessageType::ProfileInquiryReply);
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, replies[0].first.Profile.EnabledProfileCount);
    VERIFY_ARE_EQUAL(uint16_t{ 0 }, replies[0].first.Profile.DisabledProfileCount);

    // NAK status 0x04: the profile isn't supported on that channel.
    replies = Ask(dispatcher, output, ci::MessageType::SetProfileOn, PianoChannel);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
    VERIFY_IS_TRUE(replies[0].first.Type == ci::MessageType::Nak);
    VERIFY_ARE_EQUAL(0x04, static_cast<int>(replies[0].first.Acknowledgment.StatusCode));

    replies = Ask(dispatcher, output, ci::MessageType::ProfileDetailsInquiry, PianoChannel, 0x01);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
    VERIFY_IS_TRUE(replies[0].first.Type == ci::MessageType::Nak);
    VERIFY_ARE_EQUAL(0x04, static_cast<int>(replies[0].first.Acknowledgment.StatusCode));

    // M2-101-UM section 7.10: a device that can't turn a profile off says it is still on.
    replies = Ask(dispatcher, output, ci::MessageType::SetProfileOff, DrumChannel);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
    VERIFY_IS_TRUE(replies[0].first.Type == ci::MessageType::ProfileEnabledReport);
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(ci::MuidBroadcast), replies[0].first.DestinationMuid);
    VERIFY_ARE_EQUAL(static_cast<int>(DrumChannel), static_cast<int>(replies[0].first.DeviceId));
}

// The transport answers MIDI-CI as soon as a client connects, before any audio device is open, so
// the engine has not been set up with the sound set yet. The kit comes from the sound set itself.
void MidiSynthDrumNoteMapTests::TestAnswersBeforeTheEngineHasASoundSet()
{
    if (SkipWhenGateIsOff())
    {
        return;
    }

    const auto collection = RequireSoundSet();

    if (collection == nullptr)
    {
        return;
    }

    // Without a sound set there is no kit to report, so nothing claims the profile.
    {
        SynthEngine engine;
        UmpDispatcher dispatcher;
        dispatcher.Initialize(&engine, 0, SynthMuid);

        CaptureOutput output;
        dispatcher.SetOutput(&output, SynthIdentity{});

        const auto replies = Ask(dispatcher, output, ci::MessageType::ProfileInquiry, DrumChannel);
        VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
        VERIFY_ARE_EQUAL(uint16_t{ 0 }, replies[0].first.Profile.EnabledProfileCount);
    }

    SynthEngine engine;
    UmpDispatcher dispatcher;
    dispatcher.Initialize(&engine, 0, SynthMuid);
    dispatcher.SetSoundSet(collection);

    CaptureOutput output;
    dispatcher.SetOutput(&output, SynthIdentity{});

    auto replies = Ask(dispatcher, output, ci::MessageType::ProfileInquiry, DrumChannel);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
    VERIFY_IS_TRUE(replies[0].first.Type == ci::MessageType::ProfileInquiryReply);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, replies[0].first.Profile.EnabledProfileCount);

    replies = Ask(dispatcher, output, ci::MessageType::ProfileDetailsInquiry, DrumChannel, 0x01);
    VERIFY_ARE_EQUAL(size_t{ 1 }, replies.size());
    VERIFY_IS_TRUE(replies[0].first.Type == ci::MessageType::ProfileDetailsInquiryReply);

    const auto data = replies[0].second.data() + replies[0].first.Profile.TargetDataOffset;

    for (uint8_t note = 35; note <= 81; note++)
    {
        const auto index = note - 27;
        VERIFY_IS_TRUE((data[1 + index / 7] & (1 << (index % 7))) != 0, String().Format(L"note %d", note));
    }
}