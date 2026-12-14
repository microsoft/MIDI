// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "CoreTests.h"

#include "MidiScriptMessage.h"
#include "MidiScriptScale.h"
#include "UmpMessageFacts.h"

#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Utilities.Messages.h>

#include <array>
#include <cstdint>
#include <limits>

using namespace WEX::Common;
using namespace WEX::Logging;

namespace
{
    namespace midi2 = ::winrt::Windows::Devices::Midi2;
    namespace midi2msg = ::winrt::Windows::Devices::Midi2::Utilities::Messages;
    namespace message = ::midiscript::message;

    using ::midiscript::Field;
    using ::midiscript::Kind;
    using ::midiscript::MessageOptions;
    using ::midiscript::Protocol;
    using ::midiscript::Raw;
    using ::midiscript::WriteOutcome;
    using Facts = ::midiapp::UmpMessageFacts;
    using Words = std::array<uint32_t, 4>;

    constexpr MessageOptions Plain{};
    constexpr MessageOptions FullScale{ true, true };
    constexpr MessageOptions KeepVelocityZero{ false, false };

    constexpr double Infinity = std::numeric_limits<double>::infinity();

    double ReadOr(Words const& words, Field field, MessageOptions const& options = Plain, double missing = -999)
    {
        return message::ReadField(words.data(), field, options).value_or(missing);
    }

    uint32_t RawOr(Words const& words, Raw raw, uint32_t missing = 0xDEADBEEF)
    {
        return message::ReadRaw(words.data(), raw).value_or(missing);
    }

    // The kinds in section 15.13 of the contract, written out independently of the catalog.
    Kind ExpectedKind(uint8_t type, uint32_t firstWord)
    {
        uint8_t const nibble = static_cast<uint8_t>((firstWord >> 20) & 0x0F);
        uint8_t const byte = static_cast<uint8_t>((firstWord >> 16) & 0xFF);

        constexpr Kind channelVoice[16]
        {
            Kind::Unknown, Kind::Unknown, Kind::Unknown, Kind::Unknown, Kind::Unknown, Kind::Unknown, Kind::Unknown, Kind::Unknown,
            Kind::NoteOff, Kind::NoteOn, Kind::PolyPressure, Kind::ControlChange, Kind::ProgramChange, Kind::ChannelPressure, Kind::PitchBend, Kind::Unknown,
        };

        switch (type)
        {
        case 0x0:
            return Kind::Utility;
        case 0x1:
            switch (byte)
            {
            case 0xF1: return Kind::TimeCode;
            case 0xF2: return Kind::SongPosition;
            case 0xF3: return Kind::SongSelect;
            case 0xF6: return Kind::TuneRequest;
            case 0xF8: return Kind::TimingClock;
            case 0xFA: return Kind::Start;
            case 0xFB: return Kind::Continue;
            case 0xFC: return Kind::Stop;
            case 0xFE: return Kind::ActiveSensing;
            case 0xFF: return Kind::Reset;
            default: return Kind::Unknown;
            }
        case 0x2:
            return channelVoice[nibble];
        case 0x3:
            return Kind::SysEx7;
        case 0x4:
            switch (nibble)
            {
            case 0x0: return Kind::RegisteredPerNoteController;
            case 0x1: return Kind::AssignablePerNoteController;
            case 0x2: return Kind::RegisteredController;
            case 0x3: return Kind::AssignableController;
            case 0x4: return Kind::RelativeRegisteredController;
            case 0x5: return Kind::RelativeAssignableController;
            case 0x6: return Kind::PerNotePitchBend;
            case 0x7: return Kind::Unknown;
            case 0xF: return Kind::PerNoteManagement;
            default: return channelVoice[nibble];
            }
        case 0x5:
            if (nibble <= 3)
            {
                return Kind::SysEx8;
            }

            return (nibble == 8 || nibble == 9) ? Kind::MixedDataSet : Kind::Unknown;
        case 0xD:
            return Kind::FlexData;
        case 0xF:
            return Kind::Stream;
        default:
            return Kind::Unknown;
        }
    }

    constexpr std::array<uint32_t, 6> Patterns{ 0x00000000u, 0x0FFFFFFFu, 0x0A5A5A5Au, 0x05A5A5A5u, 0x01234567u, 0x0FEDCBA9u };
}

// ---- scaling

