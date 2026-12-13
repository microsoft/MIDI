// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// UMP messages between the MIDI 1.0 and MIDI 2.0 Protocols, with libmidi2 doing the translation
// (M2-104-UM appendix D.3). Deliberately free of pch.h, WinRT and XAML, so the unit tests compile
// it unchanged. A project that takes it uses vcpkg's libmidi2 and marks the file NotUsing.
//
// The Windows MIDI Sequencer upgrades clips with it when it writes a MIDI Clip File, and the
// Windows MIDI Multitool's Translation page goes both ways with it.

#include <sal.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace midiapp
{
    // One UMP message and when it happens. Tick is whatever the caller counts in; nothing here
    // looks at it except to keep the order.
    struct TimedUmp
    {
        int64_t Tick{ 0 };
        std::array<uint32_t, 4> Words{};
        uint8_t WordCount{ 0 };

        bool operator==(TimedUmp const&) const = default;
    };

    // How many words a UMP is, from the message type in its first word (M2-104-UM 2.1.4).
    uint8_t UmpWordCount(_In_ uint32_t firstWord) noexcept;

    // Words cut into whole messages, all at tick 0. Nothing when the words don't end on a whole
    // message.
    std::optional<std::vector<TimedUmp>> SplitUmpMessages(_In_ std::span<uint32_t const> words);

    // MIDI 1.0 channel voice messages (UMP type 2) as MIDI 2.0 ones (type 4):
    //
    //   - Bank select (CC 0 and CC 32) goes into the program change after it, with the bank valid
    //     bit set. libmidi2 sets it only when both bank controllers came first.
    //   - RPN and NRPN runs (CC 101, 100, 99, 98, 6 and 38) become registered and assignable
    //     controllers.
    //   - None of those controllers is kept on its own, and neither is the RPN null function.
    //
    // Every message that isn't MIDI 1.0 channel voice passes through unchanged.
    class Midi2ProtocolUpgrade
    {
    public:
        Midi2ProtocolUpgrade();
        ~Midi2ProtocolUpgrade();

        Midi2ProtocolUpgrade(Midi2ProtocolUpgrade const&) = delete;
        Midi2ProtocolUpgrade& operator=(Midi2ProtocolUpgrade const&) = delete;

        // Sorts the events by tick, then translates them in that order. Bank selects and RPN
        // selections carry over to the next call, so call it for the parts of one stream in
        // order. A data entry that never got its CC 38 goes out at the tick of its CC 6, once the
        // next message on its channel arrives or the call ends.
        void Upgrade(_Inout_ std::vector<TimedUmp>& events);

    private:
        struct State;
        std::unique_ptr<State> m_state;
    };

    // MIDI 2.0 channel voice messages (UMP type 4) as MIDI 1.0 ones (type 2): velocities and
    // values scaled down, a registered or assignable controller as its four control changes, and
    // a program change with a bank as CC 0, CC 32 and the program change. What MIDI 1.0 can't
    // carry, such as per-note controllers and per-note pitch bend, and 8-bit system exclusive
    // (type 5), is left out and counted in dropped. Everything else passes through unchanged.
    std::vector<TimedUmp> DowngradeToMidi1(_In_ std::span<TimedUmp const> events, _Out_ size_t& dropped);
}
