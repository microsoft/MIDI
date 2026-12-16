// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LivePreview.h"
#include "HarmonyFollow.h"
#include "LiveTranspose.h"
#include "TransposeSteps.h"

#include <algorithm>

namespace midisequencer
{
    _Use_decl_annotations_
    uint8_t LiveTransposedNumber(Sequence const* sequence, uint8_t number, int64_t songTick, int32_t amount, bool scaleSteps, uint8_t noTransposeKey) noexcept
    {
        if (!scaleSteps || amount == 0 || sequence == nullptr)
        {
            return TransposeNoteNumber(number, amount);
        }

        auto const scale = TransposeScaleAt(*sequence, songTick);
        return MoveNoteByScaleSteps(number, scale, TransposeStepsForAmount(scale, noTransposeKey, amount));
    }

    _Use_decl_annotations_
    ClipLiveRules LiveRulesFor(Sequence const& sequence, Clip const& clip, int64_t passSongTick, LiveHarmony const& live) noexcept
    {
        auto const generated = clip.Kind == ClipKind::Generator && clip.Generator.has_value();

        ClipLiveRules rules{};
        rules.Follows = ClipFollowsKey(clip) || (generated && clip.Generator->ChordTones);

        // Everything reads the chord from the keyboard. Only some read the shift.
        auto unshifted = live;
        unshifted.Shift = 0;

        // By scale steps, the key stays where it is, so a generator that reads only the key makes
        // its notes in it and they're moved by steps after.
        auto const readsKey = generated && GeneratorReadsSongKey(sequence, clip, passSongTick, unshifted);
        auto const keyShifted = readsKey && !live.ShiftInScaleSteps;
        rules.Key = unshifted;
        rules.Key.Shift = keyShifted ? live.Shift : 0;

        // The arpeggiator, the Strum and Block chords: keys held are played as they're played, and
        // chords from the row are read moved. Only another track's notes are moved after.
        auto const chordPlayer = generated && (clip.Generator->Type == GeneratorType::Arpeggiator || clip.Generator->Type == GeneratorType::Strum ||
            clip.Generator->Type == GeneratorType::BlockChords);

        rules.Chords = unshifted;
        rules.Chords.Shift = generated && clip.Generator->ArpSource != ArpeggiatorSource::Track ? live.Shift : 0;
        rules.SkipsMove = chordPlayer ? clip.Generator->ArpSource != ArpeggiatorSource::Track : keyShifted;
        rules.ReadsChords = chordPlayer && clip.Generator->ArpSource == ArpeggiatorSource::Chords;
        return rules;
    }

    _Use_decl_annotations_
    bool LivePlayContext::operator==(LivePlayContext const& other) const noexcept
    {
        return Harmony.Shift == other.Harmony.Shift && Harmony.ShiftInScaleSteps == other.Harmony.ShiftInScaleSteps &&
            Harmony.NoTransposeKey == other.Harmony.NoTransposeKey && Harmony.Chord == other.Harmony.Chord &&
            Harmony.ChordStart == other.Harmony.ChordStart && Harmony.ChordsEndBy == other.Harmony.ChordsEndBy &&
            Transposes == other.Transposes && Fill == other.Fill && PassStart == other.PassStart;
    }

    _Use_decl_annotations_
    uint8_t LiveHeardNumber(Sequence const& sequence, ClipLiveRules const& rules, LivePlayContext const& live, uint8_t number, int64_t songTick) noexcept
    {
        if (!live.Transposes || rules.SkipsMove)
        {
            return number;
        }

        return LiveTransposedNumber(&sequence, number, songTick, live.Harmony.Shift, live.Harmony.ShiftInScaleSteps, live.Harmony.NoTransposeKey);
    }

    _Use_decl_annotations_
    std::optional<HeardPass> HeardPassOf(HeardStretch const& stretch, Clip const& clip, Placement const* placement, int64_t placementLength, int64_t position) noexcept
    {
        if (clip.Length <= 0)
        {
            return std::nullopt;
        }

        HeardPass heard{};
        heard.Context.Harmony = stretch.Harmony;
        heard.Context.Transposes = stretch.Transposes;
        heard.Context.Fill = stretch.Fill;

        if (stretch.Play == HeardPlay::Timeline)
        {
            if (placement == nullptr || placement->Tick < 0 || position < placement->Tick || position - placement->Tick >= placementLength ||
                (!clip.Loop && position - placement->Tick >= clip.Length))
            {
                return std::nullopt;
            }

            heard.Pass = ShownPlacementPass(clip, placement->Tick, placementLength, position);
            return heard;
        }

        if (stretch.Play != HeardPlay::LaunchedClip || stretch.Clip != HeardClipHash(clip.Id))
        {
            return std::nullopt;
        }

        // The playhead and the heard record read the clock a moment apart, so the playhead is kept
        // inside the stretch. Inside it, song ticks and playback's own ticks differ by one amount.
        auto const offset = stretch.StartUnwrapped - stretch.StartTick;
        auto const tick = std::clamp(position, stretch.StartTick, std::max(stretch.StartTick, stretch.EndTick - 1));
        auto const into = tick + offset - stretch.ClipStartUnwrapped;

        if (into < 0)
        {
            return std::nullopt;
        }

        heard.Pass = clip.Loop ? static_cast<uint64_t>(into / clip.Length) : 0;
        heard.Launched = true;
        heard.Context.PassStart = stretch.ClipStartUnwrapped + static_cast<int64_t>(heard.Pass) * clip.Length - offset;
        return heard;
    }
}