void ScaleTests::ScaleUpKeepsMinCenterAndMax()
{
    VERIFY_ARE_EQUAL(0xC104u, midiscript::ScaleUp(96, 7, 16));
    VERIFY_ARE_EQUAL(0xFFFFu, midiscript::ScaleUp(127, 7, 16));
    VERIFY_ARE_EQUAL(0x8000u, midiscript::ScaleUp(64, 7, 16));
    VERIFY_ARE_EQUAL(0x8208u, midiscript::ScaleUp(65, 7, 16));
    VERIFY_ARE_EQUAL(0u, midiscript::ScaleUp(0, 7, 16));
    VERIFY_ARE_EQUAL(0x80000000u, midiscript::ScaleUp(64, 7, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, midiscript::ScaleUp(127, 7, 32));
    VERIFY_ARE_EQUAL(0x80000000u, midiscript::ScaleUp(0x2000, 14, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, midiscript::ScaleUp(0x3FFF, 14, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, midiscript::ScaleUp(0xFFFF, 16, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, midiscript::ScaleUp(1, 1, 32));
    VERIFY_ARE_EQUAL(0u, midiscript::ScaleUp(0, 1, 32));
    VERIFY_ARE_EQUAL(0x7FFFFFFFu, midiscript::ScaleUp(0x7FFFFFFF, 31, 32) >> 1);
}

void ScaleTests::ScaleDownDropsLowBits()
{
    VERIFY_ARE_EQUAL(87u, midiscript::ScaleDown(0xAEBA, 16, 7));
    VERIFY_ARE_EQUAL(127u, midiscript::ScaleDown(0xFFFFFFFF, 32, 7));
    VERIFY_ARE_EQUAL(64u, midiscript::ScaleDown(0x80000000, 32, 7));
    VERIFY_ARE_EQUAL(0x1FFFu, midiscript::ScaleDown(0xFFFF, 16, 13));
}

void ScaleTests::ScaleZeroMatchesTheSpecTable()
{
    VERIFY_ARE_EQUAL(87u, midiscript::ScaleDownZero(0xAEBA, 16, 7));
    VERIFY_ARE_EQUAL(88u, midiscript::ScaleDownZero(0xAF00, 16, 7));
    VERIFY_ARE_EQUAL(127u, midiscript::ScaleDownZero(0xFFFF, 16, 7));
    VERIFY_ARE_EQUAL(127u, midiscript::ScaleDownZero(0xFFFFFFFF, 32, 7));
    VERIFY_ARE_EQUAL(0x200u, midiscript::ScaleUpZero(1, 7, 16));
    VERIFY_ARE_EQUAL(0xFE000000u, midiscript::ScaleUpZero(127, 7, 32));
}

void ScaleTests::EverySevenBitValueComesBack()
{
    for (uint32_t value = 0; value < 128; value++)
    {
        VERIFY_ARE_EQUAL(value, midiscript::ScaleDown(midiscript::ScaleUp(value, 7, 16), 16, 7));
        VERIFY_ARE_EQUAL(value, midiscript::ScaleDown(midiscript::ScaleUp(value, 7, 32), 32, 7));
        VERIFY_ARE_EQUAL(value, midiscript::ScaleTo(midiscript::ScaleTo(value, 7, 32), 32, 7));
    }
}

// ---- kinds

void MessageTests::KindFollowsTheContractTable()
{
    for (uint32_t type = 0; type < 16; type++)
    {
        for (uint32_t status = 0; status < 256; status++)
        {
            // A velocity of 1, so a MIDI 1.0 note on reads as a note on.
            Words const words{ (type << 28) | (status << 16) | 1u, 0, 0, 0 };

            auto const expected = ExpectedKind(static_cast<uint8_t>(type), words[0]);
            auto const actual = message::KindOf(words.data(), Plain);

            if (expected != actual)
            {
                Log::Error(String().Format(L"Word 0x%08X: expected kind %u, got %u", words[0], static_cast<uint32_t>(expected), static_cast<uint32_t>(actual)));
            }

            VERIFY_ARE_EQUAL(static_cast<uint32_t>(expected), static_cast<uint32_t>(actual));
        }
    }
}

void MessageTests::StatusAgreesWithTheSdk()
{
    for (uint32_t type = 0; type < 16; type++)
    {
        for (auto const pattern : Patterns)
        {
            Words const words{ (type << 28) | pattern, 0, 0, 0 };
            uint32_t const word = words[0];

            switch (type)
            {
            case 0x0:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromUtilityMessage(word)), RawOr(words, Raw::Status));
                break;
            case 0x1:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromSystemCommonMessage(word)), RawOr(words, Raw::Status));
                break;
            case 0x2:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromMidi1ChannelVoiceMessage(word)), RawOr(words, Raw::Opcode));
                break;
            case 0x3:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromDataMessage64FirstWord(word)), RawOr(words, Raw::Status));
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetNumberOfBytesFromDataMessage64FirstWord(word)), RawOr(words, Raw::ByteCount));
                break;
            case 0x4:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromMidi2ChannelVoiceMessageFirstWord(word)), RawOr(words, Raw::Opcode));
                break;
            case 0x5:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromDataMessage128FirstWord(word)), RawOr(words, Raw::Status));

                if (message::KindOf(words.data(), Plain) == Kind::SysEx8)
                {
                    VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetNumberOfBytesFromDataMessage128FirstWord(word)), RawOr(words, Raw::ByteCount));
                }
                break;
            case 0xD:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusBankFromFlexDataMessageFirstWord(word)), RawOr(words, Raw::StatusBank));
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromFlexDataMessageFirstWord(word)), RawOr(words, Raw::Status));
                break;
            case 0xF:
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetFormFromStreamMessageFirstWord(word)), RawOr(words, Raw::Form));
                VERIFY_ARE_EQUAL(static_cast<uint32_t>(midi2msg::MidiMessageHelper::GetStatusFromStreamMessageFirstWord(word)), RawOr(words, Raw::Status));
                break;
            default:
                VERIFY_IS_FALSE(message::ReadRaw(words.data(), Raw::Status).has_value());
                break;
            }
        }
    }
}

