// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The remote control map (design section 16): which incoming message does what, and what the
// sequencer sends back so a surface can light up what's playing. Every message is one a MIDI 1.0
// controller can send. MIDI 2.0 versions of the same notes and controllers work too.
//
//   Channels 1 to 15 of group 1 are tracks 1 to 15, in track list order with folders left out (a
//   pinned track keeps its place in the list). Group 2 holds tracks 16 to 30, and so on. On a
//   track's channel:
//     note 0 to 63     launch the clip in scenes 1 to 64 (an empty slot stops the track)
//     note 64          stop the track
//     note 65          back to the timeline
//     controller 20    mute, 21 solo, 22 record arm, 23 live transpose, 24 freeze the generators
//                      the track plays (64 and up is on)
//     controller 26    momentary mute, 27 momentary solo (design section 76): 64 and up holds the
//                      track's mute or solo the other way round, below 64 lets go
//   Channel 16 of group 1 is the whole sequence:
//     note 0 to 63     launch scenes 1 to 64
//     note 64          stop every track, 65 every track back to the timeline
//     note 96 play, 97 stop, 98 record, 99 loop, 100 metronome, 101 go to the start,
//     102 live transpose on or off
//     note 103 to 107  performance effects while held: repeat 1/4, repeat 1/8, repeat 1/16, half
//                      time, fill (design section 74). Note on holds, note off lets go.
//     note 108         the setlist's next song, 109 its previous song (design section 79)
//     note 110 to 117  recall performance states 1 to 8, in the order the lists show them (design
//                      section 80)
//     controller 24    Intensity, 0 to 150%, and 25 Variation, 0 to 200% (design section 75),
//                      from the bottom of the controller's travel to the top
//
// Notes act when they go on. A note off, or a note on at velocity 0, does nothing, except for the
// performance effects. What goes back is the same notes and controllers: a note on at 127 for a
// clip that's playing or recording, for a transport button that's on and for an effect that's
// held, and a note off when it isn't; controllers 26 and 27 at 127 while they're held; controllers at 127 or 0, and Intensity and Variation where
// a fader would be for them.
//
// Free of pch.h and XAML, so the unit tests use it unchanged.

