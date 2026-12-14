// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "TransposeSourceTests.h"

#include "TransposeSource.h"

#include <array>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    std::array<uint32_t, 2> Midi1(uint8_t status, uint8_t group, uint8_t channel, uint8_t key, uint8_t value)
    {
        return { (0x2u << 28) | (static_cast<uint32_t>(group & 0x0F) << 24) | (static_cast<uint32_t>(status | (channel & 0x0F)) << 16) |
            (static_cast<uint32_t>(key & 0x7F) << 8) | (value & 0x7F), 0 };
    }

    std::array<uint32_t, 2> On(uint8_t key, uint8_t group = 0, uint8_t channel = 0, uint8_t velocity = 100)
    {
        return Midi1(0x90, group, channel, key, velocity);
    }

    std::array<uint32_t, 2> Off(uint8_t key, uint8_t group = 0, uint8_t channel = 0)
    {
        return Midi1(0x80, group, channel, key, 0);
    }

    std::array<uint32_t, 2> Midi2On(uint8_t key, uint16_t velocity)
    {
        return { (0x4u << 28) | (0x90u << 16) | (static_cast<uint32_t>(key) << 8), static_cast<uint32_t>(velocity) << 16 };
    }

    TransposeHeard Hear(TransposeInput& input, TransposeSourceSettings const& settings, std::array<uint32_t, 2> const& message)
    {
        auto const words = static_cast<uint8_t>((message[0] >> 28) == 0x4 ? 2 : 1);
        return input.Hear(settings, message.data(), words);
    }

    TransposeSourceSettings Keyboard()
    {
        TransposeSourceSettings settings{};
        settings.Endpoint = EndpointRef{ L"Keys", L"keys-id" };
        return settings;
    }
}

void TransposeSourceTests::KeysInsideTheRangeAreTakenAndTheRestPlayOn()
{
    auto settings = Keyboard();
    settings.OnlyKeysInRange = true;
    settings.LowestKey = 36;
    settings.HighestKey = 47;

    TransposeInput input{};

    // F1 sets the transpose: its distance from the no-transpose key, middle C.
    auto const f1 = Hear(input, settings, On(41));
    VERIFY_IS_TRUE(f1.Consumed);
    VERIFY_IS_TRUE(f1.Amount.has_value());
    VERIFY_ARE_EQUAL(41 - 60, *f1.Amount);

    // A key above the range plays on, and so does its note off.
    auto const c4 = Hear(input, settings, On(72));
    VERIFY_IS_FALSE(c4.Consumed);
    VERIFY_IS_FALSE(c4.Amount.has_value());
    VERIFY_IS_FALSE(Hear(input, settings, Off(72)).Consumed);

    // The range's ends are in it, given either way round.
    settings.LowestKey = 47;
    settings.HighestKey = 36;
    VERIFY_IS_TRUE(IsTransposeKey(settings, 36));
    VERIFY_IS_TRUE(IsTransposeKey(settings, 47));
    VERIFY_IS_FALSE(IsTransposeKey(settings, 48));

    // With the range off, every key sets it.
    settings.OnlyKeysInRange = false;
    VERIFY_IS_TRUE(Hear(input, settings, On(100)).Consumed);
}

void TransposeSourceTests::TheGroupAndChannelChooseWhatIsTaken()
{
    auto settings = Keyboard();
    settings.Group = 2;
    settings.Channel = 5;

    TransposeInput input{};
    VERIFY_IS_TRUE(Hear(input, settings, On(65, 2, 5)).Consumed);
    VERIFY_IS_FALSE(Hear(input, settings, On(65, 3, 5)).Consumed);
    VERIFY_IS_FALSE(Hear(input, settings, On(65, 2, 6)).Consumed);

    // Any group and any channel take them all.
    settings.Group = -1;
    settings.Channel = -1;
    VERIFY_IS_TRUE(Hear(input, settings, On(66, 3, 5)).Consumed);
    VERIFY_IS_TRUE(Hear(input, settings, On(67, 15, 15)).Consumed);
}

void TransposeSourceTests::ANoteOffGoesWhereItsNoteOnWent()
{
    auto settings = Keyboard();
    settings.OnlyKeysInRange = true;
    settings.LowestKey = 36;
    settings.HighestKey = 47;

    TransposeInput input{};

    // Taken, then the range moves away from it: its note off is still taken, so the track that
    // never heard the note on doesn't get a note off either.
    VERIFY_IS_TRUE(Hear(input, settings, On(40)).Consumed);

    // Played on, then the range moves over it: its note off still goes on, so the note it
    // started ends.
    VERIFY_IS_FALSE(Hear(input, settings, On(50)).Consumed);

    settings.LowestKey = 48;
    settings.HighestKey = 59;

    VERIFY_IS_TRUE(Hear(input, settings, Off(40)).Consumed);
    VERIFY_IS_FALSE(Hear(input, settings, Off(50)).Consumed);

    // A MIDI 1.0 note on with no velocity is a note off.
    VERIFY_IS_TRUE(Hear(input, settings, On(52)).Consumed);
    VERIFY_IS_TRUE(Hear(input, settings, On(52, 0, 0, 0)).Consumed);
    VERIFY_IS_FALSE(Hear(input, settings, Off(52)).Consumed);
}

