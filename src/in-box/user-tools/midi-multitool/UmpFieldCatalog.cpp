// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "UmpFieldCatalog.h"

#include <initializer_list>

namespace midicalc
{
    namespace
    {
        using Role = UmpFieldRole;

        UmpField Field(_In_ std::wstring_view key, _In_ uint8_t bits, _In_ Role role, _In_ int32_t number = 0, _In_ std::wstring_view abbreviation = {})
        {
            return UmpField{ key, bits, role, number, abbreviation, std::nullopt };
        }

        UmpField Flag(_In_ std::wstring_view key, _In_ std::wstring_view abbreviation, _In_ uint8_t bits = 1)
        {
            return UmpField{ key, bits, Role::Option, 0, abbreviation, std::nullopt };
        }

        UmpField Fixed(_In_ std::wstring_view key, _In_ uint8_t bits, _In_ uint32_t value, _In_ std::wstring_view abbreviation = {})
        {
            return UmpField{ key, bits, Role::Header, 0, abbreviation, value };
        }

        UmpField Reserved(_In_ uint8_t bits)
        {
            return UmpField{ L"Reserved", bits, Role::Reserved, 0, {}, std::nullopt };
        }

        UmpField Type(_In_ uint8_t messageType)
        {
            return Fixed(L"MessageType", 4, messageType, L"MT");
        }

        UmpField Group()
        {
            return Field(L"Group", 4, Role::Address);
        }

        std::vector<UmpField> Join(_In_ std::initializer_list<std::vector<UmpField>> parts)
        {
            std::vector<UmpField> fields{};

            for (auto const& part : parts)
            {
                fields.insert(fields.end(), part.begin(), part.end());
            }

            return fields;
        }

        UmpMessageLayout Layout(_In_ uint8_t messageType, _In_ std::wstring_view nameKey, _In_ std::vector<UmpField> fields, _In_ std::vector<UmpSharedLayoutMessage> sharedBy = {})
        {
            return UmpMessageLayout{ messageType, nameKey, UmpWordsForMessageType(messageType), std::move(fields), std::move(sharedBy) };
        }

        // ---- 0x0 Utility: no group, a 4-bit status
        std::vector<UmpField> Utility(_In_ uint8_t status)
        {
            return { Type(0x0), Reserved(4), Fixed(L"Status", 4, status) };
        }

        // ---- 0x1 System: a group and the MIDI 1.0 status byte
        std::vector<UmpField> System(_In_ uint8_t status)
        {
            return { Type(0x1), Group(), Fixed(L"Status", 8, status) };
        }

        // ---- 0x2 and 0x4 channel voice: a group, an opcode and a channel
        std::vector<UmpField> ChannelVoice(_In_ uint8_t messageType, _In_ uint8_t opcode)
        {
            return { Type(messageType), Group(), Fixed(L"Opcode", 4, opcode), Field(L"Channel", 4, Role::Address) };
        }

        // a 7-bit value in a byte whose top bit is zero
        std::vector<UmpField> Seven(_In_ std::wstring_view key, _In_ Role role, _In_ int32_t number = 0)
        {
            return { Reserved(1), Field(key, 7, role, number) };
        }

        // a 7-bit value that is always the same, in a byte whose top bit is zero
        std::vector<UmpField> FixedSeven(_In_ std::wstring_view key, _In_ uint8_t value)
        {
            return { Reserved(1), Fixed(key, 7, value) };
        }

        // Bits the specification calls undefined: any value, ignored by the receiver.
        UmpField Unused(_In_ uint8_t bits)
        {
            return UmpField{ L"Undefined", bits, Role::Unused, 0, {}, std::nullopt };
        }

        // ---- 0xD Flex Data. Some messages are always one UMP, and some always go to the group.
        std::vector<UmpField> Flex(_In_ uint8_t statusBank, _In_ std::optional<uint32_t> status,
            _In_ std::optional<uint32_t> form = std::nullopt, _In_ std::optional<uint32_t> address = std::nullopt)
        {
            std::vector<UmpField> fields{ Type(0xD), Group() };

            fields.push_back(form.has_value() ? Fixed(L"Form", 2, form.value()) : Field(L"Form", 2, Role::Header));
            fields.push_back(address.has_value() ? Fixed(L"Address", 2, address.value(), L"Ad") : Field(L"Address", 2, Role::Option, 0, L"Ad"));
            fields.push_back(Field(L"Channel", 4, Role::Address));
            fields.push_back(Fixed(L"StatusBank", 8, statusBank));
            fields.push_back(status.has_value() ? Fixed(L"Status", 8, status.value()) : Field(L"Status", 8, Role::Header));
            return fields;
        }

