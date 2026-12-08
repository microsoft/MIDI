// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Momentary mute and solo, and mute groups (design section 76, idea 8 of section 66.3).
//
// - A mute group is a letter, A to H, on a track. Unmuting a track in a group mutes every other
//   track in that group, so only one plays at a time. It's an edit to undo, like any mute.
// - Holding M or S (or a remote control button) flips the track's mute or solo only while it's
//   held. A held mute that lets a grouped track play mutes the rest of its group while it's held
//   too. Nothing held is saved or undone: it changes only the copy of the sequence the engine
//   plays and how the buttons look.
// - A quick press on M or S still clicks it. MomentaryPress tells a click from a hold.
//
// Free of pch.h and XAML, so the unit tests use it unchanged.

#include <sal.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // Groups are 1 to 8, A to H. 0 is no group.
    inline constexpr uint8_t MuteGroupCount = 8;

    // "A" for group 1 to "H" for group 8, and empty for no group.
    std::wstring MuteGroupLetter(_In_ uint8_t group);

    // 1 to 8 for "A" to "H" (or "a" to "h"), and 0 for anything else.
    uint8_t MuteGroupFromLetter(_In_ std::wstring_view letter) noexcept;

    // Turns a track's mute on or off. Turning it off on a track in a mute group turns it on for
    // every other track in that group, folders included. False when there's no such track.
    bool SetTrackMuted(_Inout_ Sequence& sequence, _In_ std::wstring_view trackId, _In_ bool muted);

    // Where a hold comes from. A switch held from two places is let go when both let go.
    enum class MomentarySource : uint8_t
    {
        Header = 0,
        Mixer = 1,
        Remote = 2,
    };

    // The tracks whose mute (or solo) is held, each with a bit for each place holding it.
    class HeldSwitches
    {
    public:
        // Each says whether the track's held state changed.
        bool Press(_In_ std::wstring const& trackId, _In_ MomentarySource source);
        bool Release(_In_ std::wstring const& trackId, _In_ MomentarySource source);

        // Lets go of everything one place holds. Whether any track's held state changed.
        bool ReleaseAll(_In_ MomentarySource source);

        bool IsHeld(_In_ std::wstring const& trackId) const;
        bool IsHeldBy(_In_ std::wstring const& trackId, _In_ MomentarySource source) const;
        bool Empty() const noexcept;

    private:
        std::unordered_map<std::wstring, uint8_t> m_held{};
    };

    struct MuteSoloShown
    {
        bool Muted{ false };
        bool Soloed{ false };

        bool operator==(MuteSoloShown const&) const = default;
    };

    // The tracks the held switches change, with their mute and solo while held. A held switch
    // flips the track's own; a held mute that unmutes a track in a mute group mutes the other
    // tracks in the group that aren't held themselves. Tracks that aren't changed aren't listed.
    std::unordered_map<std::wstring, MuteSoloShown> HeldMuteSolo(
        _In_ Sequence const& sequence,
        _In_ HeldSwitches const& mutes,
        _In_ HeldSwitches const& solos);

    // Puts HeldMuteSolo's changes on the tracks, folders included.
    void ApplyMuteSolo(
        _Inout_ std::vector<Track>& tracks,
        _In_ std::unordered_map<std::wstring, MuteSoloShown> const& changes);

    // A press held this long becomes a hold. A shorter one is a click.
    inline constexpr uint64_t MomentaryHoldMilliseconds = 300;

    enum class PressEnd : uint8_t
    {
        Nothing,    // there wasn't a press
        Click,      // a short press: toggle the switch as a click does
        LetGo,      // the end of a hold: let go of it
    };

    // One button's press, from the pointer, a finger, or Space or Enter.
    class MomentaryPress
    {
    public:
        void Press(_In_ uint64_t nowMilliseconds) noexcept;

        // True once, when a press has lasted MomentaryHoldMilliseconds and becomes a hold.
        bool HoldIfDue(_In_ uint64_t nowMilliseconds) noexcept;

        // How long until HoldIfDue is due, or 0 when it is (or there's no press).
        uint64_t MillisecondsUntilHold(_In_ uint64_t nowMilliseconds) const noexcept;

        PressEnd Release() noexcept;

        // The press ends without a click: the focus left, or the button went away.
        PressEnd Cancel() noexcept;

        bool IsDown() const noexcept { return m_down; }
        bool IsHeld() const noexcept { return m_held; }

    private:
        bool m_down{ false };
        bool m_held{ false };
        uint64_t m_pressedAt{ 0 };
    };
}