void TransposeSourceTests::WhileHeldGoesBackOnceEveryKeyIsUp()
{
    auto settings = Keyboard();
    settings.Playing.WhileHeld = true;

    TransposeInput input{};
    VERIFY_ARE_EQUAL(2, *Hear(input, settings, On(62)).Amount);
    VERIFY_ARE_EQUAL(5, *Hear(input, settings, On(65)).Amount);

    // The key that set the amount is still down.
    VERIFY_IS_FALSE(Hear(input, settings, Off(62)).Amount.has_value());

    auto const last = Hear(input, settings, Off(65));
    VERIFY_IS_TRUE(last.Consumed);
    VERIFY_IS_TRUE(last.Amount.has_value());
    VERIFY_ARE_EQUAL(0, *last.Amount);

    // The key that set it going up while another is held hands back to that one.
    Hear(input, settings, On(62));
    Hear(input, settings, On(65));
    VERIFY_ARE_EQUAL(2, *Hear(input, settings, Off(65)).Amount);

    // The same key on two channels: up only when both are.
    settings.Channel = -1;
    input.Clear();
    Hear(input, settings, On(67, 0, 0));
    Hear(input, settings, On(67, 0, 1));
    VERIFY_IS_FALSE(Hear(input, settings, Off(67, 0, 0)).Amount.has_value());
    VERIFY_ARE_EQUAL(0, *Hear(input, settings, Off(67, 0, 1)).Amount);

    // Stays keeps the amount after the key goes up.
    settings.Playing.WhileHeld = false;
    VERIFY_ARE_EQUAL(7, *Hear(input, settings, On(67)).Amount);
    auto const stays = Hear(input, settings, Off(67));
    VERIFY_IS_TRUE(stays.Consumed);
    VERIFY_IS_FALSE(stays.Amount.has_value());
}

void TransposeSourceTests::PerNoteMessagesOfATakenKeyAreTakenToo()
{
    auto settings = Keyboard();
    settings.OnlyKeysInRange = true;
    settings.LowestKey = 36;
    settings.HighestKey = 47;

    TransposeInput input{};
    Hear(input, settings, On(40));

    // Poly pressure on the transpose key, and on a key that plays.
    VERIFY_IS_TRUE(Hear(input, settings, Midi1(0xA0, 0, 0, 40, 64)).Consumed);
    VERIFY_IS_FALSE(Hear(input, settings, Midi1(0xA0, 0, 0, 72, 64)).Consumed);

    // A MIDI 2.0 per-note pitch bend on the transpose key.
    std::array<uint32_t, 2> const bend{ (0x4u << 28) | (0x60u << 16) | (40u << 8), 0x80000000 };
    VERIFY_IS_TRUE(Hear(input, settings, bend).Consumed);

    // Channel messages are the track's, even while a transpose key is down.
    VERIFY_IS_FALSE(Hear(input, settings, Midi1(0xD0, 0, 0, 64, 0)).Consumed);
    VERIFY_IS_FALSE(Hear(input, settings, Midi1(0xB0, 0, 0, 1, 64)).Consumed);
}

void TransposeSourceTests::OtherTrafficIsLeftAlone()
{
    auto const settings = Keyboard();
    TransposeInput input{};

    // Clock and active sensing.
    std::array<uint32_t, 2> const clock{ (0x1u << 28) | (0xF8u << 16), 0 };
    std::array<uint32_t, 2> const sensing{ (0x1u << 28) | (0xFEu << 16), 0 };
    VERIFY_IS_FALSE(input.Hear(settings, clock.data(), 1).Consumed);
    VERIFY_IS_FALSE(input.Hear(settings, sensing.data(), 1).Consumed);

    // A MIDI 2.0 note on with no velocity sets nothing.
    auto const silent = Hear(input, settings, Midi2On(64, 0));
    VERIFY_IS_FALSE(silent.Consumed);
    VERIFY_IS_FALSE(silent.Amount.has_value());

    // One with a velocity does.
    VERIFY_ARE_EQUAL(4, *Hear(input, settings, Midi2On(64, 0x8000)).Amount);
}

void TransposeSourceTests::ATrackSharesTheKeyboardOnlyWhereGroupsAndChannelsMeet()
{
    auto settings = Keyboard();
    settings.Group = 0;
    settings.Channel = 0;

    VERIFY_IS_TRUE(TransposeSourceShares(settings, -1, AllChannels));
    VERIFY_IS_TRUE(TransposeSourceShares(settings, 0, 0x0001));
    VERIFY_IS_FALSE(TransposeSourceShares(settings, 1, AllChannels));
    VERIFY_IS_FALSE(TransposeSourceShares(settings, 0, 0x0002));

    // No source shares nothing.
    VERIFY_IS_FALSE(TransposeSourceShares(TransposeSourceSettings{}, -1, AllChannels));
}