        // ---- 0xF UMP Stream: a format and a 10-bit status, no group. A message that is always
        // one UMP has its format fixed at 0.
        std::vector<UmpField> Stream(_In_ uint16_t status, _In_ bool oneUmp = true)
        {
            return { Type(0xF), oneUmp ? Fixed(L"Form", 2, 0) : Field(L"Form", 2, Role::Header), Fixed(L"Status", 10, status) };
        }

        std::vector<UmpMessageLayout> BuildLayouts()
        {
            std::vector<UmpMessageLayout> layouts{};

            auto const add = [&](UmpMessageLayout layout) { layouts.push_back(std::move(layout)); };

            // ---- 0x0 Utility
            add(Layout(0x0, L"Noop", Join({ Utility(0x0), { Reserved(20) } })));
            add(Layout(0x0, L"JrClock", Join({ Utility(0x1), { Reserved(4), Field(L"SenderClockTime", 16, Role::Value) } })));
            add(Layout(0x0, L"JrTimestamp", Join({ Utility(0x2), { Reserved(4), Field(L"SenderClockTimestamp", 16, Role::Value) } })));
            add(Layout(0x0, L"DeltaClockstampTpqn", Join({ Utility(0x3), { Reserved(4), Field(L"TicksPerQuarterNote", 16, Role::Value) } })));
            add(Layout(0x0, L"DeltaClockstamp", Join({ Utility(0x4), { Field(L"TicksSinceLastEvent", 20, Role::Value) } })));

            // ---- 0x1 System common and system real time
            add(Layout(0x1, L"TimeCode", Join({ System(0xF1), Seven(L"TimeCode", Role::Value), { Reserved(8) } })));
            add(Layout(0x1, L"SongPosition", Join({ System(0xF2), Seven(L"SongPositionLsb", Role::Value), Seven(L"SongPositionMsb", Role::Value) })));
            add(Layout(0x1, L"SongSelect", Join({ System(0xF3), Seven(L"Song", Role::Value), { Reserved(8) } })));
            add(Layout(0x1, L"TuneRequest", Join({ System(0xF6), { Reserved(16) } })));
            add(Layout(0x1, L"SystemRealTime",
                { Type(0x1), Group(), Field(L"Status", 8, Role::Header), Reserved(16) },
                {
                    { L"0xF8", L"TimingClock" },
                    { L"0xFA", L"Start" },
                    { L"0xFB", L"Continue" },
                    { L"0xFC", L"Stop" },
                    { L"0xFE", L"ActiveSensing" },
                    { L"0xFF", L"Reset" },
                }));

            // ---- 0x2 MIDI 1.0 channel voice
            add(Layout(0x2, L"Midi1NoteOff", Join({ ChannelVoice(0x2, 0x8), Seven(L"Note", Role::Address), Seven(L"Velocity", Role::Value) })));
            add(Layout(0x2, L"Midi1NoteOn", Join({ ChannelVoice(0x2, 0x9), Seven(L"Note", Role::Address), Seven(L"Velocity", Role::Value) })));
            add(Layout(0x2, L"Midi1PolyPressure", Join({ ChannelVoice(0x2, 0xA), Seven(L"Note", Role::Address), Seven(L"Pressure", Role::Value) })));
            add(Layout(0x2, L"Midi1ControlChange", Join({ ChannelVoice(0x2, 0xB), Seven(L"Index", Role::Address), Seven(L"Data", Role::Value) })));
            add(Layout(0x2, L"Midi1ProgramChange", Join({ ChannelVoice(0x2, 0xC), Seven(L"Program", Role::Value), { Reserved(8) } })));
            add(Layout(0x2, L"Midi1ChannelPressure", Join({ ChannelVoice(0x2, 0xD), Seven(L"Pressure", Role::Value), { Reserved(8) } })));
            add(Layout(0x2, L"Midi1PitchBend", Join({ ChannelVoice(0x2, 0xE), Seven(L"PitchBendLsb", Role::Value), Seven(L"PitchBendMsb", Role::Value) })));

            // ---- 0x3 Data messages, 64 bits: System Exclusive (7-bit)
            {
                std::vector<UmpField> fields{
                    Type(0x3), Group(), Field(L"Status", 4, Role::Header), Field(L"ByteCount", 4, Role::Option, 0, L"#") };

                for (int32_t byte = 1; byte <= 6; byte++)
                {
                    auto const part = Seven(L"DataByte", Role::Value, byte);
                    fields.insert(fields.end(), part.begin(), part.end());
                }

                add(Layout(0x3, L"SysEx7", std::move(fields),
                    {
                        { L"0x0", L"SysExComplete" },
                        { L"0x1", L"SysExStart" },
                        { L"0x2", L"SysExContinue" },
                        { L"0x3", L"SysExEnd" },
                    }));
            }

            // ---- 0x4 MIDI 2.0 channel voice
            {
                auto const perNote = [&](uint8_t opcode, std::wstring_view name)
                    {
                        add(Layout(0x4, name, Join({ ChannelVoice(0x4, opcode), Seven(L"Note", Role::Address),
                            { Field(L"Index", 8, Role::Address), Field(L"Data", 32, Role::Value) } })));
                    };

                auto const controller = [&](uint8_t opcode, std::wstring_view name)
                    {
                        add(Layout(0x4, name, Join({ ChannelVoice(0x4, opcode), Seven(L"Bank", Role::Address), Seven(L"Index", Role::Address),
                            { Field(L"Data", 32, Role::Value) } })));
                    };

                auto const note = [&](uint8_t opcode, std::wstring_view name)
                    {
                        add(Layout(0x4, name, Join({ ChannelVoice(0x4, opcode), Seven(L"Note", Role::Address),
                            { Field(L"AttributeType", 8, Role::Option), Field(L"Velocity", 16, Role::Value), Field(L"AttributeData", 16, Role::Option) } })));
                    };

                perNote(0x0, L"RegisteredPerNoteController");
                perNote(0x1, L"AssignablePerNoteController");
                controller(0x2, L"RegisteredController");

                // Registered controllers whose data isn't one number
                auto const registered = [&](uint8_t index, std::wstring_view name, std::vector<UmpField> data)
                    {
                        add(Layout(0x4, name, Join({ ChannelVoice(0x4, 0x2), FixedSeven(L"Bank", 0x00), FixedSeven(L"Index", index), data })));
                    };

                registered(0x00, L"PitchBendSensitivity", { Field(L"Semitones", 7, Role::Value), Field(L"Cents", 7, Role::Value), Unused(18) });
                registered(0x02, L"CoarseTuning", { Field(L"CoarseTuning", 7, Role::Value), Unused(25) });
                registered(0x03, L"TuningProgramChange", { Field(L"TuningProgram", 7, Role::Value), Unused(25) });
                registered(0x04, L"TuningBankSelect", { Field(L"TuningBank", 7, Role::Value), Unused(25) });
                registered(0x06, L"MpeMcm", { Field(L"ChannelCount", 7, Role::Value), Unused(25) });
                registered(0x07, L"PerNotePitchBendSensitivity", { Field(L"HundredCents", 7, Role::Value), Field(L"HundredCentsFraction", 25, Role::Value) });

                controller(0x3, L"AssignableController");
                controller(0x4, L"RelativeRegisteredController");
                controller(0x5, L"RelativeAssignableController");

                add(Layout(0x4, L"PerNotePitchBend", Join({ ChannelVoice(0x4, 0x6), Seven(L"Note", Role::Address),
                    { Reserved(8), Field(L"Data", 32, Role::Value) } })));

                note(0x8, L"Midi2NoteOff");
                note(0x9, L"Midi2NoteOn");

                add(Layout(0x4, L"Midi2PolyPressure", Join({ ChannelVoice(0x4, 0xA), Seven(L"Note", Role::Address),
                    { Reserved(8), Field(L"Data", 32, Role::Value) } })));

                add(Layout(0x4, L"Midi2ControlChange", Join({ ChannelVoice(0x4, 0xB), Seven(L"Index", Role::Address),
                    { Reserved(8), Field(L"Data", 32, Role::Value) } })));

                add(Layout(0x4, L"PortamentoControl", Join({ ChannelVoice(0x4, 0xB), FixedSeven(L"Index", 0x54),
                    { Reserved(8), Field(L"SourceNote", 7, Role::Address), Unused(25) } })));

                add(Layout(0x4, L"OmniOffMono", Join({ ChannelVoice(0x4, 0xB), FixedSeven(L"Index", 0x7E),
                    { Reserved(8), Field(L"ChannelCount", 7, Role::Value), Unused(25) } })));

                add(Layout(0x4, L"Midi2ProgramChange", Join({ ChannelVoice(0x4, 0xC),
                    { Reserved(8), Reserved(7), Flag(L"BankValid", L"B") },
                    Seven(L"Program", Role::Value), { Reserved(8) },
                    Seven(L"BankMsb", Role::Address), Seven(L"BankLsb", Role::Address) })));

                add(Layout(0x4, L"Midi2ChannelPressure", Join({ ChannelVoice(0x4, 0xD), { Reserved(16), Field(L"Data", 32, Role::Value) } })));
                add(Layout(0x4, L"Midi2PitchBend", Join({ ChannelVoice(0x4, 0xE), { Reserved(16), Field(L"Data", 32, Role::Value) } })));

                add(Layout(0x4, L"PerNoteManagement", Join({ ChannelVoice(0x4, 0xF), Seven(L"Note", Role::Address),
                    { Reserved(6), Flag(L"Detach", L"D"), Flag(L"ResetControllers", L"S"), Reserved(32) } })));
            }

            // ---- 0x5 Data messages, 128 bits: System Exclusive (8-bit) and Mixed Data Set
            {
                std::vector<UmpField> fields{
                    Type(0x5), Group(), Field(L"Status", 4, Role::Header), Field(L"ByteCount", 4, Role::Option, 0, L"#"),
                    Field(L"StreamId", 8, Role::Address) };

                for (int32_t byte = 1; byte <= 13; byte++)
                {
                    fields.push_back(Field(L"DataByte", 8, Role::Value, byte));
                }

                add(Layout(0x5, L"SysEx8", std::move(fields),
                    {
                        { L"0x0", L"SysExComplete" },
                        { L"0x1", L"SysExStart" },
                        { L"0x2", L"SysExContinue" },
                        { L"0x3", L"SysExEnd" },
                    }));

                add(Layout(0x5, L"MixedDataSetHeader",
                    {
                        Type(0x5), Group(), Fixed(L"Status", 4, 0x8), Field(L"MixedDataSetId", 4, Role::Address, 0, L"ID"),
                        Field(L"ValidBytes", 16, Role::Value),
                        Field(L"ChunkCount", 16, Role::Value), Field(L"ChunkNumber", 16, Role::Value),
                        Field(L"ManufacturerId", 16, Role::Address), Field(L"DeviceId", 16, Role::Address),
                        Field(L"SubId", 16, Role::Address, 1), Field(L"SubId", 16, Role::Address, 2),
                    }));

                add(Layout(0x5, L"MixedDataSetPayload",
                    {
                        Type(0x5), Group(), Fixed(L"Status", 4, 0x9), Field(L"MixedDataSetId", 4, Role::Address, 0, L"ID"),
                        Field(L"Payload", 112, Role::Value),
                    }));
            }

            // ---- 0x6 to 0xC, reserved for future message types
            for (uint8_t const type : { uint8_t{ 0x6 }, uint8_t{ 0x7 }, uint8_t{ 0x8 }, uint8_t{ 0x9 }, uint8_t{ 0xA }, uint8_t{ 0xB }, uint8_t{ 0xC } })
            {
                add(Layout(type, L"ReservedType", { Type(type), Reserved(static_cast<uint8_t>(UmpWordsForMessageType(type) * 32 - 4)) }));
            }

            // ---- 0xD Flex Data
            add(Layout(0xD, L"SetTempo", Join({ Flex(0x00, 0x00, 0, 1), { Field(L"TempoUnits", 32, Role::Value), Reserved(32), Reserved(32) } })));

            add(Layout(0xD, L"SetTimeSignature", Join({ Flex(0x00, 0x01, 0, 1),
                { Field(L"Numerator", 8, Role::Value), Field(L"Denominator", 8, Role::Value), Field(L"ThirtySecondNotes", 8, Role::Value), Reserved(8),
                  Reserved(32), Reserved(32) } })));

            add(Layout(0xD, L"SetMetronome", Join({ Flex(0x00, 0x02, 0, 1),
                { Field(L"ClocksPerClick", 8, Role::Value),
                  Field(L"BarAccent", 8, Role::Value, 1), Field(L"BarAccent", 8, Role::Value, 2), Field(L"BarAccent", 8, Role::Value, 3),
                  Field(L"SubdivisionClicks", 8, Role::Value, 1), Field(L"SubdivisionClicks", 8, Role::Value, 2), Reserved(16),
                  Reserved(32) } })));

            add(Layout(0xD, L"SetKeySignature", Join({ Flex(0x00, 0x05, 0),
                { Field(L"SharpsFlats", 4, Role::Option), Field(L"TonicNote", 4, Role::Value), Reserved(24), Reserved(32), Reserved(32) } })));

            add(Layout(0xD, L"SetChordName", Join({ Flex(0x00, 0x06, 0),
                {
                    Field(L"SharpsFlats", 4, Role::Option), Field(L"TonicNote", 4, Role::Value), Field(L"ChordType", 8, Role::Value),
                    Field(L"AlterationType", 4, Role::Option, 1), Field(L"AlterationDegree", 4, Role::Value, 1),
                    Field(L"AlterationType", 4, Role::Option, 2), Field(L"AlterationDegree", 4, Role::Value, 2),
                    Field(L"AlterationType", 4, Role::Option, 3), Field(L"AlterationDegree", 4, Role::Value, 3),
                    Field(L"AlterationType", 4, Role::Option, 4), Field(L"AlterationDegree", 4, Role::Value, 4),
                    Reserved(16),
                    Field(L"BassSharpsFlats", 4, Role::Option), Field(L"BassNote", 4, Role::Value), Field(L"BassChordType", 8, Role::Value),
                    Field(L"BassAlterationType", 4, Role::Option, 1), Field(L"BassAlterationDegree", 4, Role::Value, 1),
                    Field(L"BassAlterationType", 4, Role::Option, 2), Field(L"BassAlterationDegree", 4, Role::Value, 2),
                } })));

            add(Layout(0xD, L"MetadataText", Join({ Flex(0x01, std::nullopt), { Field(L"Text", 96, Role::Value) } }),
                {
                    { L"0x00", L"UnknownMetadataText" },
                    { L"0x01", L"ProjectName" },
                    { L"0x02", L"SongName" },
                    { L"0x03", L"ClipName" },
                    { L"0x04", L"CopyrightNotice" },
                    { L"0x05", L"ComposerName" },
                    { L"0x06", L"LyricistName" },
                    { L"0x07", L"ArrangerName" },
                    { L"0x08", L"PublisherName" },
                    { L"0x09", L"PrimaryPerformerName" },
                    { L"0x0A", L"AccompanyingPerformerName" },
                    { L"0x0B", L"RecordingDate" },
                    { L"0x0C", L"RecordingLocation" },
                }));

            add(Layout(0xD, L"PerformanceText", Join({ Flex(0x02, std::nullopt), { Field(L"Text", 96, Role::Value) } }),
                {
                    { L"0x00", L"UnknownPerformanceText" },
                    { L"0x01", L"Lyrics" },
                    { L"0x02", L"LyricsLanguage" },
                    { L"0x03", L"Ruby" },
                    { L"0x04", L"RubyLanguage" },
                }));

            // ---- 0xE, reserved for a future message type
            add(Layout(0xE, L"ReservedType", { Type(0xE), Reserved(124) }));

            // ---- 0xF UMP Stream
            add(Layout(0xF, L"EndpointDiscovery", Join({ Stream(0x000),
                {
                    Field(L"UmpVersionMajor", 8, Role::Value), Field(L"UmpVersionMinor", 8, Role::Value),
                    Reserved(24), Reserved(3),
                    Flag(L"RequestStreamConfiguration", L"s"), Flag(L"RequestProductInstanceId", L"i"), Flag(L"RequestEndpointName", L"n"),
                    Flag(L"RequestDeviceIdentity", L"d"), Flag(L"RequestEndpointInfo", L"e"),
                    Reserved(32), Reserved(32),
                } })));

            add(Layout(0xF, L"EndpointInfo", Join({ Stream(0x001),
                {
                    Field(L"UmpVersionMajor", 8, Role::Value), Field(L"UmpVersionMinor", 8, Role::Value),
                    Flag(L"StaticFunctionBlocks", L"S"), Field(L"FunctionBlockCount", 7, Role::Value), Reserved(14),
                    Flag(L"Midi2Protocol", L"M2"), Flag(L"Midi1Protocol", L"M1"), Reserved(6),
                    Flag(L"ReceivesJr", L"RX"), Flag(L"SendsJr", L"TX"),
                    Reserved(32), Reserved(32),
                } })));

            {
                std::vector<UmpField> fields{ Stream(0x002) };
                fields.push_back(Reserved(16));
                fields.push_back(Reserved(8));

                for (int32_t byte = 1; byte <= 3; byte++)
                {
                    auto const part = Seven(L"SysExId", Role::Address, byte);
                    fields.insert(fields.end(), part.begin(), part.end());
                }

                for (auto const key : { L"DeviceFamilyLsb", L"DeviceFamilyMsb", L"DeviceModelLsb", L"DeviceModelMsb" })
                {
                    auto const part = Seven(key, Role::Address);
                    fields.insert(fields.end(), part.begin(), part.end());
                }

                for (int32_t level = 1; level <= 4; level++)
                {
                    auto const part = Seven(L"SoftwareRevision", Role::Value, level);
                    fields.insert(fields.end(), part.begin(), part.end());
                }

                add(Layout(0xF, L"DeviceIdentity", std::move(fields)));
            }

            add(Layout(0xF, L"EndpointName", Join({ Stream(0x003, false), { Field(L"EndpointNameText", 112, Role::Value) } })));
            add(Layout(0xF, L"ProductInstanceId", Join({ Stream(0x004, false), { Field(L"ProductInstanceIdText", 112, Role::Value) } })));

            add(Layout(0xF, L"StreamConfigurationRequest", Join({ Stream(0x005),
                { Field(L"Protocol", 8, Role::Value), Reserved(6), Flag(L"ReceivesJr", L"RX"), Flag(L"SendsJr", L"TX"),
                  Reserved(32), Reserved(32), Reserved(32) } })));

            add(Layout(0xF, L"StreamConfigurationNotification", Join({ Stream(0x006),
                { Field(L"Protocol", 8, Role::Value), Reserved(6), Flag(L"ReceivesJr", L"RX"), Flag(L"SendsJr", L"TX"),
                  Reserved(32), Reserved(32), Reserved(32) } })));

            add(Layout(0xF, L"FunctionBlockDiscovery", Join({ Stream(0x010),
                { Field(L"FunctionBlockNumber", 8, Role::Address), Reserved(6),
                  Flag(L"RequestFunctionBlockName", L"n"), Flag(L"RequestFunctionBlockInfo", L"i"),
                  Reserved(32), Reserved(32), Reserved(32) } })));

            add(Layout(0xF, L"FunctionBlockInfo", Join({ Stream(0x011),
                {
                    Flag(L"Active", L"a"), Field(L"FunctionBlockNumber", 7, Role::Address), Reserved(2),
                    Field(L"UiHint", 2, Role::Option, 0, L"UI"), Field(L"Midi1Port", 2, Role::Option, 0, L"M1"), Field(L"Direction", 2, Role::Option, 0, L"Dir"),
                    Field(L"FirstGroup", 8, Role::Address), Field(L"GroupCount", 8, Role::Value),
                    Field(L"MidiCiVersion", 8, Role::Value), Field(L"SysEx8Streams", 8, Role::Value),
                    Reserved(32), Reserved(32),
                } })));

            add(Layout(0xF, L"FunctionBlockName", Join({ Stream(0x012, false),
                { Field(L"FunctionBlockNumber", 8, Role::Address), Field(L"FunctionBlockNameText", 104, Role::Value) } })));

            add(Layout(0xF, L"StartOfClip", Join({ Stream(0x020), { Reserved(16), Reserved(32), Reserved(32), Reserved(32) } })));
            add(Layout(0xF, L"EndOfClip", Join({ Stream(0x021), { Reserved(16), Reserved(32), Reserved(32), Reserved(32) } })));

            return layouts;
        }
    }

    _Use_decl_annotations_
    uint8_t UmpWordsForMessageType(uint8_t messageType) noexcept
    {
        static constexpr uint8_t Words[16]{ 1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4 };
        return Words[messageType & 0xF];
    }

    std::vector<UmpMessageLayout> const& UmpMessageLayouts()
    {
        static std::vector<UmpMessageLayout> const layouts{ BuildLayouts() };
        return layouts;
    }
}