void MessageTests::WordCountGroupAndChannelComeFromTheSdk()
{
    for (uint32_t type = 0; type < 16; type++)
    {
        for (auto const pattern : Patterns)
        {
            Words const words{ (type << 28) | pattern, 0, 0, 0 };
            auto const messageType = static_cast<midi2::MidiMessageType>(type);

            VERIFY_ARE_EQUAL(static_cast<uint8_t>(midi2msg::MidiMessageHelper::GetPacketTypeFromMessageFirstWord(words[0])), message::WordCount(words[0]));

            auto const group = message::ReadField(words.data(), Field::Group, Plain);
            VERIFY_ARE_EQUAL(midi2msg::MidiMessageHelper::MessageTypeHasGroupField(messageType), group.has_value());

            if (group.has_value())
            {
                VERIFY_ARE_EQUAL(static_cast<double>(midi2msg::MidiMessageHelper::GetGroupFromMessageFirstWord(words[0]).Index()), group.value());
            }

            // Flex data has a channel only when its address says so (section 15.5).
            auto const channel = message::ReadField(words.data(), Field::Channel, Plain);
            bool const sdkHasChannel = midi2msg::MidiMessageHelper::MessageTypeHasChannelField(messageType);

            if (type != 0xD)
            {
                VERIFY_ARE_EQUAL(sdkHasChannel, channel.has_value());
            }

            if (channel.has_value())
            {
                VERIFY_ARE_EQUAL(static_cast<double>(midi2msg::MidiMessageHelper::GetChannelFromMessageFirstWord(words[0]).Index()), channel.value());
            }

            uint32_t const expectedProtocol = type == 2 ? 1u : (type == 4 ? 2u : 0u);
            VERIFY_ARE_EQUAL(expectedProtocol, static_cast<uint32_t>(message::ProtocolOf(words[0])));
        }
    }
}

void MessageTests::VelocityZeroFollowsTheSetting()
{
    Words const midi1{ 0x20934000u, 0, 0, 0 };
    Words const midi2{ 0x40933C00u, 0x00000000u, 0, 0 };

    VERIFY_ARE_EQUAL(static_cast<uint32_t>(Kind::NoteOff), static_cast<uint32_t>(message::KindOf(midi1.data(), Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(Kind::NoteOn), static_cast<uint32_t>(message::KindOf(midi1.data(), KeepVelocityZero)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(Kind::NoteOn), static_cast<uint32_t>(message::KindOf(midi2.data(), Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(Kind::NoteOn), static_cast<uint32_t>(message::KindOf(midi2.data(), KeepVelocityZero)));

    // The real status is still there to see.
    VERIFY_ARE_EQUAL(9u, RawOr(midi1, Raw::Opcode));
}

// ---- friendly fields

void MessageTests::FriendlyFieldsReadTheirBits()
{
    Words const midi1{ 0x2A934064u, 0, 0, 0 };

    VERIFY_ARE_EQUAL(10.0, ReadOr(midi1, Field::Group));
    VERIFY_ARE_EQUAL(3.0, ReadOr(midi1, Field::Channel));
    VERIFY_ARE_EQUAL(64.0, ReadOr(midi1, Field::Note));
    VERIFY_ARE_EQUAL(100.0, ReadOr(midi1, Field::Velocity));
    VERIFY_ARE_EQUAL(100.0, ReadOr(midi1, Field::Value));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(7), message::ValueBits(midi1[0]).value_or(0));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(1), message::WordCount(midi1[0]));

    Words const midi2{ 0x4A933C00u, 0xC0001234u, 0, 0 };

    VERIFY_ARE_EQUAL(60.0, ReadOr(midi2, Field::Note));
    VERIFY_ARE_EQUAL(static_cast<double>(0xC000), ReadOr(midi2, Field::Velocity));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(16), message::ValueBits(midi2[0]).value_or(0));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(2), message::WordCount(midi2[0]));
    VERIFY_ARE_EQUAL(0x1234u, RawOr(midi2, Raw::AttributeData));

    // MIDI 1.0 pitch bend is two 7-bit parts: the MSB in bits 6 to 0, the LSB in bits 14 to 8.
    Words const bend{ 0x20E01040u, 0, 0, 0 };
    VERIFY_ARE_EQUAL(static_cast<double>((0x40 << 7) | 0x10), ReadOr(bend, Field::PitchBend));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(14), message::ValueBits(bend[0]).value_or(0));

    // A message with no value field.
    Words const program{ 0x20C00500u, 0, 0, 0 };
    VERIFY_IS_FALSE(message::ReadField(program.data(), Field::Value, Plain).has_value());
    VERIFY_IS_FALSE(message::ValueBits(program[0]).has_value());
    VERIFY_ARE_EQUAL(5.0, ReadOr(program, Field::Program));
}

