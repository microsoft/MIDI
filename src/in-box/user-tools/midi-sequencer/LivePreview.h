// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The clip editor's previews while playing (BL05 and BL06, design live-preview-context-proposal.md).
// Playback and the previews move a clip's notes for live transpose and the chord from the keyboard
// by the same rules, kept here, so what the editor shows can't drift from what's heard. The heard
// record (HeardRecord.h) says which context the pass being heard was rendered with.
//
// Free of pch.h and WinRT, so the unit tests use it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>

#include "HeardRecord.h"
#include "LiveChords.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // A note number moved by live transpose at a song tick: by amount semitones, or, with
    // scaleSteps, by as many steps of the scale there as amount is from the no-transpose key
    // (design section 70).
    uint8_t LiveTransposedNumber(_In_opt_ Sequence const* sequence, _In_ uint8_t number, _In_ int64_t songTick, _In_ int32_t amount,
        _In_ bool scaleSteps, _In_ uint8_t noTransposeKey) noexcept;

    // How one pass of a clip reads live transpose and the chord from the keyboard (design sections
    // 66 and 69).
    struct ClipLiveRules
    {
        // Whether the clip plays anything differently for the Key and chords row.
        bool Follows{ false };

        // What the clip reads the key with: moved by the shift only for a generator that reads
        // the song's key moved, so its notes aren't moved again.
        LiveHarmony Key{};

        // What the arpeggiator, the Strum and Block chords read the row's chords with.
        LiveHarmony Chords{};

        // Notes live transpose doesn't move after they're made.
        bool SkipsMove{ false };

        // Notes made from the row's chords, which end where a new chord from the keyboard starts.
        bool ReadsChords{ false };
    };

    // The rules for a pass of a clip starting at passSongTick. live carries the shift (Shift) and
    // the chord from the keyboard.
    ClipLiveRules LiveRulesFor(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ int64_t passSongTick, _In_ LiveHarmony const& live) noexcept;

    // What a pass of a clip is heard with while playing, for the previews (HarmonyFollow.h,
    // SequencePattern.h). Left out, a preview shows the pass as it plays with nothing live.
    struct LivePlayContext
    {
        // Live transpose's shift, in semitones or scale steps, and the chord from the keyboard.
        LiveHarmony Harmony{};

        // Whether the track moves with live transpose.
        bool Transposes{ false };

        bool Fill{ false };

        // Where the pass starts in the song, for a launched clip, which plays on its own clock.
        std::optional<int64_t> PassStart{};

        bool operator==(_In_ LivePlayContext const& other) const noexcept;
    };

    // A note number as it's heard: moved by live transpose, unless the track doesn't move or the
    // clip's notes were made already moved.
    uint8_t LiveHeardNumber(_In_ Sequence const& sequence, _In_ ClipLiveRules const& rules, _In_ LivePlayContext const& live, _In_ uint8_t number,
        _In_ int64_t songTick) noexcept;

    // The pass of a clip heard now, and what it's heard with.
    struct HeardPass
    {
        uint64_t Pass{ 0 };
        LivePlayContext Context{};
        bool Launched{ false };

        bool operator==(HeardPass const&) const = default;
    };

    // The pass of a clip a stretch of the heard record plays at position, the song tick under the
    // playhead: the pass of placement there when the track plays its timeline, or the pass a
    // launched copy of the clip has got to. Nothing when what's heard isn't this clip, so the
    // preview shows what it shows while stopped.
    std::optional<HeardPass> HeardPassOf(_In_ HeardStretch const& stretch, _In_ Clip const& clip, _In_opt_ Placement const* placement,
        _In_ int64_t placementLength, _In_ int64_t position) noexcept;
}
