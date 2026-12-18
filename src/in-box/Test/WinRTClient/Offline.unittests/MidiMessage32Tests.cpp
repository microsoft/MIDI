// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "Feature_Servicing_MIDI2ApiBugFixes.h"
#include <MemoryBuffer.h>

void MidiMessage32Tests::TestFillBufferCopiesOneWord()
{
    if (!Feature_Servicing_MIDI2ApiBugFixes::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDI2ApiBugFixes is disabled. Skipping.");
        return;
    }

    MidiMessage32 const packet{ 0, 0x20903C64u };
    winrt::Windows::Foundation::MemoryBuffer buffer{ 9 };
    auto const reference = buffer.CreateReference();
    auto const access = reference.as<::Windows::Foundation::IMemoryBufferByteAccess>();
    BYTE* data{};
    UINT32 capacity{};
    VERIFY_SUCCEEDED(access->GetBuffer(&data, &capacity));
    VERIFY_ARE_EQUAL(9u, capacity);
    std::memset(data, 0xAA, capacity);

    VERIFY_ARE_EQUAL(uint8_t{ 4 }, packet.FillBuffer(5, buffer));
    VERIFY_ARE_EQUAL(uint8_t{ 4 }, packet.FillBuffer(1, buffer));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, packet.FillBuffer(6, buffer));
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, packet.FillBuffer(UINT32_MAX, buffer));
    uint8_t const expected[]{ 0xAA, 0x64, 0x3C, 0x90, 0x20, 0x64, 0x3C, 0x90, 0x20 };
    VERIFY_ARE_EQUAL(0, std::memcmp(expected, data, sizeof(expected)));
}


void MidiMessage32Tests::TestCreateEmpty()
{
    MidiMessage32 ump;

    VERIFY_ARE_EQUAL(ump.MessageType(), static_cast<MidiMessageType>(0x0));
    VERIFY_ARE_EQUAL(ump.Word0(), 0x0u);
    VERIFY_ARE_EQUAL(ump.PeekFirstWord(), 0x0u);
}

void MidiMessage32Tests::TestMessageAndPacketType()
{
    auto mt = MidiMessageType::Midi1ChannelVoice32;

    MidiMessage32 ump;
    ump.MessageType(mt);

    VERIFY_ARE_EQUAL(ump.MessageType(), mt);
    VERIFY_ARE_EQUAL(ump.PacketType(), MidiPacketType::UniversalMidiPacket32);
}


void MidiMessage32Tests::TestCreateFromWords()
{
    uint32_t word0{ 0x28675309u };
    uint64_t ts{ MidiClock::Now() };

    MidiMessage32 originalUmp(ts, word0);
    
    VERIFY_ARE_EQUAL(originalUmp.Timestamp(), ts);
    VERIFY_ARE_EQUAL(originalUmp.Word0(), word0);

    VERIFY_ARE_EQUAL(originalUmp.MessageType(), static_cast<MidiMessageType>(0x2));

}

//void MidiMessage32Tests::TestCreateFromArray()
//{
//
//}

void MidiMessage32Tests::TestCreateFromStruct()
{
    MidiMessageStruct s{ };
    uint64_t ts{ MidiClock::Now() };

    s.Word0 = 0x21234567u;
    s.Word1 = 0xF0F0F0F0u;
    s.Word2 = 0x03263727u;
    s.Word3 = 0xDEADBEEFu;

    auto ump = MidiMessage32::CreateFromStruct(ts, s);

    VERIFY_ARE_EQUAL(ump.Timestamp(), ts);
    VERIFY_ARE_EQUAL(ump.PeekFirstWord(), s.Word0);
    VERIFY_ARE_EQUAL(ump.MessageType(), static_cast<MidiMessageType>(0x02));
    VERIFY_ARE_EQUAL(ump.Word0(), s.Word0);
}

void MidiMessage32Tests::TestInterfaceCasting()
{
    auto mt = MidiMessageType::Midi1ChannelVoice32;

    MidiMessage32 originalUmp;
    originalUmp.Word0(0x08675309u);
    originalUmp.MessageType(mt);        // set message type after the word because it changes Word0

    VERIFY_ARE_EQUAL(originalUmp.MessageType(), mt);
    VERIFY_ARE_EQUAL(originalUmp.PacketType(), MidiPacketType::UniversalMidiPacket32);

    // cast as the interface
    IMidiUniversalPacket iface = originalUmp.as<IMidiUniversalPacket>();
    VERIFY_ARE_EQUAL(iface.MessageType(), mt);
    VERIFY_ARE_EQUAL(iface.PacketType(), MidiPacketType::UniversalMidiPacket32);

    // recast from the interface back to the UMP type to validate data is still there
    MidiMessage32 recastUmp = iface.as<MidiMessage32>();
    VERIFY_ARE_EQUAL(recastUmp.MessageType(), mt);
    VERIFY_ARE_EQUAL(recastUmp.PacketType(), MidiPacketType::UniversalMidiPacket32);
    VERIFY_ARE_EQUAL(recastUmp.Word0(), originalUmp.Word0());
}