void MessageTests::FullScaleReadsAndWrites()
{
    Words midi1{ 0x20936060u, 0, 0, 0 };

    VERIFY_ARE_EQUAL(static_cast<double>(0xC104), ReadOr(midi1, Field::Velocity, FullScale));
    VERIFY_ARE_EQUAL(static_cast<double>(0xC104), ReadOr(midi1, Field::Value, FullScale));

    // The note isn't the value, so it reads as itself.
    VERIFY_ARE_EQUAL(96.0, ReadOr(midi1, Field::Note, FullScale));

    // Writes take the 16-bit scale and drop the low bits.
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::Written), static_cast<uint32_t>(message::WriteField(midi1.data(), Field::Velocity, 0xFFFF, FullScale)));
    VERIFY_ARE_EQUAL(0x2093607Fu, midi1[0]);

    Words cc{ 0x20B00740u, 0, 0, 0 };
    VERIFY_ARE_EQUAL(static_cast<double>(0x80000000u), ReadOr(cc, Field::ControllerValue, FullScale));
    VERIFY_ARE_EQUAL(7.0, ReadOr(cc, Field::Controller, FullScale));

    Words bend{ 0x20E00040u, 0, 0, 0 };
    VERIFY_ARE_EQUAL(static_cast<double>(0x80000000u), ReadOr(bend, Field::PitchBend, FullScale));

    // A MIDI 2.0 velocity is already 16 bits.
    Words midi2{ 0x40933C00u, 0xC0000000u, 0, 0 };
    VERIFY_ARE_EQUAL(static_cast<double>(0xC000), ReadOr(midi2, Field::Velocity, FullScale));
}

void MessageTests::FriendlyWritesClamp()
{
    Words midi2{ 0x40933C00u, 0x80000000u, 0, 0 };

    (void)message::WriteField(midi2.data(), Field::Velocity, 70000, Plain);
    VERIFY_ARE_EQUAL(static_cast<double>(0xFFFF), ReadOr(midi2, Field::Velocity));

    (void)message::WriteField(midi2.data(), Field::Velocity, 1000.7, Plain);
    VERIFY_ARE_EQUAL(1000.0, ReadOr(midi2, Field::Velocity));

    (void)message::WriteField(midi2.data(), Field::Velocity, -3.9, Plain);
    VERIFY_ARE_EQUAL(0.0, ReadOr(midi2, Field::Velocity));

    (void)message::WriteField(midi2.data(), Field::Note, Infinity, Plain);
    VERIFY_ARE_EQUAL(127.0, ReadOr(midi2, Field::Note));

    (void)message::WriteField(midi2.data(), Field::Note, -Infinity, Plain);
    VERIFY_ARE_EQUAL(0.0, ReadOr(midi2, Field::Note));

    (void)message::WriteField(midi2.data(), Field::Channel, 16, Plain);
    VERIFY_ARE_EQUAL(15.0, ReadOr(midi2, Field::Channel));

    (void)message::WriteField(midi2.data(), Field::Group, 3.5, Plain);
    VERIFY_ARE_EQUAL(3.0, ReadOr(midi2, Field::Group));

    // Nothing spilled into the type or the status.
    VERIFY_ARE_EQUAL(0x43u, midi2[0] >> 24);
    VERIFY_ARE_EQUAL(0x9Fu, (midi2[0] >> 16) & 0xFF);

    Words bend{ 0x20E00040u, 0, 0, 0 };
    (void)message::WriteField(bend.data(), Field::PitchBend, 0x3FFF, Plain);
    VERIFY_ARE_EQUAL(0x20E07F7Fu, bend[0]);
    (void)message::WriteField(bend.data(), Field::PitchBend, 0x10000, Plain);
    VERIFY_ARE_EQUAL(0x20E07F7Fu, bend[0]);
}

