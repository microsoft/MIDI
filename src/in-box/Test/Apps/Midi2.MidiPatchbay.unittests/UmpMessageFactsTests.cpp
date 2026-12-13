// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "UmpMessageFactsTests.h"

#include "UmpMessageFacts.h"

#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Utilities.Messages.h>

#include <cstdint>

using namespace WEX::Common;
using namespace WEX::Logging;

namespace
{
    namespace midi2 = ::winrt::Windows::Devices::Midi2;
    namespace midi2msg = ::winrt::Windows::Devices::Midi2::Utilities::Messages;

    using Facts = ::midiapp::UmpMessageFacts;
}

void UmpMessageFactsTests::EveryTypeMatchesTheSdk()
{
    VERIFY_IS_TRUE(Facts::Initialize());

    for (uint32_t type = 0; type < 16; type++)
    {
        auto const firstWord = type << 28;
        auto const messageType = static_cast<midi2::MidiMessageType>(type);

        auto const expectedWords = static_cast<uint8_t>(midi2msg::MidiMessageHelper::GetPacketTypeFromMessageFirstWord(firstWord));
        auto const expectedGroup = midi2msg::MidiMessageHelper::MessageTypeHasGroupField(messageType);
        auto const expectedChannel = midi2msg::MidiMessageHelper::MessageTypeHasChannelField(messageType);

        Log::Comment(String().Format(L"Type %X: %u words, group %d, channel %d",
            type, static_cast<uint32_t>(expectedWords), expectedGroup ? 1 : 0, expectedChannel ? 1 : 0));

        auto const& facts = Facts::ForType(static_cast<uint8_t>(type));

        VERIFY_ARE_EQUAL(expectedWords, facts.WordCount);
        VERIFY_ARE_EQUAL(expectedGroup, facts.HasGroup);
        VERIFY_ARE_EQUAL(expectedChannel, facts.HasChannel);

        // Every type is a whole message of 1 to 4 words, so the router never stalls on one.
        VERIFY_IS_TRUE(facts.WordCount >= 1 && facts.WordCount <= 4);

        // Only the type decides, whatever the rest of the first word holds.
        auto const busyWord = firstWord | 0x0FFFFFFFu;

        VERIFY_ARE_EQUAL(expectedWords, Facts::WordCount(busyWord));
        VERIFY_ARE_EQUAL(expectedGroup, Facts::HasGroup(busyWord));
        VERIFY_ARE_EQUAL(expectedChannel, Facts::HasChannel(busyWord));
    }
}

void UmpMessageFactsTests::GroupAndChannelChangeOnlyTheirOwnBits()
{
    constexpr uint32_t word = 0x4A9B3C5Du;

    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0xA), Facts::GroupIndex(word));
    VERIFY_ARE_EQUAL(static_cast<uint8_t>(0xB), Facts::ChannelIndex(word));

    VERIFY_ARE_EQUAL(0x439B3C5Du, Facts::WithGroupIndex(word, 3));
    VERIFY_ARE_EQUAL(0x4A963C5Du, Facts::WithChannelIndex(word, 6));

    // An index that doesn't fit the field leaves the word alone rather than spilling into the
    // message type or the status.
    VERIFY_ARE_EQUAL(word, Facts::WithGroupIndex(word, 16));
    VERIFY_ARE_EQUAL(word, Facts::WithChannelIndex(word, 255));
}
