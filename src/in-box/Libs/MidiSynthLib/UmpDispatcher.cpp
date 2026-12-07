#include "MidiSynth/UmpDispatcher.h"

// ump_helpers.h is written against the Windows types, so they have to come first.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ump_helpers.h"
#include "midi_ump_message_defs.h"

#include "Feature_Servicing_MIDI2SynthDrumNoteMapProfile.h"

#include <libmidi2/utils.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace MidiSynth
{
    namespace
    {
        constexpr uint32_t MessageTypeUtility = 0x0;
        constexpr uint32_t MessageTypeSystem = 0x1;
        constexpr uint32_t MessageTypeMidi1ChannelVoice = 0x2;
        constexpr uint32_t MessageTypeSysEx7 = 0x3;
        constexpr uint32_t MessageTypeMidi2ChannelVoice = 0x4;
        constexpr uint32_t MessageTypeStream = 0xF;

        constexpr uint8_t StatusNoteOff = 0x8;
        constexpr uint8_t StatusNoteOn = 0x9;
        constexpr uint8_t StatusPolyPressure = 0xA;
        constexpr uint8_t StatusControlChange = 0xB;
        constexpr uint8_t StatusProgramChange = 0xC;
        constexpr uint8_t StatusChannelPressure = 0xD;
        constexpr uint8_t StatusPitchBend = 0xE;

        constexpr uint8_t StatusRegisteredController = 0x2;

        // MIDI 2.0 channel voice statuses that have no MIDI 1.0 equivalent at all.
        constexpr uint8_t StatusRegisteredPerNoteController = 0x0;
        constexpr uint8_t StatusPerNotePitchBend = 0x6;
        constexpr uint8_t StatusPerNoteManagement = 0xF;

        // Note On attribute types. Only the pitch attribute changes what is heard here; the others
        // describe the source instrument rather than the sound, so they are carried no further.
        constexpr uint8_t NoteAttributePitch79 = 0x03;

        // Per-Note Management option flags.
        constexpr uint8_t PerNoteManagementReset = 0x01;
        constexpr uint8_t PerNoteManagementDetach = 0x02;

        constexpr uint8_t SystemReset = 0xFF;
        constexpr uint8_t ActiveSensing = 0xFE;

        // A malformed or hostile stream must not be able to grow this without bound.
        constexpr size_t MaxSysExBytes = 1024;

        // The MIDI-CI Default Drum Note Map profile, M2-125-UM table 4, at level 0x01.
        constexpr uint8_t DrumNoteMapProfileId[5]{ 0x7E, 0x20, 0x03, 0x01, 0x01 };
        constexpr uint8_t DrumNoteMapFeaturesTarget = 0x01;
        constexpr size_t DrumNoteMapFeaturesBytes = 10;
        constexpr uint8_t DrumNoteMapFirstNote = 27;
        constexpr uint8_t DrumNoteMapLastNote = 88;

        // Features byte D0: Registered Per-Note Controllers. Volume and pan are acted on.
        constexpr uint8_t DrumNoteMapSupportsPerNoteControllers = 0x01;

        // NAK status codes from M2-101-UM table 16 that MidiCiMessage.h doesn't name.
        constexpr uint8_t NakStatusNak = 0x00;
        constexpr uint8_t NakStatusProfileNotSupported = 0x04;

        constexpr uint32_t MessageType(_In_ uint32_t word) noexcept { return (word >> 28) & 0xF; }

        // The GS part number in a part address is not the MIDI channel: part 0 addresses channel
        // 10, and parts 1 to 9 address channels 1 to 9.
        constexpr uint8_t GsPartToChannel(_In_ uint8_t part) noexcept
        {
            return (part == 0) ? 9u : ((part < 10) ? static_cast<uint8_t>(part - 1) : part);
        }

        // Puts a channel number into the first word of a channel voice message.
        constexpr uint32_t WithChannel(_In_ uint32_t word, _In_ uint8_t channel) noexcept
        {
            return (word & ~(0xFu << 16)) | (static_cast<uint32_t>(channel & 0x0F) << 16);
        }
        constexpr uint8_t Group(_In_ uint32_t word) noexcept { return static_cast<uint8_t>((word >> 24) & 0xF); }
        constexpr uint8_t Status(_In_ uint32_t word) noexcept { return static_cast<uint8_t>((word >> 20) & 0xF); }
        constexpr uint8_t Channel(_In_ uint32_t word) noexcept { return static_cast<uint8_t>((word >> 16) & 0xF); }
        constexpr uint8_t Data1(_In_ uint32_t word) noexcept { return static_cast<uint8_t>((word >> 8) & 0x7F); }
        constexpr uint8_t Data2(_In_ uint32_t word) noexcept { return static_cast<uint8_t>(word & 0x7F); }

        // The reverse of what the engine does with a controller on the way in. It keeps a value
        // as a double so a 32 bit value is not cut down to 7 bits, and a 7 bit value divides back
        // out exactly. So a value goes back at the width it arrived in, and a 7 bit one is scaled
        // up the way M2-115-UM does it: a MIDI 1.0 sender's 100 reads back as the same 32 bit
        // value a protocol translator would have made of it.
        uint32_t UnipolarTo32(_In_ double normalized) noexcept
        {
            const auto sevenBit = std::lround(normalized * 127.0);

            if (sevenBit >= 0 && sevenBit <= 127 && static_cast<double>(sevenBit) / 127.0 == normalized)
            {
                return M2Utils::scaleUp(static_cast<uint32_t>(sevenBit), 7, 32);
            }

            return static_cast<uint32_t>(std::llround((std::clamp)(normalized, 0.0, 1.0) * 4294967295.0));
        }

        // Pan is held from -0.5 to +0.5, and its 7 bit form is centered on 64.
        uint32_t PanTo32(_In_ double offset) noexcept
        {
            const auto sevenBit = std::lround(offset * 127.0 + 64.0);

            if (sevenBit >= 0 && sevenBit <= 127 && (static_cast<double>(sevenBit) - 64.0) / 127.0 == offset)
            {
                return M2Utils::scaleUp(static_cast<uint32_t>(sevenBit), 7, 32);
            }

            return static_cast<uint32_t>(std::llround((std::clamp)(offset + 0.5, 0.0, 1.0) * 4294967295.0));
        }

        // Pitch bend is held from -1 to +1, and its MIDI 1.0 form is 14 bits centered on 8192.
        uint32_t PitchBendTo32(_In_ double normalized) noexcept
        {
            const auto fourteenBit = std::lround(normalized * 8192.0 + 8192.0);

            if (fourteenBit >= 0 && fourteenBit <= 16383 &&
                (static_cast<double>(fourteenBit) - 8192.0) / 8192.0 == normalized)
            {
                return M2Utils::scaleUp(static_cast<uint32_t>(fourteenBit), 14, 32);
            }

            return static_cast<uint32_t>(
                std::llround((std::clamp)((normalized + 1.0) / 2.0, 0.0, 1.0) * 4294967295.0));
        }

        // Registered controller 0,0 carries whole semitones in its top seven bits and cents in the
        // next seven (M2-104-UM 7.4.7.1).
        uint32_t PitchBendSensitivityTo32(_In_ uint8_t semitones, _In_ uint8_t cents) noexcept
        {
            return (static_cast<uint32_t>(semitones & 0x7F) << 25) | (static_cast<uint32_t>(cents & 0x7F) << 18);
        }

        // Registered controller 0,1, fine tuning, is 100 cents either side of 0x80000000. A value
        // that came from the MIDI 1.0 data entry goes back scaled up from fourteen bits, the way a
        // translator would make it, and one that came as 32 bits goes back exactly.
        uint32_t FineTuningTo32(_In_ double cents) noexcept
        {
            const auto fourteenBit = std::lround(cents / 100.0 * 8192.0 + 8192.0);

            if (fourteenBit >= 0 && fourteenBit <= 16383 &&
                (static_cast<double>(fourteenBit) - 8192.0) / 8192.0 * 100.0 == cents)
            {
                return M2Utils::scaleUp(static_cast<uint32_t>(fourteenBit), 14, 32);
            }

            // The reverse of SynthEngine::SetChannelFineTuning32, which scales each half on its own.
            constexpr double center = 2147483648.0;
            const double clamped = (std::clamp)(cents, -100.0, 100.0);
            const double value = center + clamped / 100.0 * ((clamped <= 0.0) ? center : center - 1.0);

            return static_cast<uint32_t>(std::llround(value));
        }

        // Registered controller 0,2, coarse tuning, carries semitones in its top seven bits, and
        // 64 is in tune.
        uint32_t CoarseTuningTo32(_In_ double semitones) noexcept
        {
            return static_cast<uint32_t>((std::clamp)(std::lround(semitones) + 64, 0L, 127L)) << 25;
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::Initialize(SynthEngine* engine, uint8_t group, uint32_t muid) noexcept
    {
        m_engine = engine;
        m_group = group & 0xF;
        m_sysexLength = 0;
        m_stats = {};

        ConfigureResponder(muid);
    }

    _Use_decl_annotations_
    void UmpDispatcher::SetOutput(IUmpOutput* output, const SynthIdentity& identity) noexcept
    {
        m_output = output;
        m_identity = identity;

        // The responder was configured before the identity arrived, so rebuild it.
        ConfigureResponder(Muid());
    }

    _Use_decl_annotations_
    void UmpDispatcher::SetMuid(uint32_t muid) noexcept
    {
        m_replacementMuid.store(muid & 0x0FFFFFFF, std::memory_order_release);
    }

    uint32_t UmpDispatcher::Muid() const noexcept
    {
        // A replacement counts from the moment it is handed over, so a reply a worker sends before
        // the responder takes it up carries the identifier about to answer, rather than none.
        auto const replacement = m_replacementMuid.load(std::memory_order_acquire);

        return replacement != 0 ? replacement : m_publishedMuid.load(std::memory_order_acquire);
    }

    bool UmpDispatcher::MuidNeedsReplacement() const noexcept
    {
        // Read in the opposite order to the one TakeUpReplacementMuid writes them in. It clears the
        // flag and then the replacement, so once the replacement reads as taken up, the flag can't
        // read as it was before. Read the other way round, a worker could see the flag from before
        // the take-up and the replacement from after it, and make a second identifier.
        return m_replacementMuid.load(std::memory_order_acquire) == 0 &&
            m_muidNeedsReplacement.load(std::memory_order_acquire);
    }

    void UmpDispatcher::TakeUpReplacementMuid() noexcept
    {
        auto replacement = m_replacementMuid.load(std::memory_order_acquire);

        if (replacement == 0)
        {
            return;
        }

        m_responder.SetMuid(replacement);
        PublishMuid();

        // Cleared last, so Muid() never reports none in between and no thread asks for a second
        // replacement. One handed over meanwhile stays, for the next message to take up.
        (void)m_replacementMuid.compare_exchange_strong(replacement, 0, std::memory_order_acq_rel);
    }

    void UmpDispatcher::PublishMuid() noexcept
    {
        m_publishedMuid.store(m_responder.Muid(), std::memory_order_release);
        m_muidNeedsReplacement.store(m_responder.MuidNeedsReplacement(), std::memory_order_release);
    }

    _Use_decl_annotations_
    void UmpDispatcher::SetEndpointIdentity(
        const char* endpointName,
        const char* productInstanceId) noexcept
    {
        auto copy = [](char* destination, size_t capacity, const char* source)
        {
            if (source == nullptr)
            {
                destination[0] = '\0';
                return;
            }

            size_t length = 0;

            while (length + 1 < capacity && source[length] != '\0')
            {
                destination[length] = source[length];
                length++;
            }

            destination[length] = '\0';
        };

        copy(m_endpointName, sizeof(m_endpointName), endpointName);
        copy(m_productInstanceId, sizeof(m_productInstanceId), productInstanceId);

        // MIDI-CI Inquiry: Endpoint answers with the same product instance id, so rebuild the
        // responder that holds it.
        ConfigureResponder(Muid());
    }

    _Use_decl_annotations_
    void UmpDispatcher::SendStreamMessage(
        uint32_t word0, uint32_t word1, uint32_t word2, uint32_t word3) noexcept
    {
        if (m_output == nullptr)
        {
            return;
        }

        const uint32_t words[4]{ word0, word1, word2, word3 };

        m_output->SendUmp(words, 4);
        m_stats.DiscoveryRepliesSent++;
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleStream(const uint32_t* words) noexcept
    {
        const uint32_t word0 = words[0];

        if (::WindowsMidiServicesInternal::MessageIsEndpointDiscoveryRequest(word0))
        {
            const uint8_t filter =
                ::WindowsMidiServicesInternal::GetEndpointDiscoveryMessageFilterFlagsFromSecondWord(words[1]);

            if (::WindowsMidiServicesInternal::EndpointDiscoveryFilterRequestsEndpointInfoNotification(filter))
            {
                SendEndpointInfoNotification();
            }

            if (::WindowsMidiServicesInternal::EndpointDiscoveryFilterRequestsDeviceIdentityNotification(filter))
            {
                SendDeviceIdentityNotification();
            }

            if (::WindowsMidiServicesInternal::EndpointDiscoveryFilterRequestsEndpointNameNotification(filter))
            {
                SendTextNotification(
                    MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_NAME_NOTIFICATION, -1, m_endpointName);
            }

            if (::WindowsMidiServicesInternal::EndpointDiscoveryFilterRequestsProductInstanceIdNotification(filter))
            {
                SendTextNotification(
                    MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_PRODUCT_INSTANCE_ID_NOTIFICATION,
                    -1,
                    m_productInstanceId);
            }

            if (::WindowsMidiServicesInternal::EndpointDiscoveryFilterRequestsStreamConfigurationNotification(filter))
            {
                SendStreamConfigurationNotification();
            }

            return;
        }

        if (::WindowsMidiServicesInternal::MessageIsFunctionBlockDiscoveryRequest(word0))
        {
            const uint8_t requested =
                ::WindowsMidiServicesInternal::GetFunctionBlockNumberFromFunctionBlockDiscoveryRequestFirstWord(word0);

            if (requested != MIDI_STREAM_MESSAGE_FUNCTION_BLOCK_REQUEST_ALL_FUNCTION_BLOCKS &&
                requested != SynthEndpoint::FunctionBlockNumber)
            {
                m_stats.Ignored++;
                return;
            }

            const uint8_t filter =
                ::WindowsMidiServicesInternal::GetFunctionBlockDiscoveryMessageFilterFlagsFromFirstWord(word0);

            if (::WindowsMidiServicesInternal::FunctionBlockDiscoveryFilterRequestsInfoNotification(filter))
            {
                SendFunctionBlockInfoNotification();
            }

            if (::WindowsMidiServicesInternal::FunctionBlockDiscoveryFilterRequestsNameNotification(filter))
            {
                SendTextNotification(
                    MIDI_STREAM_MESSAGE_STATUS_FUNCTION_BLOCK_NAME_NOTIFICATION,
                    SynthEndpoint::FunctionBlockNumber,
                    m_endpointName);
            }

            return;
        }

        if (::WindowsMidiServicesInternal::MessageIsStreamConfigurationRequest(word0))
        {
            // The requested protocol is accepted as-is. This is a software endpoint with no wire
            // between it and the host, so there is nothing it cannot speak.
            SendStreamConfigurationNotification();
            return;
        }

        m_stats.Ignored++;
    }

    void UmpDispatcher::SendEndpointInfoNotification() noexcept
    {
        uint32_t word0{ 0 };

        ::WindowsMidiServicesInternal::SetUmpMessageType(word0, MIDI_STREAM_MESSAGE_UMP_MESSAGE_TYPE);
        ::WindowsMidiServicesInternal::SetUmpStreamMessageForm(word0, MIDI_STREAM_MESSAGE_STANDARD_FORM0);
        ::WindowsMidiServicesInternal::SetUmpStreamMessageStatus(word0, MIDI_STREAM_MESSAGE_STATUS_ENDPOINT_INFO_NOTIFICATION);
        ::WindowsMidiServicesInternal::SetMidiWordMostSignificantByte3(word0, MIDI_PREFERRED_UMP_VERSION_MAJOR);
        ::WindowsMidiServicesInternal::SetMidiWordMostSignificantByte4(word0, MIDI_PREFERRED_UMP_VERSION_MINOR);

        // Static function blocks: this endpoint is one synthesizer and its shape never changes.
        uint32_t word1 = 0x80000000;

        word1 |= static_cast<uint32_t>(SynthEndpoint::FunctionBlockCount) << 24;

        // Both protocols, because the dispatcher decodes MIDI 1.0 and MIDI 2.0 channel voice
        // messages alike. No jitter reduction timestamps in either direction yet.
        word1 |= 0x0100 | 0x0200;

        SendStreamMessage(word0, word1, MIDI_RESERVED_WORD, MIDI_RESERVED_WORD);
    }

    void UmpDispatcher::SendDeviceIdentityNotification() noexcept
    {
        if (!m_identity.IsConfigured())
        {
            return;
        }

        uint32_t word0{ 0 };

        ::WindowsMidiServicesInternal::SetUmpMessageType(word0, MIDI_STREAM_MESSAGE_UMP_MESSAGE_TYPE);
        ::WindowsMidiServicesInternal::SetUmpStreamMessageForm(word0, MIDI_STREAM_MESSAGE_STANDARD_FORM0);
        ::WindowsMidiServicesInternal::SetUmpStreamMessageStatus(word0, MIDI_STREAM_MESSAGE_STATUS_DEVICE_IDENTITY_NOTIFICATION);

        ::WindowsMidiServicesInternal::DeviceIdentityFields identity{};
        identity.ManufacturerSysExIdByte1 = m_identity.ManufacturerSysExId[0];
        identity.ManufacturerSysExIdByte2 = m_identity.ManufacturerSysExId[1];
        identity.ManufacturerSysExIdByte3 = m_identity.ManufacturerSysExId[2];
        identity.DeviceFamilyLsb = static_cast<uint8_t>(m_identity.FamilyCode & 0x7F);
        identity.DeviceFamilyMsb = static_cast<uint8_t>((m_identity.FamilyCode >> 7) & 0x7F);
        identity.DeviceFamilyModelNumberLsb = static_cast<uint8_t>(m_identity.FamilyMemberCode & 0x7F);
        identity.DeviceFamilyModelNumberMsb = static_cast<uint8_t>((m_identity.FamilyMemberCode >> 7) & 0x7F);
        identity.SoftwareRevisionLevelByte1 = m_identity.SoftwareRevision[0];
        identity.SoftwareRevisionLevelByte2 = m_identity.SoftwareRevision[1];
        identity.SoftwareRevisionLevelByte3 = m_identity.SoftwareRevision[2];
        identity.SoftwareRevisionLevelByte4 = m_identity.SoftwareRevision[3];

        uint32_t word1{ 0 };
        uint32_t word2{ 0 };
        uint32_t word3{ 0 };

        ::WindowsMidiServicesInternal::BuildDeviceIdentityNotificationWords(identity, word1, word2, word3);

        SendStreamMessage(word0, word1, word2, word3);
    }

    void UmpDispatcher::SendStreamConfigurationNotification() noexcept
    {
        // Protocol 2 is MIDI 2.0. There is no wire between this endpoint and the host, so whatever
        // was asked for is what it will speak.
        constexpr uint8_t midi2Protocol = 0x02;

        const uint32_t word0 = ::WindowsMidiServicesInternal::BuildStreamConfigurationNotificationFirstWord(
            midi2Protocol, false, false);

        SendStreamMessage(word0, MIDI_RESERVED_WORD, MIDI_RESERVED_WORD, MIDI_RESERVED_WORD);
    }

    void UmpDispatcher::SendFunctionBlockInfoNotification() noexcept
    {
        uint32_t word0{ 0 };

        ::WindowsMidiServicesInternal::SetUmpMessageType(word0, MIDI_STREAM_MESSAGE_UMP_MESSAGE_TYPE);
        ::WindowsMidiServicesInternal::SetUmpStreamMessageForm(word0, MIDI_STREAM_MESSAGE_STANDARD_FORM0);
        ::WindowsMidiServicesInternal::SetUmpStreamMessageStatus(word0, MIDI_STREAM_MESSAGE_STATUS_FUNCTION_BLOCK_INFO_NOTIFICATION);

        // Active, then the block number in the low seven bits of the same byte.
        word0 |= 0x00008000;
        word0 |= static_cast<uint32_t>(SynthEndpoint::FunctionBlockNumber & 0x7F) << 8;

        constexpr uint32_t uiHintReceiver = 0x1;
        constexpr uint32_t directionBidirectional = 0x3;

        // The direction is bidirectional because the synthesizer answers MIDI-CI on the same block
        // it receives notes on, but to the user it is a tone generator, so an application listing
        // controllers to play from should not offer it.
        word0 |= uiHintReceiver << 4;
        word0 |= directionBidirectional;

        uint32_t word1 = static_cast<uint32_t>(SynthEndpoint::FirstGroupIndex) << 24;

        word1 |= static_cast<uint32_t>(SynthEndpoint::GroupCount) << 16;

        // MIDI-CI version 1.2, and no SysEx8 streams.
        word1 |= static_cast<uint32_t>(0x02) << 8;

        SendStreamMessage(word0, word1, MIDI_RESERVED_WORD, MIDI_RESERVED_WORD);
    }

    _Use_decl_annotations_
    void UmpDispatcher::SendTextNotification(
        uint16_t status,
        int functionBlockNumber,
        const char* text) noexcept
    {
        if (text == nullptr || text[0] == '\0')
        {
            return;
        }

        const bool isFunctionBlockText = (functionBlockNumber >= 0);

        // The function block number takes the byte the first text character would have used, which
        // is also why a block name gets fewer bytes in total than an endpoint name.
        const size_t bytesPerPacket = isFunctionBlockText
            ? MIDI_STREAM_MESSAGE_FUNCTION_BLOCK_NAME_CHARACTERS_PER_PACKET
            : MIDI_STREAM_MESSAGE_ENDPOINT_NAME_CHARACTERS_PER_PACKET;

        const size_t maximumBytes = isFunctionBlockText
            ? MIDI_STREAM_MESSAGE_FUNCTION_BLOCK_NAME_MAX_LENGTH
            : MIDI_STREAM_MESSAGE_ENDPOINT_NAME_MAX_LENGTH;

        const size_t length = strnlen(text, maximumBytes);
        const size_t packetCount = (length + bytesPerPacket - 1) / bytesPerPacket;

        for (size_t packet = 0; packet < packetCount; packet++)
        {
            uint8_t form = MIDI_STREAM_MESSAGE_MULTI_FORM_COMPLETE;

            if (packetCount > 1)
            {
                if (packet == 0)
                {
                    form = MIDI_STREAM_MESSAGE_MULTI_FORM_START;
                }
                else if (packet == packetCount - 1)
                {
                    form = MIDI_STREAM_MESSAGE_MULTI_FORM_END;
                }
                else
                {
                    form = MIDI_STREAM_MESSAGE_MULTI_FORM_CONTINUE;
                }
            }

            uint32_t words[4]{ 0, 0, 0, 0 };

            ::WindowsMidiServicesInternal::SetUmpMessageType(words[0], MIDI_STREAM_MESSAGE_UMP_MESSAGE_TYPE);
            ::WindowsMidiServicesInternal::SetUmpStreamMessageForm(words[0], form);
            ::WindowsMidiServicesInternal::SetUmpStreamMessageStatus(words[0], status);

            // Byte two of the first word is either the block number or the first text byte, and
            // everything after it is text regardless.
            size_t byteIndex = isFunctionBlockText ? 3 : 2;

            if (isFunctionBlockText)
            {
                words[0] |= static_cast<uint32_t>(functionBlockNumber & 0x7F) << 8;
            }

            for (size_t i = 0; i < bytesPerPacket; i++)
            {
                const size_t sourceIndex = packet * bytesPerPacket + i;

                if (sourceIndex >= length)
                {
                    break;
                }

                const auto value = static_cast<uint32_t>(
                    static_cast<uint8_t>(text[sourceIndex]));

                const size_t wordIndex = byteIndex / 4;
                const size_t shift = 24 - 8 * (byteIndex % 4);

                words[wordIndex] |= value << shift;
                byteIndex++;
            }

            SendStreamMessage(words[0], words[1], words[2], words[3]);
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::SendIdentityReply(uint8_t requestedDeviceId) noexcept
    {
        // Answering with an identifier that is not ours would be worse than not answering.
        if (m_output == nullptr || !m_identity.IsConfigured())
        {
            m_stats.Ignored++;
            return;
        }

        const uint8_t deviceId = (requestedDeviceId == 0x7F) ? m_identity.DeviceId : requestedDeviceId;

        // A manufacturer identifier is one byte, or three bytes when the first is zero.
        const bool extendedId = (m_identity.ManufacturerSysExId[0] == 0);

        // Sized well past the fifteen bytes this builds, so adding a field later cannot overflow.
        uint8_t payload[32]{};
        size_t total = 0;

        payload[total++] = 0x7E;
        payload[total++] = static_cast<uint8_t>(deviceId & 0x7F);
        payload[total++] = 0x06;
        payload[total++] = 0x02;

        payload[total++] = m_identity.ManufacturerSysExId[0];

        if (extendedId)
        {
            payload[total++] = m_identity.ManufacturerSysExId[1];
            payload[total++] = m_identity.ManufacturerSysExId[2];
        }

        payload[total++] = static_cast<uint8_t>(m_identity.FamilyCode & 0x7F);
        payload[total++] = static_cast<uint8_t>((m_identity.FamilyCode >> 7) & 0x7F);
        payload[total++] = static_cast<uint8_t>(m_identity.FamilyMemberCode & 0x7F);
        payload[total++] = static_cast<uint8_t>((m_identity.FamilyMemberCode >> 7) & 0x7F);

        for (const auto revision : m_identity.SoftwareRevision)
        {
            payload[total++] = revision & 0x7F;
        }

        SendSysEx7(payload, total);

        m_stats.IdentityRepliesSent++;
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleGlobalParameterControl(const uint8_t* message, size_t size) noexcept
    {
        // 7F <device> 04 05 <slot path length> <parameter id width> <value width> <slot path...>
        // then parameter and value pairs. Only the widths GM2 defines for reverb and chorus are
        // handled; anything else is left alone rather than guessed at.
        constexpr size_t HeaderSize = 7;

        if (size < HeaderSize + 2)
        {
            m_stats.Ignored++;
            return;
        }

        const size_t slotPathLength = message[4];
        const size_t parameterWidth = message[5];
        const size_t valueWidth = message[6];

        if (slotPathLength != 1 || parameterWidth != 1 || valueWidth != 1)
        {
            m_stats.Ignored++;
            return;
        }

        const size_t slotPathOffset = HeaderSize;

        if (size <= slotPathOffset)
        {
            m_stats.Ignored++;
            return;
        }

        // GM2 slot 1 is reverb, slot 2 is chorus.
        const uint8_t slot = message[slotPathOffset];

        IAudioEffect* effect = nullptr;

        if (slot == 0x01)
        {
            effect = m_engine->Reverb();
        }
        else if (slot == 0x02)
        {
            effect = m_engine->Chorus();
        }

        if (effect == nullptr)
        {
            m_stats.Ignored++;
            return;
        }

        for (size_t offset = slotPathOffset + 1; offset + 1 < size; offset += 2)
        {
            const uint8_t parameter = message[offset] & 0x7F;
            const double normalized = static_cast<double>(message[offset + 1] & 0x7F) / 127.0;

            switch (parameter)
            {
            case 0x00:
                // Type selects a preset character; mapped onto damping, which is what actually
                // distinguishes the GM2 reverb types audibly.
                effect->SetParameter(AudioEffectParameter::Damping, normalized);
                break;

            case 0x01:
                // Time, scaled across the useful range rather than the full parameter range.
                effect->SetParameter(AudioEffectParameter::Time, 0.2 + normalized * 4.0);
                break;

            default:
                break;
            }
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleMidiCi(const uint8_t* message, size_t size) noexcept
    {
        namespace ci = WindowsMidiServicesCapabilityInquiry;

        ci::ParsedMessage parsed{};

        if (ci::Parse(message, size, parsed) != ci::ParseStatus::Ok)
        {
            m_stats.Malformed++;
            return;
        }

        // Big enough for every reply the responder can produce, so growing one of them cannot
        // quietly turn into a ReplyBufferTooSmall at run time.
        uint8_t reply[(std::max)({
            ci::DiscoveryReplyByteCount,
            ci::InvalidateMuidByteCount,
            ci::AcknowledgmentFixedByteCount,
            ci::PropertyExchangeCapabilitiesByteCount,
            ci::ProcessInquiryCapabilitiesReplyByteCount,
            ci::EndpointReplyFixedByteCount + ci::ProductInstanceIdMaximumByteCount })]{};

        size_t replyBytes{ 0 };

        // A replacement handed over since the last message is this message's to answer with.
        TakeUpReplacementMuid();

        if (Feature_Servicing_MIDI2SynthDrumNoteMapProfile::IsEnabled())
        {
            if (HandleProfileMessage(parsed))
            {
                return;
            }
        }

        const auto action = m_responder.ProcessMessage(parsed, reply, sizeof(reply), &replyBytes);

        // The responder withdraws its own identifier on an invalidation or a collision, and other
        // threads have to know: the host makes the replacement, and every reply carries it.
        PublishMuid();

        switch (action)
        {
        case ci::ResponderAction::Replied:
            // An identity we were never given would go out as a device claiming to be nothing.
            if (!m_identity.IsConfigured() || m_output == nullptr)
            {
                m_stats.Ignored++;
                return;
            }

            SendSysEx7(reply, replyBytes);
            m_stats.DiscoveryRepliesSent++;
            return;

        case ci::ResponderAction::MuidInvalidated:
            m_stats.MuidInvalidations++;
            return;

        case ci::ResponderAction::MuidCollision:
            // The withdrawal goes out even though our identifier is already gone: the other device
            // holding it has to hear about it too. The host generates the replacement.
            m_stats.MuidInvalidations++;

            if (m_output != nullptr)
            {
                SendSysEx7(reply, replyBytes);
            }

            return;

        case ci::ResponderAction::InitiatorMuidInvalidated:
            if (parsed.TargetMuid != 0)
            {
                m_invalidatedInitiatorMuid.store(parsed.TargetMuid, std::memory_order_release);
            }
            return;

        case ci::ResponderAction::PropertyDataRequested:
            ParkPropertyRequest(parsed, message, false);
            return;

        case ci::ResponderAction::PropertySubscriptionRequested:
            ParkPropertyRequest(parsed, message, true);
            return;

        case ci::ResponderAction::MidiMessageReportRequested:
            ParkMessageReport(parsed);
            return;

        default:
            m_stats.Ignored++;
            return;
        }
    }

    _Use_decl_annotations_
    bool UmpDispatcher::HandleProfileMessage(const WindowsMidiServicesCapabilityInquiry::ParsedMessage& parsed) noexcept
    {
        namespace ci = WindowsMidiServicesCapabilityInquiry;

        switch (parsed.Type)
        {
        case ci::MessageType::ProfileInquiry:
        case ci::MessageType::SetProfileOn:
        case ci::MessageType::SetProfileOff:
        case ci::MessageType::ProfileDetailsInquiry:
            break;

        default:
            return false;
        }

        const auto muid = m_responder.Muid();

        // Addressed the way the shared responder requires: to us or to everyone, and never a
        // conversation between two other devices. An identity we were never given would go out
        // as a device claiming to be nothing.
        if (muid == 0 || m_output == nullptr || !m_identity.IsConfigured() ||
            parsed.SourceMuid == muid ||
            (parsed.DestinationMuid != muid && parsed.DestinationMuid != ci::MuidBroadcast))
        {
            m_stats.Ignored++;
            return true;
        }

        if (parsed.Type == ci::MessageType::ProfileInquiry)
        {
            if (parsed.DeviceId == ci::DeviceIdFunctionBlock)
            {
                // M2-102-U section 2.4: each channel's profiles on that channel first, then a reply
                // to the function block, which has none of its own, to say nothing more follows.
                for (uint8_t channel = 0; channel < MidiChannelCount; channel++)
                {
                    if (DrumKitOnChannel(channel) != nullptr)
                    {
                        SendProfileInquiryReply(channel, parsed.SourceMuid, true);
                    }
                }

                SendProfileInquiryReply(ci::DeviceIdFunctionBlock, parsed.SourceMuid, false);
            }
            else
            {
                SendProfileInquiryReply(parsed.DeviceId, parsed.SourceMuid, DrumKitOnChannel(parsed.DeviceId) != nullptr);
            }

            return true;
        }

        if (!parsed.HasProfileFields || !parsed.Profile.HasProfileId)
        {
            m_stats.Malformed++;
            return true;
        }

        // The level, the fifth byte, is left out: an initiator may ask for any level.
        const bool isDrumNoteMap = std::equal(
            parsed.Profile.ProfileId, parsed.Profile.ProfileId + ci::ProfileIdByteCount - 1, DrumNoteMapProfileId);

        const auto kit = isDrumNoteMap ? DrumKitOnChannel(parsed.DeviceId) : nullptr;

        if (kit == nullptr)
        {
            SendProfileNak(parsed, NakStatusProfileNotSupported);
            return true;
        }

        uint8_t buffer[64]{};
        uint8_t features[DrumNoteMapFeaturesBytes]{};

        ci::ProfileMessageFields fields{};
        fields.DeviceId = parsed.DeviceId;
        fields.SourceMuid = muid;
        std::copy(std::begin(DrumNoteMapProfileId), std::end(DrumNoteMapProfileId), fields.ProfileId);
        fields.MessageVersion = ci::ReplyVersionFor(parsed.VersionFormat);

        if (parsed.Type == ci::MessageType::ProfileDetailsInquiry)
        {
            if (!parsed.Profile.HasInquiryTarget || parsed.Profile.InquiryTarget != DrumNoteMapFeaturesTarget)
            {
                SendProfileNak(parsed, NakStatusNak);
                return true;
            }

            DrumNoteMapFeatures(*kit, features);

            fields.Type = ci::MessageType::ProfileDetailsInquiryReply;
            fields.DestinationMuid = parsed.SourceMuid;
            fields.InquiryTarget = DrumNoteMapFeaturesTarget;
            fields.Data = features;
            fields.DataByteCount = static_cast<uint32_t>(DrumNoteMapFeaturesBytes);
        }
        else
        {
            // The map comes with the drum kit, so it is on for as long as the channel plays one and
            // can't be turned off. M2-101-UM section 7.10: a device that can't comply with Set
            // Profile Off says the profile is still on.
            fields.Type = ci::MessageType::ProfileEnabledReport;
            fields.DestinationMuid = ci::MuidBroadcast;
            fields.ChannelCount = 1;
        }

        const auto written = ci::BuildProfileMessage(fields, buffer, sizeof(buffer));

        if (written == 0)
        {
            m_stats.Ignored++;
            return true;
        }

        SendSysEx7(buffer, written);
        return true;
    }

    _Use_decl_annotations_
    void UmpDispatcher::SendProfileInquiryReply(uint8_t deviceId, uint32_t destinationMuid, bool drumNoteMap) noexcept
    {
        namespace ci = WindowsMidiServicesCapabilityInquiry;

        uint8_t buffer[64]{};

        const auto written = ci::BuildProfileInquiryReply(
            deviceId, m_responder.Muid(), destinationMuid,
            drumNoteMap ? DrumNoteMapProfileId : nullptr, drumNoteMap ? 1 : 0,
            nullptr, 0,
            buffer, sizeof(buffer));

        if (written == 0)
        {
            m_stats.Ignored++;
            return;
        }

        SendSysEx7(buffer, written);
    }

    _Use_decl_annotations_
    void UmpDispatcher::SendProfileNak(const WindowsMidiServicesCapabilityInquiry::ParsedMessage& parsed, uint8_t statusCode) noexcept
    {
        namespace ci = WindowsMidiServicesCapabilityInquiry;

        ci::AcknowledgmentFields fields{};
        fields.OriginalMessageType = static_cast<uint8_t>(parsed.Type);
        fields.StatusCode = statusCode;

        if (parsed.HasProfileFields && parsed.Profile.HasProfileId)
        {
            std::copy(std::begin(parsed.Profile.ProfileId), std::end(parsed.Profile.ProfileId), fields.Details);
        }

        uint8_t buffer[ci::AcknowledgmentFixedByteCount]{};

        const auto written = ci::BuildAcknowledgment(
            ci::MessageType::Nak, parsed.DeviceId, m_responder.Muid(), parsed.SourceMuid,
            fields, nullptr, 0, buffer, sizeof(buffer));

        if (written == 0)
        {
            m_stats.Ignored++;
            return;
        }

        SendSysEx7(buffer, written);
    }

    _Use_decl_annotations_
    const DlsInstrument* UmpDispatcher::DrumKitOnChannel(uint8_t midiChannel) const noexcept
    {
        if (m_engine == nullptr || midiChannel >= MidiChannelCount)
        {
            return nullptr;
        }

        // GS Receive Channel can move a part to another MIDI channel, so this asks which parts act
        // on the channel rather than assuming the part with the same number does.
        const auto receiving = m_engine->EngineChannelsReceiving(midiChannel);

        for (uint8_t channel = 0; channel < MidiChannelCount; channel++)
        {
            if ((receiving & (1u << channel)) == 0)
            {
                continue;
            }

            const auto state = m_engine->ChannelState(channel);

            if (!state.PlaysDrumKit)
            {
                continue;
            }

            // Whether a channel plays a kit is known from power-up, but the engine only finds the
            // instrument once it is set up with the sound set, which waits for an audio device. Until
            // then the kit is looked up the same way the engine will.
            const DlsInstrument* kit = state.Instrument;

            if (kit == nullptr && m_soundSet != nullptr && !m_soundSet->Instruments().empty())
            {
                kit = SynthEngine::FindPlayableInstrument(*m_soundSet, state.VariationBank, state.Program, true);
            }

            if (kit != nullptr && kit->IsDrumKit)
            {
                return kit;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    void UmpDispatcher::DrumNoteMapFeatures(const DlsInstrument& kit, uint8_t* features) noexcept
    {
        std::fill(features, features + DrumNoteMapFeaturesBytes, uint8_t{ 0 });

        features[0] = DrumNoteMapSupportsPerNoteControllers;

        // M2-125-UM table 11: bytes 2 to 10 hold seven notes each, lowest note in bit 0. A note
        // has a sound when a region of the kit covers it.
        for (uint8_t note = DrumNoteMapFirstNote; note <= DrumNoteMapLastNote; note++)
        {
            const bool sounds = std::any_of(kit.Regions.begin(), kit.Regions.end(),
                [note](const DlsRegion& region) { return note >= region.KeyLow && note <= region.KeyHigh; });

            if (sounds)
            {
                const auto index = static_cast<size_t>(note - DrumNoteMapFirstNote);
                features[1 + index / 7] |= static_cast<uint8_t>(1u << (index % 7));
            }
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::ParkPropertyRequest(
        const WindowsMidiServicesCapabilityInquiry::ParsedMessage& parsed,
        const uint8_t* message,
        bool isSubscription) noexcept
    {
        const auto headerBytes = parsed.PropertyExchange.HeaderByteCount;

        if (headerBytes > MaxPropertyHeaderBytes)
        {
            m_stats.Ignored++;
            return;
        }

        // Still holding the previous request. Dropping this one is correct: an initiator retries,
        // and overwriting would corrupt what the worker is already reading.
        if (m_propertyRequestPending.load(std::memory_order_acquire))
        {
            m_stats.Ignored++;
            return;
        }

        m_propertyRequest.InitiatorMuid = parsed.SourceMuid;
        m_propertyRequest.RequestId = parsed.PropertyExchange.RequestId;
        m_propertyRequest.HeaderByteCount = headerBytes;
        m_propertyRequest.IsSubscription = isSubscription;

        for (uint16_t i = 0; i < headerBytes; i++)
        {
            m_propertyRequest.Header[i] = message[parsed.PropertyExchange.HeaderOffset + i];
        }

        m_propertyRequestPending.store(true, std::memory_order_release);

        m_stats.PropertyRequests++;
    }

    _Use_decl_annotations_
    bool UmpDispatcher::TakePendingPropertyRequest(PendingPropertyRequest& request) noexcept
    {
        if (!m_propertyRequestPending.load(std::memory_order_acquire))
        {
            return false;
        }

        request = m_propertyRequest;

        m_propertyRequestPending.store(false, std::memory_order_release);

        return true;
    }

    _Use_decl_annotations_
    bool UmpDispatcher::TakeInvalidatedInitiatorMuid(uint32_t& muid) noexcept
    {
        muid = m_invalidatedInitiatorMuid.exchange(0, std::memory_order_acq_rel);

        return muid != 0;
    }

    _Use_decl_annotations_
    void UmpDispatcher::ParkMessageReport(const WindowsMidiServicesCapabilityInquiry::ParsedMessage& parsed) noexcept
    {
        // Same as a property request: the initiator retries, and overwriting would corrupt the
        // snapshot the worker is reading.
        if (m_messageReportPending.load(std::memory_order_acquire))
        {
            m_stats.Ignored++;
            return;
        }

        m_messageReport.InitiatorMuid = parsed.SourceMuid;
        m_messageReport.DeviceId = parsed.DeviceId;
        m_messageReport.MessageVersion = WindowsMidiServicesCapabilityInquiry::ReplyVersionFor(parsed.VersionFormat);
        m_messageReport.Requested = parsed.MidiMessageReport;

        for (uint8_t channel = 0; channel < MidiChannelCount; channel++)
        {
            m_messageReport.Channels[channel] = m_engine->ChannelState(channel);
        }

        m_messageReportPending.store(true, std::memory_order_release);

        m_stats.MessageReportRequests++;
    }

    _Use_decl_annotations_
    bool UmpDispatcher::TakePendingMessageReport(PendingMessageReport& report) noexcept
    {
        if (!m_messageReportPending.load(std::memory_order_acquire))
        {
            return false;
        }

        report = m_messageReport;

        m_messageReportPending.store(false, std::memory_order_release);

        return true;
    }

    _Use_decl_annotations_
    void UmpDispatcher::WriteMidiMessageReport(
        const PendingMessageReport& report,
        uint8_t group,
        uint32_t sourceMuid,
        IUmpOutput& output) noexcept
    {
        namespace ci = WindowsMidiServicesCapabilityInquiry;

        // What this synthesizer can report. No MIDI message sets any system state here, and
        // M2-101-UM lets a responder leave out notes it cannot report.
        constexpr uint8_t ReportableChannelControllers =
            ci::ChannelControllerPitchBend |
            ci::ChannelControllerControlChange |
            ci::ChannelControllerRegistered |
            ci::ChannelControllerProgramChange;

        ci::MidiMessageReportFields reported{};
        reported.ChannelControllerMessages =
            report.Requested.ChannelControllerMessages & ReportableChannelControllers;

        uint8_t sysex[(std::max)(ci::MidiMessageReportReplyByteCount, ci::MidiMessageReportEndByteCount)]{};

        PacketizeSysEx7(output, group, sysex, ci::BuildMidiMessageReportReply(
            report.DeviceId, sourceMuid, report.InitiatorMuid, reported, sysex, sizeof(sysex), report.MessageVersion));

        // Data control 0x00 asks only what could be reported, and the reply has already said that.
        if (report.Requested.MessageDataControl != ci::MessageDataControlNone)
        {
            const bool onlyChanged = report.Requested.MessageDataControl == ci::MessageDataControlNonDefault;
            const SynthChannelState powerUp{};

            // A channel is reported alone. The group and the function block are the same sixteen
            // channels here, and they go out one whole channel after another.
            const bool oneChannel = report.DeviceId < MidiChannelCount;
            const uint8_t firstChannel = oneChannel ? report.DeviceId : 0;
            const uint8_t lastChannel = oneChannel ? report.DeviceId : static_cast<uint8_t>(MidiChannelCount - 1);

            for (uint8_t channel = firstChannel; channel <= lastChannel; channel++)
            {
                const auto& state = report.Channels[channel];

                const auto send = [&](uint8_t status, uint8_t index1, uint8_t index2, uint32_t value) noexcept
                {
                    const uint32_t words[2] =
                    {
                        (MessageTypeMidi2ChannelVoice << 28) |
                        (static_cast<uint32_t>(group & 0xF) << 24) |
                        (static_cast<uint32_t>(status) << 20) |
                        (static_cast<uint32_t>(channel) << 16) |
                        (static_cast<uint32_t>(index1) << 8) |
                        index2,

                        value,
                    };

                    output.SendUmp(words, 2);
                };

                // The families go in the order of their bits in the inquiry.
                if ((reported.ChannelControllerMessages & ci::ChannelControllerPitchBend) != 0)
                {
                    const auto value = PitchBendTo32(state.PitchBendNormalized);

                    if (!onlyChanged || value != PitchBendTo32(powerUp.PitchBendNormalized))
                    {
                        send(StatusPitchBend, 0, 0, value);
                    }
                }

                if ((reported.ChannelControllerMessages & ci::ChannelControllerControlChange) != 0)
                {
                    const struct
                    {
                        uint8_t Index;
                        uint32_t Value;
                        uint32_t PowerUp;
                    } controllers[] =
                    {
                        { 1, UnipolarTo32(state.Modulation), UnipolarTo32(powerUp.Modulation) },
                        { 7, UnipolarTo32(state.Volume), UnipolarTo32(powerUp.Volume) },
                        { 10, PanTo32(state.PanOffset), PanTo32(powerUp.PanOffset) },
                        { 11, UnipolarTo32(state.Expression), UnipolarTo32(powerUp.Expression) },
                        { 64, state.SustainPedal ? 0xFFFFFFFFu : 0u, powerUp.SustainPedal ? 0xFFFFFFFFu : 0u },
                        { 91, UnipolarTo32(state.ReverbSend), UnipolarTo32(powerUp.ReverbSend) },
                        { 93, UnipolarTo32(state.ChorusSend), UnipolarTo32(powerUp.ChorusSend) },
                    };

                    // The bend, these, three registered controllers and the program.
                    static_assert(sizeof(controllers) / sizeof(controllers[0]) + 5 == MidiMessageReportMessagesPerChannel);

                    for (const auto& controller : controllers)
                    {
                        if (!onlyChanged || controller.Value != controller.PowerUp)
                        {
                            send(StatusControlChange, controller.Index, 0, controller.Value);
                        }
                    }
                }

                if ((reported.ChannelControllerMessages & ci::ChannelControllerRegistered) != 0)
                {
                    // Bank 0: pitch bend sensitivity, fine tuning and coarse tuning, in index order.
                    const struct
                    {
                        uint32_t Value;
                        uint32_t PowerUp;
                    } registered[] =
                    {
                        {
                            PitchBendSensitivityTo32(state.PitchBendRangeMsb, state.PitchBendRangeLsb),
                            PitchBendSensitivityTo32(powerUp.PitchBendRangeMsb, powerUp.PitchBendRangeLsb)
                        },
                        { FineTuningTo32(state.FineTuneCents), FineTuningTo32(powerUp.FineTuneCents) },
                        { CoarseTuningTo32(state.CoarseTuneSemitones), CoarseTuningTo32(powerUp.CoarseTuneSemitones) },
                    };

                    for (uint8_t index = 0; index < static_cast<uint8_t>(sizeof(registered) / sizeof(registered[0])); index++)
                    {
                        if (!onlyChanged || registered[index].Value != registered[index].PowerUp)
                        {
                            send(StatusRegisteredController, 0, index, registered[index].Value);
                        }
                    }
                }

                if ((reported.ChannelControllerMessages & ci::ChannelControllerProgramChange) != 0)
                {
                    if (!onlyChanged ||
                        state.Program != powerUp.Program ||
                        state.BankMsb != powerUp.BankMsb ||
                        state.BankLsb != powerUp.BankLsb)
                    {
                        // Option flag 0x01 says the bank is valid, so the bank goes back too.
                        send(StatusProgramChange, 0, 0x01,
                            (static_cast<uint32_t>(state.Program & 0x7F) << 24) |
                            (static_cast<uint32_t>(state.BankMsb & 0x7F) << 8) |
                            (state.BankLsb & 0x7F));
                    }
                }
            }
        }

        PacketizeSysEx7(output, group, sysex, ci::BuildMidiMessageReportEnd(
            report.DeviceId, sourceMuid, report.InitiatorMuid, sysex, sizeof(sysex), report.MessageVersion));
    }

    _Use_decl_annotations_
    void UmpDispatcher::ConfigureResponder(uint32_t muid) noexcept
    {
        namespace ci = WindowsMidiServicesCapabilityInquiry;

        ci::ResponderConfig config{};

        config.Muid = muid & 0x0FFFFFFF;

        config.ManufacturerSysExId[0] = m_identity.ManufacturerSysExId[0];
        config.ManufacturerSysExId[1] = m_identity.ManufacturerSysExId[1];
        config.ManufacturerSysExId[2] = m_identity.ManufacturerSysExId[2];

        config.DeviceFamily = m_identity.FamilyCode;
        config.DeviceFamilyModelNumber = m_identity.FamilyMemberCode;

        for (size_t i = 0; i < 4; i++)
        {
            config.SoftwareRevisionLevel[i] = m_identity.SoftwareRevision[i];
        }

        config.ReceivableMaximumSysExSize = MaxSysExBytes;
        config.FunctionBlockNumber = SynthEndpoint::FunctionBlockNumber;

        if (Feature_Servicing_MIDI2SynthDrumNoteMapProfile::IsEnabled())
        {
            config.CapabilityCategories = ci::CategoryProfileConfiguration;
        }

        config.SupportsPropertyExchange = true;
        config.SupportsProcessInquiry = true;

        const size_t productInstanceIdBytes =
            strnlen(m_productInstanceId, ci::ProductInstanceIdMaximumByteCount);

        for (size_t i = 0; i < productInstanceIdBytes; i++)
        {
            config.ProductInstanceId[i] = static_cast<uint8_t>(m_productInstanceId[i]);
        }

        config.ProductInstanceIdByteCount = static_cast<uint8_t>(productInstanceIdBytes);

        m_responder.Initialize(config);

        // Set up before anything is dispatched, so a replacement handed over before now is settled:
        // the callers pass Muid(), which already reports it.
        m_replacementMuid.store(0, std::memory_order_release);
        PublishMuid();
    }

    _Use_decl_annotations_
    void UmpDispatcher::SendSysEx7(const uint8_t* payload, size_t total) noexcept
    {
        if (m_output == nullptr || total == 0)
        {
            return;
        }

        PacketizeSysEx7(*m_output, m_group, payload, total);
    }

    _Use_decl_annotations_
    void UmpDispatcher::PacketizeSysEx7(
        IUmpOutput& output, uint8_t group, const uint8_t* payload, size_t total) noexcept
    {
        if (total == 0)
        {
            return;
        }

        constexpr size_t BytesPerPacket = 6;

        for (size_t offset = 0; offset < total; offset += BytesPerPacket)
        {
            const auto count = static_cast<uint8_t>((std::min)(BytesPerPacket, total - offset));
            const bool isFirst = (offset == 0);
            const bool isLast = (offset + count >= total);

            // 0 complete, 1 start, 2 continue, 3 end.
            const uint8_t status =
                (isFirst && isLast) ? 0 : isFirst ? 1 : isLast ? 3 : 2;

            uint8_t bytes[BytesPerPacket]{};

            for (uint8_t i = 0; i < count; i++)
            {
                bytes[i] = payload[offset + i];
            }

            const uint32_t words[2] =
            {
                (3u << 28) |
                (static_cast<uint32_t>(group) << 24) |
                (static_cast<uint32_t>(status) << 20) |
                (static_cast<uint32_t>(count) << 16) |
                (static_cast<uint32_t>(bytes[0]) << 8) |
                bytes[1],

                (static_cast<uint32_t>(bytes[2]) << 24) |
                (static_cast<uint32_t>(bytes[3]) << 16) |
                (static_cast<uint32_t>(bytes[4]) << 8) |
                bytes[5],
            };

            output.SendUmp(words, 2);
        }
    }

    _Use_decl_annotations_
    uint32_t UmpDispatcher::PacketWordCount(uint32_t firstWord) noexcept
    {
        switch (MessageType(firstWord))
        {
        case 0x0: case 0x1: case 0x2: case 0x6: case 0x7:
            return 1;
        case 0x3: case 0x4: case 0x8: case 0x9: case 0xA:
            return 2;
        case 0xB: case 0xC:
            return 3;
        case 0x5: case 0xD: case 0xE: case 0xF:
            return 4;
        default:
            return 0;
        }
    }

    _Use_decl_annotations_
    uint32_t UmpDispatcher::ProcessWords(const uint32_t* words, uint32_t wordCount) noexcept
    {
        if (m_engine == nullptr || words == nullptr)
        {
            return 0;
        }

        uint32_t consumed = 0;

        while (consumed < wordCount)
        {
            const uint32_t word0 = words[consumed];
            const uint32_t packetWords = PacketWordCount(word0);

            if (packetWords == 0)
            {
                m_stats.Malformed++;
                consumed++;
                continue;
            }

            // A partial packet at the end is left for the caller to complete.
            if (consumed + packetWords > wordCount)
            {
                break;
            }

            // Other groups belong to other function blocks and are not ours to act on. Stream
            // messages carry no group at all, so the same bits there are the form and status.
            if (Group(word0) != m_group &&
                MessageType(word0) != MessageTypeUtility &&
                MessageType(word0) != MessageTypeStream)
            {
                m_stats.Ignored++;
                consumed += packetWords;
                continue;
            }

            switch (MessageType(word0))
            {
            case MessageTypeUtility:
                m_stats.Utility++;
                break;

            case MessageTypeSystem:
                HandleSystem(word0);
                break;

            case MessageTypeMidi1ChannelVoice:
            {
                // Usually just the channel it was sent on. GS Receive Channel, which only the older
                // message handling honors, can send it to other channels, or several, or none.
                const uint16_t receiving = m_engine->EngineChannelsReceiving(Channel(word0));

                for (uint8_t channel = 0; channel < MidiChannelCount; channel++)
                {
                    if ((receiving & (1u << channel)) != 0)
                    {
                        HandleMidi1ChannelVoice(WithChannel(word0, channel));
                    }
                }
                break;
            }

            case MessageTypeSysEx7:
                HandleSysEx7(word0, words[consumed + 1]);
                break;

            case MessageTypeMidi2ChannelVoice:
            {
                const uint16_t receiving = m_engine->EngineChannelsReceiving(Channel(word0));

                for (uint8_t channel = 0; channel < MidiChannelCount; channel++)
                {
                    if ((receiving & (1u << channel)) != 0)
                    {
                        HandleMidi2ChannelVoice(WithChannel(word0, channel), words[consumed + 1]);
                    }
                }
                break;
            }

            case MessageTypeStream:
                HandleStream(words + consumed);
                break;

            default:
                m_stats.Ignored++;
                break;
            }

            consumed += packetWords;
        }

        return consumed;
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleMidi1ChannelVoice(uint32_t word) noexcept
    {
        m_stats.Midi1ChannelVoice++;

        const uint8_t channel = Channel(word);
        const uint8_t data1 = Data1(word);
        const uint8_t data2 = Data2(word);

        switch (Status(word))
        {
        case StatusNoteOff:
            m_engine->NoteOff(channel, data1);
            break;

        case StatusNoteOn:
            if (data2 == 0)
            {
                // In MIDI 1.0 a note on with zero velocity is a note off.
                m_engine->NoteOff(channel, data1);
            }
            else
            {
                // The specification's scaling preserves the center value, which a plain bit
                // repeat does not. Use the library the rest of the stack uses.
                m_engine->NoteOn(channel, data1,
                    static_cast<uint16_t>(M2Utils::scaleUp(data2, 7, 16)));
            }
            break;

        case StatusControlChange:
            m_engine->ControlChange(channel, data1, data2);
            break;

        case StatusProgramChange:
            m_engine->ProgramChange(channel, data1);
            break;

        case StatusPitchBend:
            m_engine->PitchBend(channel, (data2 << 7) | data1);
            break;

        case StatusPolyPressure:
        case StatusChannelPressure:
        default:
            m_stats.Ignored++;
            break;
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleMidi2ChannelVoice(uint32_t word0, uint32_t word1) noexcept
    {
        m_stats.Midi2ChannelVoice++;

        const uint8_t channel = Channel(word0);
        const uint8_t index1 = static_cast<uint8_t>((word0 >> 8) & 0xFF);

        switch (Status(word0))
        {
        case StatusNoteOff:
            m_engine->NoteOff(channel, index1 & 0x7F);
            break;

        case StatusNoteOn:
        {
            // Unlike MIDI 1.0, a MIDI 2.0 note on with zero velocity is still a note on.
            const auto velocity = static_cast<uint16_t>((word1 >> 16) & 0xFFFF);
            const uint8_t note = index1 & 0x7F;
            const uint8_t attributeType = static_cast<uint8_t>(word0 & 0xFF);
            const auto attributeData = static_cast<uint16_t>(word1 & 0xFFFF);

            if (attributeType == NoteAttributePitch79)
            {
                // Pitch 7.9: the top seven bits are a note number and the low nine bits are the
                // fraction of a semitone above it. The note number in the message is then only an
                // index; the engine decides what it still picks (see NoteOnWithPitch).
                const double pitch =
                    static_cast<double>((attributeData >> 9) & 0x7F) +
                    static_cast<double>(attributeData & 0x01FF) / 512.0;

                m_engine->NoteOnWithPitch(channel, note, velocity, pitch);
            }
            else
            {
                m_engine->NoteOn(channel, note, velocity);
            }
            break;
        }

        case StatusControlChange:
            m_engine->ControlChange32(channel, index1 & 0x7F, word1);
            break;

        case StatusProgramChange:
        {
            const uint8_t program = static_cast<uint8_t>((word1 >> 24) & 0x7F);
            const bool bankValid = (word0 & 0x1) != 0;

            if (bankValid)
            {
                m_engine->ProgramChangeWithBank(channel,
                    static_cast<uint8_t>((word1 >> 8) & 0x7F),
                    static_cast<uint8_t>(word1 & 0x7F),
                    program);
            }
            else
            {
                m_engine->ProgramChange(channel, program);
            }
            break;
        }

        case StatusPitchBend:
            m_engine->PitchBend32(channel, word1);
            break;

        case StatusRegisteredController:
        {
            const uint8_t bank = index1 & 0x7F;
            const uint8_t index = static_cast<uint8_t>(word0 & 0x7F);

            // RPN 0,0 is pitch bend sensitivity: whole semitones in the top seven bits and cents in
            // the next seven (M2-104-UM 7.4.7.1). It is one message in MIDI 2.0, so it leaves the
            // registered parameter that MIDI 1.0 data entry would change alone.
            if (bank == 0 && index == 0)
            {
                m_engine->SetPitchBendRange(channel,
                    static_cast<uint8_t>((word1 >> 25) & 0x7F),
                    static_cast<uint8_t>((word1 >> 18) & 0x7F));
            }
            else if (bank == 0 && index == 1)
            {
                // Channel fine tuning, kept at full resolution.
                m_engine->SetChannelFineTuning32(channel, word1);
            }
            else if (bank == 0 && index == 2)
            {
                // Channel coarse tuning. M2-104-UM 7.4.7.1 puts the semitones in the top seven
                // bits and says the other twenty five are undefined and ignored.
                m_engine->SetChannelCoarseTuning(channel, static_cast<uint8_t>((word1 >> 25) & 0x7F));
            }
            else
            {
                m_stats.Ignored++;
            }
            break;
        }

        case StatusRegisteredPerNoteController:
            m_engine->PerNoteController(
                channel,
                index1 & 0x7F,
                static_cast<uint8_t>(word0 & 0xFF),
                word1);
            break;

        case StatusPerNotePitchBend:
        {
            // Centered at the midpoint of the thirty two bit range, exactly like the channel bend.
            constexpr double center = 2147483648.0;
            const double normalized = (static_cast<double>(word1) - center) / center;

            m_engine->PerNotePitchBend(channel, index1 & 0x7F, normalized);
            break;
        }

        case StatusPerNoteManagement:
        {
            const uint8_t flags = static_cast<uint8_t>(word0 & 0xFF);

            m_engine->PerNoteManagement(
                channel,
                index1 & 0x7F,
                (flags & PerNoteManagementDetach) != 0,
                (flags & PerNoteManagementReset) != 0);
            break;
        }

        case StatusPolyPressure:
        case StatusChannelPressure:
        default:
            m_stats.Ignored++;
            break;
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleSystem(uint32_t word) noexcept
    {
        m_stats.SystemMessages++;

        const auto status = static_cast<uint8_t>((word >> 16) & 0xFF);

        if (status == SystemReset)
        {
            m_engine->SystemReset();
        }
        else if (status == ActiveSensing)
        {
            m_engine->ActiveSensing();
        }
        else
        {
            m_stats.Ignored++;
        }
    }

    _Use_decl_annotations_
    void UmpDispatcher::HandleSysEx7(uint32_t word0, uint32_t word1) noexcept
    {
        m_stats.SystemExclusive++;

        const uint8_t status = Status(word0);
        const uint8_t byteCount = static_cast<uint8_t>((word0 >> 16) & 0x0F);

        if (byteCount > 6)
        {
            m_stats.Malformed++;
            m_sysexLength = 0;
            return;
        }

        // Status 0 is a complete message and 1 is the start of one; both begin a new buffer.
        if (status == 0 || status == 1)
        {
            m_sysexLength = 0;
        }

        const uint8_t bytes[6] =
        {
            static_cast<uint8_t>((word0 >> 8) & 0x7F),
            static_cast<uint8_t>(word0 & 0x7F),
            static_cast<uint8_t>((word1 >> 24) & 0x7F),
            static_cast<uint8_t>((word1 >> 16) & 0x7F),
            static_cast<uint8_t>((word1 >> 8) & 0x7F),
            static_cast<uint8_t>(word1 & 0x7F),
        };

        for (uint8_t i = 0; i < byteCount; i++)
        {
            if (m_sysexLength >= MaxSysExBytes)
            {
                m_stats.Malformed++;
                m_sysexLength = 0;
                return;
            }

            m_sysex[m_sysexLength++] = bytes[i];
        }

        if (status == 0 || status == 3)
        {
            HandleCompletedSysEx();
            m_sysexLength = 0;
        }
    }

    void UmpDispatcher::HandleCompletedSysEx() noexcept
    {
        // Byte counts are checked before every access; the payload is untrusted.
        const size_t size = m_sysexLength;

        if (size < 3)
        {
            m_stats.Ignored++;
            return;
        }

        // Universal non real time.
        if (m_sysex[0] == 0x7E && size >= 4)
        {
            // General Information, Identity Request.
            if (m_sysex[2] == 0x06 && m_sysex[3] == 0x01)
            {
                SendIdentityReply(m_sysex[1]);
                return;
            }

            // GM1 System On (sub-id 2 = 01) and GM2 System On (03) reset everything, and which one
            // it was decides how a later bank select is read. GM System Off (02) is ignored: GM2
            // 4.9.3 says a device that is exclusively GM does not respond to it, and this one has
            // no other mode to go back to.
            if (m_sysex[2] == 0x09)
            {
                if (m_sysex[3] == 0x01)
                {
                    m_engine->SystemReset();
                    m_engine->NotifyAddressingConvention(BankSelectMode::RolandGS);
                }
                else if (m_sysex[3] == 0x03)
                {
                    m_engine->SystemReset();
                    m_engine->NotifyAddressingConvention(BankSelectMode::GeneralMidi2);
                }
                else
                {
                    m_stats.Ignored++;
                }

                return;
            }

            if (m_sysex[2] == 0x0D)
            {
                HandleMidiCi(m_sysex, size);
                return;
            }
        }

        // Universal real time, Device Control. These three are required by General MIDI 2.
        if (m_sysex[0] == 0x7F && size >= 6 && m_sysex[2] == 0x04)
        {
            const auto lsb = static_cast<uint16_t>(m_sysex[4] & 0x7F);
            const auto msb = static_cast<uint16_t>(m_sysex[5] & 0x7F);
            const auto combined = static_cast<uint16_t>((msb << 7) | lsb);

            switch (m_sysex[3])
            {
            case 0x01:
                m_engine->SetMasterVolume(combined);
                return;

            case 0x03:
                m_engine->SetMasterFineTuning(combined);
                return;

            case 0x04:
                // The least significant byte is defined as always zero here.
                m_engine->SetMasterCoarseTuning(static_cast<uint8_t>(msb));
                return;

            case 0x05:
                HandleGlobalParameterControl(m_sysex, size);
                return;

            default:
                break;
            }
        }

        // Roland GS reset, address 40 00 7F.
        if (m_sysex[0] == 0x41 && size >= 8 &&
            m_sysex[2] == 0x42 && m_sysex[3] == 0x12 &&
            m_sysex[4] == 0x40 && m_sysex[5] == 0x00 && m_sysex[6] == 0x7F)
        {
            m_engine->SystemReset();
            m_engine->NotifyAddressingConvention(BankSelectMode::RolandGS);
            m_engine->SetGsActive(true);
            return;
        }

        // Roland GS "Use For Rhythm Part", address 40 1p 15, where p is the part number and the
        // value is 0 for a melodic part or 1 or 2 to select a drum map. This is the only way a
        // file can put a kit on a channel other than 10, and without it eight of the nine kits in
        // this sound set can never be heard alongside the tenth.
        if (m_sysex[0] == 0x41 && size >= 8 &&
            m_sysex[2] == 0x42 && m_sysex[3] == 0x12 &&
            m_sysex[4] == 0x40 && (m_sysex[5] & 0xF0) == 0x10 && m_sysex[6] == 0x15)
        {
            const uint8_t channel = GsPartToChannel(m_sysex[5] & 0x0F);

            if (channel < MidiChannelCount && m_engine->AcceptsGsPartMessages())
            {
                m_engine->SetDrumChannel(channel, (m_sysex[7] & 0x7F) != 0);
                return;
            }
        }

        // Roland GS "Scale Tuning", address 40 1p 40, then up to twelve offsets from C, then the
        // checksum. Only the older message handling acts on it.
        if (m_sysex[0] == 0x41 && size >= 9 &&
            m_sysex[2] == 0x42 && m_sysex[3] == 0x12 &&
            m_sysex[4] == 0x40 && (m_sysex[5] & 0xF0) == 0x10 && m_sysex[6] == 0x40 &&
            m_engine->Config().OlderMessageHandling)
        {
            m_engine->SetScaleTuning(GsPartToChannel(m_sysex[5] & 0x0F), m_sysex + 7, size - 8);
            return;
        }

        // Roland GS "Rx. Channel", address 40 1p 02. The older synthesizer read the value as a
        // channel counted from 1 and ignored zero, where GS counts from 0. The older message
        // handling copies that, so a file sounds the way it did there.
        if (m_sysex[0] == 0x41 && size >= 9 &&
            m_sysex[2] == 0x42 && m_sysex[3] == 0x12 &&
            m_sysex[4] == 0x40 && (m_sysex[5] & 0xF0) == 0x10 && m_sysex[6] == 0x02 &&
            m_engine->Config().OlderMessageHandling)
        {
            const uint8_t value = m_sysex[7] & 0x7F;

            if (value != 0)
            {
                m_engine->SetReceiveChannel(GsPartToChannel(m_sysex[5] & 0x0F), static_cast<uint8_t>(value - 1));
            }

            return;
        }

        // Yamaha XG System On, address 00 00 7E 00. Seven bytes, one shorter than the GS messages
        // above, so it does not share their length guard.
        if (m_sysex[0] == 0x43 && size >= 7 &&
            m_sysex[2] == 0x4C &&
            m_sysex[3] == 0x00 && m_sysex[4] == 0x00 && m_sysex[5] == 0x7E)
        {
            m_engine->SystemReset();
            m_engine->NotifyAddressingConvention(BankSelectMode::YamahaXG);
            return;
        }

        m_stats.Ignored++;
    }
}