void MessageTests::VelocityWritesNeverMakeANoteOff()
{
    Words noteOn{ 0x20934064u, 0, 0, 0 };

    (void)message::WriteField(noteOn.data(), Field::Velocity, 0, Plain);
    VERIFY_ARE_EQUAL(1.0, ReadOr(noteOn, Field::Velocity));

    (void)message::WriteField(noteOn.data(), Field::Value, 0.4, Plain);
    VERIFY_ARE_EQUAL(1.0, ReadOr(noteOn, Field::Velocity));

    // With full scale, a small 16-bit velocity scales down to 0, which becomes 1.
    (void)message::WriteField(noteOn.data(), Field::Velocity, 100, FullScale);
    VERIFY_ARE_EQUAL(1.0, ReadOr(noteOn, Field::Velocity));

    // A note on with velocity 0 is a note off: its velocity can't be written, but its note can.
    Words zero{ 0x20934000u, 0, 0, 0 };
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::VelocityOnNoteOff), static_cast<uint32_t>(message::WriteField(zero.data(), Field::Velocity, 100, Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::VelocityOnNoteOff), static_cast<uint32_t>(message::WriteField(zero.data(), Field::Value, 100, Plain)));
    VERIFY_ARE_EQUAL(0x20934000u, zero[0]);
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::Written), static_cast<uint32_t>(message::WriteField(zero.data(), Field::Note, 70, Plain)));
    VERIFY_ARE_EQUAL(0x20934600u, zero[0]);

    // With the setting off, 0 is an ordinary velocity.
    Words keep{ 0x20934064u, 0, 0, 0 };
    (void)message::WriteField(keep.data(), Field::Velocity, 0, KeepVelocityZero);
    VERIFY_ARE_EQUAL(0x20934000u, keep[0]);
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::Written), static_cast<uint32_t>(message::WriteField(keep.data(), Field::Velocity, 5, KeepVelocityZero)));
    VERIFY_ARE_EQUAL(0x20934005u, keep[0]);

    // A MIDI 2.0 note on can have velocity 0.
    Words midi2{ 0x40933C00u, 0x80000000u, 0, 0 };
    (void)message::WriteField(midi2.data(), Field::Velocity, 0, Plain);
    VERIFY_ARE_EQUAL(0.0, ReadOr(midi2, Field::Velocity));
}

void MessageTests::FieldsAMessageDoesntHaveAreIgnored()
{
    Words program{ 0x20C00500u, 0, 0, 0 };
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(program.data(), Field::Note, 60, Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(program.data(), Field::Value, 60, Plain)));
    VERIFY_ARE_EQUAL(0x20C00500u, program[0]);

    // A new message is a Utility NOOP: no group, no channel, nothing named.
    Words noop{};
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(Kind::Utility), static_cast<uint32_t>(message::KindOf(noop.data(), Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(noop.data(), Field::Group, 1, Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(noop.data(), Field::Channel, 1, Plain)));
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(noop.data(), Field::Velocity, 1, Plain)));
    VERIFY_ARE_EQUAL(0u, noop[0]);

    // A system message has a group but no channel.
    Words clock{ 0x13F80000u, 0, 0, 0 };
    VERIFY_ARE_EQUAL(3.0, ReadOr(clock, Field::Group));
    VERIFY_IS_FALSE(message::ReadField(clock.data(), Field::Channel, Plain).has_value());
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(clock.data(), Field::Channel, 1, Plain)));
}

void MessageTests::BankFieldsNeedBankValid()
{
    Words program{ 0x40C00000u, 0x05001234u, 0, 0 };

    VERIFY_ARE_EQUAL(5.0, ReadOr(program, Field::Program));
    VERIFY_IS_FALSE(message::ReadField(program.data(), Field::BankMsb, Plain).has_value());
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(program.data(), Field::BankLsb, 1, Plain)));

    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::Written), static_cast<uint32_t>(message::WriteRaw(program.data(), Raw::BankValid, 1)));
    VERIFY_ARE_EQUAL(static_cast<double>(0x12), ReadOr(program, Field::BankMsb));
    VERIFY_ARE_EQUAL(static_cast<double>(0x34), ReadOr(program, Field::BankLsb));

    (void)message::WriteField(program.data(), Field::BankLsb, 300, Plain);
    VERIFY_ARE_EQUAL(0x0500127Fu, program[1]);
}

void MessageTests::RelativeValuesAreSigned()
{
    Words relative{ 0x40400000u, 0xFFFFFFFFu, 0, 0 };

    VERIFY_ARE_EQUAL(-1.0, ReadOr(relative, Field::Value));
    VERIFY_ARE_EQUAL(-1.0, ReadOr(relative, Field::Value, FullScale));

    (void)message::WriteField(relative.data(), Field::Value, -3000000000.0, Plain);
    VERIFY_ARE_EQUAL(static_cast<double>((std::numeric_limits<int32_t>::min)()), ReadOr(relative, Field::Value));

    (void)message::WriteField(relative.data(), Field::Value, Infinity, Plain);
    VERIFY_ARE_EQUAL(static_cast<double>((std::numeric_limits<int32_t>::max)()), ReadOr(relative, Field::Value));

    (void)message::WriteField(relative.data(), Field::Value, -7.9, Plain);
    VERIFY_ARE_EQUAL(-7.0, ReadOr(relative, Field::Value));
}