#include <sal.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr size_t RemoteTracksPerGroup = 15;
    inline constexpr size_t RemoteMaximumTracks = RemoteTracksPerGroup * 16;
    inline constexpr size_t RemoteMaximumScenes = 64;
    inline constexpr uint8_t RemoteSequenceChannel = 15;

    inline constexpr uint8_t RemoteNoteStop = 64;
    inline constexpr uint8_t RemoteNoteToTimeline = 65;
    inline constexpr uint8_t RemoteNotePlay = 96;
    inline constexpr uint8_t RemoteNoteStopTransport = 97;
    inline constexpr uint8_t RemoteNoteRecord = 98;
    inline constexpr uint8_t RemoteNoteLoop = 99;
    inline constexpr uint8_t RemoteNoteMetronome = 100;
    inline constexpr uint8_t RemoteNoteGoToStart = 101;
    inline constexpr uint8_t RemoteNoteLiveTranspose = 102;

    // The first of the five performance effect notes, in PerformanceEffect order.
    inline constexpr uint8_t RemoteNoteFirstEffect = 103;
    inline constexpr size_t RemoteEffectCount = 5;

    // The setlist (design section 79). Notes on the sequence's channel; nothing is sent back.
    inline constexpr uint8_t RemoteNoteSetlistNext = 108;
    inline constexpr uint8_t RemoteNoteSetlistPrevious = 109;

    // Performance states 1 to 8 (design section 80). Notes on the sequence's channel, acting on
    // note on; nothing is sent back.
    inline constexpr uint8_t RemoteNoteFirstState = 110;
    inline constexpr size_t RemoteStateCount = 8;

    inline constexpr uint8_t RemoteControllerMute = 20;
    inline constexpr uint8_t RemoteControllerSolo = 21;
    inline constexpr uint8_t RemoteControllerArm = 22;
    inline constexpr uint8_t RemoteControllerTranspose = 23;
    inline constexpr uint8_t RemoteControllerFreeze = 24;

    // Held only while 64 and up (design section 76). 25 is left free on a track's channel.
    inline constexpr uint8_t RemoteControllerMomentaryMute = 26;
    inline constexpr uint8_t RemoteControllerMomentarySolo = 27;

    // On the sequence's channel (design section 75). Controller 24 on a track's channel is Freeze.
    inline constexpr uint8_t RemoteControllerIntensity = 24;
    inline constexpr uint8_t RemoteControllerVariation = 25;

    enum class RemoteAction : uint8_t
    {
        LaunchSlot,
        StopTrack,
        TrackToTimeline,
        Mute,
        Solo,
        Arm,
        LaunchScene,
        StopAll,
        AllToTimeline,
        Play,
        Stop,
        Record,
        Loop,
        Metronome,
        GoToStart,

        // A track's T, and the sequence's live transpose button (design section 66).
        Transpose,
        LiveTranspose,

        // Freeze the generators a track plays (design section 72).
        Freeze,

        // Hold a performance effect, or let go of it (design section 74). Effect is which.
        Effect,

        // Set Intensity or Variation (design section 75) from Value.
        Intensity,
        Variation,

        // Hold a track's mute or solo the other way round, or let go (design section 76).
        MomentaryMute,
        MomentarySolo,

        // The setlist's next or previous song (design section 79).
        SetlistNext,
        SetlistPrevious,

        // Recall a performance state (design section 80). State is which, from 0.
        RecallState,
    };

    struct RemoteCommand
    {
        RemoteAction Action{ RemoteAction::Play };

        // Counted from 0. Track is an index into RemoteTrackOrder.
        size_t Track{ 0 };
        size_t Scene{ 0 };

        // For mute, solo, arm, a track's T, Freeze, a momentary mute or solo, and an effect held.
        bool On{ false };

        // For an effect: 0 to 4, in PerformanceEffect order.
        uint8_t Effect{ 0 };

        // For a performance state: 0 to 7.
        uint8_t State{ 0 };

        // For Intensity and Variation: the controller's value, 7 bits, or 32 when Wide (MIDI 2.0).
        uint32_t Value{ 0 };
        bool Wide{ false };

        bool operator==(RemoteCommand const&) const = default;
    };

    // What an incoming message asks for, or nothing for a message the map doesn't use.
    std::optional<RemoteCommand> ParseRemoteMessage(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    // The tracks the map can reach, in track list order, folders left out.
    std::vector<std::wstring> RemoteTrackOrder(_In_ Sequence const& sequence);

    // What a surface shows. Slots holds, for each track the map reaches, whether each scene's
    // clip is playing or recording.
    struct RemoteState
    {
        std::vector<std::vector<bool>> SlotsLit{};
        std::vector<bool> Muted{};
        std::vector<bool> Soloed{};
        std::vector<bool> Armed{};
        std::vector<bool> Transpose{};
        std::vector<bool> Frozen{};

        // Momentary mutes and solos held now, from anywhere (design section 76).
        std::vector<bool> MuteHeld{};
        std::vector<bool> SoloHeld{};

        bool Playing{ false };
        bool Recording{ false };
        bool Loop{ false };
        bool Metronome{ false };
        bool LiveTranspose{ false };

        // Which performance effects are held, in PerformanceEffect order.
        std::array<bool, RemoteEffectCount> Effects{};

        // Where a fader for Intensity and Variation would sit, 0 to 127 (ControllerPosition).
        uint8_t Intensity{ 0 };
        uint8_t Variation{ 0 };

        bool operator==(RemoteState const&) const = default;
    };

    // The MIDI 1.0 messages, one word each, that bring a surface from what it showed to what it
    // should show now. With nothing before, everything is sent, so a surface that just connected
    // catches up.
    std::vector<uint32_t> RemoteFeedback(_In_opt_ RemoteState const* before, _In_ RemoteState const& now);

    // Where a track's messages go on the map: its group and channel.
    std::pair<uint8_t, uint8_t> RemoteTrackAddress(_In_ size_t track) noexcept;

    // The product instance id the sequencer's endpoint declares: "midi-sequencer" in slot 0 (the
    // first copy of the app with an endpoint open), then "midi-sequencer-001", "midi-sequencer-002"
    // and so on. The same id every time lets Windows find the device it already knows. A new id
    // each time would leave another device behind in the registry every time the app runs.
    inline constexpr uint32_t RemoteEndpointSlots = 1000;
    std::wstring RemoteEndpointInstanceId(_In_ uint32_t slot);

    // The lowest slot that claim takes, trying each from 0 in turn, or nothing when it takes none.
    std::optional<uint32_t> ClaimRemoteEndpointSlot(_In_ std::function<bool(uint32_t)> const& claim);
}
