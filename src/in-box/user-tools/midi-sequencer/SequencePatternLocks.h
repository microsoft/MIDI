// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Step locks: a controller value for one step of a pattern's note lane only.
//
// A channel controller lock is sent just before the step's first hit and put back when the step's
// last hit ends, unless the next step of the lane that plays locks the same controller. What it's
// put back to is the value the pattern's own event lane for that controller (on the pattern's
// channel) is holding at that moment, and without one the pattern's "Restore to" value for the
// controller. A per-note lock on a MIDI 2.0 destination is a Registered or Assignable Per-Note
// Controller for just the step's note, sent before each of its hits, and is never put back. On a
// MIDI 1.0 destination a Registered Per-Note Controller with a channel controller of the same
// meaning is sent as that controller, with the restore, and the rest are what MIDI 1.0 can't say.
// A step that doesn't play sends no locks. Free of pch.h and XAML like the rest of the model.

#include <sal.h>

#include <cstdint>
#include <optional>

#include "SequenceModel.h"

namespace midisequencer
{
    class PatternTimer;

    // Whether a target can be a step lock: a channel controller, or a Registered or Assignable
    // Per-Note Controller.
    bool IsStepLockTarget(_In_ LaneTarget target) noexcept;

    // The channel controller with the same meaning as Registered Per-Note Controller number, for a
    // MIDI 1.0 destination (M2-104-UM v1.1.2, Table 22): Modulation, Breath, Volume, Balance, Pan,
    // Expression, Sound Controllers 1 to 10 and Effects 1 to 3 Depth have the same numbers.
    std::optional<uint8_t> Midi1ControllerForRegistered(_In_ uint8_t number) noexcept;

    // The channel controller a lock sets and puts back: a controller lock's own, and on a MIDI 1.0
    // destination a Registered Per-Note Controller's equivalent. None for a per-note lock on MIDI
    // 2.0, or one MIDI 1.0 can't say.
    std::optional<uint8_t> LockChannelController(_In_ StepLock const& lock, _In_ bool midi2) noexcept;

    // What a channel controller goes back to after a lock when nothing else says: volume 100,
    // expression 127, balance, pan and the sound controllers in the middle, reverb 40, and 0 for
    // everything else. 32 bits like a lane point.
    uint32_t DefaultLockRestore(_In_ uint8_t controller) noexcept;

    // The pattern's "Restore to" value for a controller: its own, or the default.
    uint32_t LockRestoreValue(_In_ PatternSettings const& pattern, _In_ uint8_t controller) noexcept;

    // Sets a controller's "Restore to" value. The default isn't stored.
    void SetLockRestore(_Inout_ PatternSettings& pattern, _In_ uint8_t controller, _In_ uint32_t value);

    // The step's lock for a target and number, if it has one.
    StepLock const* FindStepLock(_In_ PatternStep const& step, _In_ LaneTarget target, _In_ uint8_t number) noexcept;

    // Adds a lock, or changes the value of the one with the same target and number. False when the
    // target can't be a lock or the step already has MaximumStepLocks others.
    bool SetStepLock(_Inout_ PatternStep& step, _In_ StepLock const& lock) noexcept;

    // Takes a lock off. False when the step didn't have it.
    bool RemoveStepLock(_Inout_ PatternStep& step, _In_ LaneTarget target, _In_ uint8_t number) noexcept;

    // Whether any step of the pattern has a lock, or the pattern keeps any "Restore to" value.
    bool PatternUsesLocks(_In_ PatternSettings const& pattern) noexcept;

    // Whether any of the pattern's steps locks this channel controller.
    bool PatternLocksController(_In_ PatternSettings const& pattern, _In_ uint8_t controller) noexcept;

    // Keeps a step's locks valid: lock targets only, numbers in range, one per target and number,
    // at most MaximumStepLocks, and the unused slots at their defaults.
    void NormalizeStepLocks(_Inout_ PatternStep& step) noexcept;

    // Keeps the "Restore to" values sorted by controller, one each, in range, and without defaults.
    void NormalizeLockRestores(_Inout_ PatternSettings& pattern);

    // The message a lock sends: a MIDI 2.0 Control Change on channel, or a Registered or Assignable
    // Per-Note Controller for note on channel. Group 0, like every rendered message.
    void BuildLockMessage(_In_ StepLock const& lock, _In_ uint8_t channel, _In_ uint8_t note, _Out_ ClipEvent& event) noexcept;

    // A Control Change that puts controller back to value.
    void BuildLockRestoreMessage(_In_ uint8_t controller, _In_ uint8_t channel, _In_ uint32_t value, _Out_ ClipEvent& event) noexcept;

    // What controller goes back to at tick, in the pass that starts at passStart: the value the
    // pattern's last event lane for that controller on the pattern's channel last sent at or before
    // tick in this pass (or, before its first step here, in the pass before), and otherwise the
    // pattern's "Restore to" value. timing is the pass's. Allocates nothing.
    uint32_t LockRestoreAt(
        _In_ Clip const& clip,
        _In_ PatternTimer const& timing,
        _In_ int64_t passStart,
        _In_ int64_t passEnd,
        _In_ uint64_t pass,
        _In_ bool fill,
        _In_ uint8_t controller,
        _In_ int64_t tick) noexcept;
}