void MessageTests::RawFieldsAreExact()
{
    Words noteOn{ 0x20934064u, 0, 0, 0 };

    (void)message::WriteRaw(noteOn.data(), Raw::Note, 200);
    VERIFY_ARE_EQUAL(72u, RawOr(noteOn, Raw::Note));

    (void)message::WriteRaw(noteOn.data(), Raw::Note, 0xFFFFFFFF);
    VERIFY_ARE_EQUAL(127u, RawOr(noteOn, Raw::Note));

    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::ReadOnly), static_cast<uint32_t>(message::WriteRaw(noteOn.data(), Raw::MessageType, 4)));
    VERIFY_ARE_EQUAL(2u, RawOr(noteOn, Raw::MessageType));

    // A raw write can make a real note off, and the kind follows.
    (void)message::WriteRaw(noteOn.data(), Raw::Opcode, 8);
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(Kind::NoteOff), static_cast<uint32_t>(message::KindOf(noteOn.data(), KeepVelocityZero)));

    // A raw velocity write of 0 is exact.
    Words exact{ 0x20934064u, 0, 0, 0 };
    (void)message::WriteRaw(exact.data(), Raw::Velocity, 0);
    VERIFY_ARE_EQUAL(0x20934000u, exact[0]);

    // A name the message doesn't have.
    VERIFY_IS_FALSE(message::ReadRaw(exact.data(), Raw::Program).has_value());
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteRaw(exact.data(), Raw::Program, 1)));
    VERIFY_IS_FALSE(message::ReadRaw(exact.data(), Raw::Count).has_value());
}

void MessageTests::FlexDataChannelNeedsAddressZero()
{
    Words channelAddress{ 0xD0050001u, 0, 0, 0 };
    Words groupAddress{ 0xD0150001u, 0, 0, 0 };

    bool const sdkHasChannel = Facts::HasChannel(channelAddress[0]);
    Log::Comment(String().Format(L"The SDK says flex data has a channel: %d", sdkHasChannel ? 1 : 0));

    VERIFY_ARE_EQUAL(sdkHasChannel, message::ReadField(channelAddress.data(), Field::Channel, Plain).has_value());
    VERIFY_IS_FALSE(message::ReadField(groupAddress.data(), Field::Channel, Plain).has_value());

    if (sdkHasChannel)
    {
        VERIFY_ARE_EQUAL(5.0, ReadOr(channelAddress, Field::Channel));
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(WriteOutcome::NotThere), static_cast<uint32_t>(message::WriteField(groupAddress.data(), Field::Channel, 2, Plain)));

        // m.raw.channel is the bits, whatever the address says.
        VERIFY_ARE_EQUAL(5u, RawOr(groupAddress, Raw::Channel));
    }
}

void MessageTests::BitAndByteHelpersAtTheEdges()
{
    Words midi1{ 0x20934064u, 0x11111111u, 0, 0 };

    VERIFY_ARE_EQUAL(0x64u, message::GetBits(midi1.data(), 0, 6, 0).value_or(0));
    VERIFY_IS_FALSE(message::GetBits(midi1.data(), 1, 31, 16).has_value());
    VERIFY_IS_FALSE(message::GetBits(midi1.data(), 0, 8, 14).has_value());
    VERIFY_IS_FALSE(message::GetBits(midi1.data(), 0, 32, 0).has_value());
    VERIFY_IS_FALSE(message::GetBits(midi1.data(), -1, 3, 0).has_value());
    VERIFY_IS_FALSE(message::GetBits(midi1.data(), 0, 1.5, 0).has_value());
    VERIFY_IS_FALSE(message::GetBits(midi1.data(), 0, std::numeric_limits<double>::quiet_NaN(), 0).has_value());
    VERIFY_ARE_EQUAL(2u, message::GetBits(midi1.data(), 0, 31, 28).value_or(0));

    VERIFY_IS_FALSE(message::SetBits(midi1.data(), 0, 31, 24, 0x45));
    VERIFY_IS_FALSE(message::SetBits(midi1.data(), 0, 28, 28, 1));
    VERIFY_IS_FALSE(message::SetBits(midi1.data(), 1, 3, 0, 1));
    VERIFY_IS_TRUE(message::SetBits(midi1.data(), 0, 27, 24, 0xFF));
    VERIFY_ARE_EQUAL(0x2F934064u, midi1[0]);

    VERIFY_ARE_EQUAL(0x2Fu, message::GetByte(midi1.data(), 0).value_or(0));
    VERIFY_ARE_EQUAL(0x64u, message::GetByte(midi1.data(), 3).value_or(0));
    VERIFY_IS_FALSE(message::GetByte(midi1.data(), 4).has_value());
    VERIFY_IS_FALSE(message::SetByte(midi1.data(), 0, 0x20));
    VERIFY_IS_TRUE(message::SetByte(midi1.data(), 3, 0x1FF));
    VERIFY_ARE_EQUAL(0x2F9340FFu, midi1[0]);

    Words midi2{ 0x40933C00u, 0xC0000000u, 0, 0 };
    VERIFY_ARE_EQUAL(0xC000u, message::GetBits(midi2.data(), 1, 31, 16).value_or(0));
    VERIFY_ARE_EQUAL(0xC0u, message::GetByte(midi2.data(), 4).value_or(0));
    VERIFY_IS_FALSE(message::GetByte(midi2.data(), 8).has_value());
}

void MessageTests::ResetMatchesTheSdkBuilder()
{
    struct Midi1Case
    {
        Kind MessageKind;
        midi2msg::Midi1ChannelVoiceMessageStatus Status;
        uint8_t Byte3;
        uint8_t Byte4;
    };

    // Velocity 64 on note on and note off, and pitch bend at its center (section 15.7).
    Midi1Case const midi1Cases[]
    {
        { Kind::NoteOff, midi2msg::Midi1ChannelVoiceMessageStatus::NoteOff, 0, 64 },
        { Kind::NoteOn, midi2msg::Midi1ChannelVoiceMessageStatus::NoteOn, 0, 64 },
        { Kind::PolyPressure, midi2msg::Midi1ChannelVoiceMessageStatus::PolyPressure, 0, 0 },
        { Kind::ControlChange, midi2msg::Midi1ChannelVoiceMessageStatus::ControlChange, 0, 0 },
        { Kind::ProgramChange, midi2msg::Midi1ChannelVoiceMessageStatus::ProgramChange, 0, 0 },
        { Kind::ChannelPressure, midi2msg::Midi1ChannelVoiceMessageStatus::ChannelPressure, 0, 0 },
        { Kind::PitchBend, midi2msg::Midi1ChannelVoiceMessageStatus::PitchBend, 0, 0x40 },
    };

    for (auto const& item : midi1Cases)
    {
        Words words{ 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
        VERIFY_IS_TRUE(message::Reset(words.data(), static_cast<double>(item.MessageKind), static_cast<double>(Protocol::Midi1)));

        auto const expected = midi2msg::MidiMessageBuilder::BuildMidi1ChannelVoiceMessage(0, midi2::MidiGroup(static_cast<uint8_t>(0)), item.Status, midi2::MidiChannel(static_cast<uint8_t>(0)), item.Byte3, item.Byte4);

        VERIFY_ARE_EQUAL(expected.Word0(), words[0]);
        VERIFY_ARE_EQUAL(0u, words[1]);
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(item.MessageKind), static_cast<uint32_t>(message::KindOf(words.data(), Plain)));
    }

    struct Midi2Case
    {
        Kind MessageKind;
        midi2msg::Midi2ChannelVoiceMessageStatus Status;
        uint32_t Data;
    };

    Midi2Case const midi2Cases[]
    {
        { Kind::RegisteredPerNoteController, midi2msg::Midi2ChannelVoiceMessageStatus::RegisteredPerNoteController, 0 },
        { Kind::AssignablePerNoteController, midi2msg::Midi2ChannelVoiceMessageStatus::AssignablePerNoteController, 0 },
        { Kind::RegisteredController, midi2msg::Midi2ChannelVoiceMessageStatus::RegisteredController, 0 },
        { Kind::AssignableController, midi2msg::Midi2ChannelVoiceMessageStatus::AssignableController, 0 },
        { Kind::RelativeRegisteredController, midi2msg::Midi2ChannelVoiceMessageStatus::RelativeRegisteredController, 0 },
        { Kind::RelativeAssignableController, midi2msg::Midi2ChannelVoiceMessageStatus::RelativeAssignableController, 0 },
        { Kind::PerNotePitchBend, midi2msg::Midi2ChannelVoiceMessageStatus::PerNotePitchBend, 0x80000000u },
        { Kind::NoteOff, midi2msg::Midi2ChannelVoiceMessageStatus::NoteOff, 0x80000000u },
        { Kind::NoteOn, midi2msg::Midi2ChannelVoiceMessageStatus::NoteOn, 0x80000000u },
        { Kind::PolyPressure, midi2msg::Midi2ChannelVoiceMessageStatus::PolyPressure, 0 },
        { Kind::ControlChange, midi2msg::Midi2ChannelVoiceMessageStatus::ControlChange, 0 },
        { Kind::ProgramChange, midi2msg::Midi2ChannelVoiceMessageStatus::ProgramChange, 0 },
        { Kind::ChannelPressure, midi2msg::Midi2ChannelVoiceMessageStatus::ChannelPressure, 0 },
        { Kind::PitchBend, midi2msg::Midi2ChannelVoiceMessageStatus::PitchBend, 0x80000000u },
        { Kind::PerNoteManagement, midi2msg::Midi2ChannelVoiceMessageStatus::PerNoteManagement, 0 },
    };

    for (auto const& item : midi2Cases)
    {
        Words words{ 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
        VERIFY_IS_TRUE(message::Reset(words.data(), static_cast<double>(item.MessageKind), static_cast<double>(Protocol::Midi2)));

        auto const expected = midi2msg::MidiMessageBuilder::BuildMidi2ChannelVoiceMessage(0, midi2::MidiGroup(static_cast<uint8_t>(0)), item.Status, midi2::MidiChannel(static_cast<uint8_t>(0)), 0, item.Data);

        VERIFY_ARE_EQUAL(expected.Word0(), words[0]);
        VERIFY_ARE_EQUAL(expected.Word1(), words[1]);
        VERIFY_ARE_EQUAL(0u, words[2]);
        VERIFY_ARE_EQUAL(0u, words[3]);
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(item.MessageKind), static_cast<uint32_t>(message::KindOf(words.data(), Plain)));
    }

    struct SystemCase
    {
        Kind MessageKind;
        uint8_t Status;
    };

    SystemCase const systemCases[]
    {
        { Kind::TimeCode, 0xF1 }, { Kind::SongPosition, 0xF2 }, { Kind::SongSelect, 0xF3 }, { Kind::TuneRequest, 0xF6 },
        { Kind::TimingClock, 0xF8 }, { Kind::Start, 0xFA }, { Kind::Continue, 0xFB }, { Kind::Stop, 0xFC },
        { Kind::ActiveSensing, 0xFE }, { Kind::Reset, 0xFF },
    };

    for (auto const& item : systemCases)
    {
        auto const expected = midi2msg::MidiMessageBuilder::BuildSystemMessage(0, midi2::MidiGroup(static_cast<uint8_t>(0)), item.Status, 0, 0);

        // The protocol is ignored for system messages, and can be left out.
        for (auto const protocol : { std::optional<double>{}, std::optional<double>{ 1.0 }, std::optional<double>{ 2.0 }, std::optional<double>{ 7.0 } })
        {
            Words words{ 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
            VERIFY_IS_TRUE(message::Reset(words.data(), static_cast<double>(item.MessageKind), protocol));
            VERIFY_ARE_EQUAL(expected.Word0(), words[0]);
            VERIFY_ARE_EQUAL(0u, words[1]);
        }
    }
}

void MessageTests::ResetRefusesWhatItCantMake()
{
    Words const before{ 0x20934064u, 0x12345678u, 0, 0 };

    struct Case
    {
        double MessageKind;
        std::optional<double> MessageProtocol;
    };

    Case const cases[]
    {
        { static_cast<double>(Kind::PerNotePitchBend), 1.0 },
        { static_cast<double>(Kind::RegisteredController), 1.0 },
        { static_cast<double>(Kind::NoteOn), std::nullopt },
        { static_cast<double>(Kind::NoteOn), 3.0 },
        { static_cast<double>(Kind::NoteOn), 1.5 },
        { static_cast<double>(Kind::SysEx7), 2.0 },
        { static_cast<double>(Kind::SysEx8), 2.0 },
        { static_cast<double>(Kind::MixedDataSet), 2.0 },
        { static_cast<double>(Kind::FlexData), 2.0 },
        { static_cast<double>(Kind::Utility), 2.0 },
        { static_cast<double>(Kind::Stream), 2.0 },
        { static_cast<double>(Kind::Unknown), 2.0 },
        { 1.5, 1.0 },
        { -1, 1.0 },
        { 99, 1.0 },
        { std::numeric_limits<double>::quiet_NaN(), 1.0 },
    };

    for (auto const& item : cases)
    {
        Words words = before;
        VERIFY_IS_FALSE(message::Reset(words.data(), item.MessageKind, item.MessageProtocol));
        VERIFY_IS_TRUE(words == before);
    }
}

void MessageTests::LowBitsWrapLikeJavaScript()
{
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, message::LowBits(-1));
    VERIFY_ARE_EQUAL(0u, message::LowBits(4294967296.0));
    VERIFY_ARE_EQUAL(1u, message::LowBits(4294967297.0));
    VERIFY_ARE_EQUAL(3u, message::LowBits(3.9));
    VERIFY_ARE_EQUAL(0xFFFFFFFDu, message::LowBits(-3.9));
    VERIFY_ARE_EQUAL(0u, message::LowBits(Infinity));
}
