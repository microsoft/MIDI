// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Arpeggiator clips (design section 4): one note a step from a set of notes, in an order, over
// some octaves. The notes are the keys held on the track's source, as they're played, or the
// notes another track's timeline plays at each step. The second is worked out from the sequence
// like any other clip, so exports have it. The first can only be played live. Transpose moves
// every note it plays, after the order and the octaves, whatever the notes come from.
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <vector>

#include "LiveChords.h"
#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr uint8_t MaximumArpeggiatorOctaves = 4;
    inline constexpr size_t MaximumHeldKeys = 32;

    // Chip speeds (Pete, December 2 2026): 1/256, 1/128 and 1/64, quick enough that a chord's notes
    // blur into one sound, the way 8-bit game music played chords on a single voice. An
    // arpeggiator may run more steps than other generators, so a chip speed fills a long clip.
    inline constexpr int64_t ArpeggiatorChipRates[]{ 15, 30, 60 };
    inline constexpr int64_t MaximumArpeggiatorSteps = 4096;

    bool IsArpeggiatorChipRate(_In_ int64_t stepTicks) noexcept;

    // How many steps one pass of an arpeggiator plays.
    int64_t ArpeggiatorStepCount(_In_ Clip const& clip) noexcept;

    struct HeldNote
    {
        uint8_t Number{ 60 };
        uint16_t Velocity{ 0xC000 };

        bool operator==(HeldNote const&) const = default;
    };

    // The keys held on a track's source, which the engine keeps as they're played.
    struct ArpeggiatorInput
    {
        // Down now, in the order they went down.
        std::vector<HeldNote> Held{};

        // The keys held last time, kept after they go up, for an arpeggiator that keeps playing.
        std::vector<HeldNote> Latched{};

        // Steps played since the first of these keys went down, so a new chord starts at the
        // start of its order.
        uint64_t StepsPlayed{ 0 };

        // Set by a render that had an arpeggiator playing these keys, even when none were held.
        bool Used{ false };

        void Press(_In_ uint8_t number, _In_ uint16_t velocity);
        void Release(_In_ uint8_t number);

        // Playback stopped: the next keys start a new chord, and nothing latched plays on.
        void Restart() noexcept;
    };

    // Starts with 1/16 steps over two octaves, like comp 4.
    GeneratorSettings MakeArpeggiatorGenerator();

    // The notes an arpeggiator steps through for a chord: in its order, over its octaves, none
    // above 127. Random gives them lowest first, and each step picks one. The chord comes in the
    // order its keys went down or its notes started, which As held keeps.
    std::vector<HeldNote> ArpeggiatorSequence(_In_ std::vector<HeldNote> const& chord, _In_ ArpeggiatorOrder order, _In_ uint8_t octaves);

    // The note a step plays from an order: the index-th, round and round, or one picked at
    // random from the seed, pass and index for Random. Nothing from an empty order.
    HeldNote PickArpeggiatorStep(_In_ std::vector<HeldNote> const& order, _In_ ArpeggiatorOrder arpOrder, _In_ uint32_t seed, _In_ uint64_t pass, _In_ uint64_t index);

    // What steps of an arpeggiator play from a chord, a note number a step, from the start of
    // its order as held keys are: after the order, the octaves and the transpose, as it plays
    // them. The panel's preview draws it. pass is the pass it shows: with Random and Changes each
    // pass, each pass picks its own notes, as playback does. orderStep is the step, from the
    // pass's start, where the chord's order starts (ArpeggiatorOrderStep); a chord that started
    // before the pass is part way through its order. At most MaximumPreviewSteps.
    inline constexpr size_t MaximumPreviewSteps = 256;
    std::vector<uint8_t> ArpeggiatorPreview(_In_ std::vector<HeldNote> const& chord, _In_ GeneratorSettings const& generator, _In_ uint32_t seed, _In_ size_t steps, _In_ uint64_t pass = 0, _In_ int64_t orderStep = 0);

    // The step, counted from passStart, where a chord that started at chordStart starts its
    // order, as playback counts it: the first step at or after the chord, negative before the pass.
    int64_t ArpeggiatorOrderStep(_In_ int64_t chordStart, _In_ int64_t passStart, _In_ int64_t stepTicks) noexcept;

    // The notes sounding on a track's timeline at a tick.
    struct SoundingChord
    {
        // In the order they started, one per note number.
        std::vector<HeldNote> Notes{};

        // Where the newest of them started: the chord begins there.
        int64_t StartTick{ 0 };
    };

    // An arpeggiator on that track is left out, so two can't follow each other round.
    SoundingChord NotesSoundingAt(_In_ Sequence const& sequence, _In_ Track const& track, _In_ int64_t tick);

    // Each note one pass of an arpeggiator plays that starts inside [fromTick, toTick), in step
    // order. keys are the keys held on the track's source; without them, an arpeggiator that
    // plays held keys plays nothing, which is what an export gets. songTick maps a tick to where
    // it is in the song, for the Chords source (RenderOptions::SongTick); left out, a tick is where
    // it is.     live moves the chords the Chords source reads for live
        // transpose, or replaces them with the chord played on the keyboard (LiveChords.h).
    void ForEachArpeggiatorNote(
        _In_ Sequence const& sequence,
        _In_ Clip const& clip,
        _In_ int64_t passStart,
        _In_ int64_t passEnd,
        _In_ uint64_t pass,
        _In_ int64_t fromTick,
        _In_ int64_t toTick,
        _Inout_opt_ ArpeggiatorInput* keys,
        _In_ std::function<void(Note const&)> const& add,
        _In_opt_ std::function<int64_t(int64_t)> const* songTick = nullptr,
        _In_ LiveHarmony const& live = {});

    bool IsArpeggiator(_In_ Clip const& clip) noexcept;

    // An arpeggiator or a Strum that plays the keys held on its track's source.
    bool PlaysHeldKeys(_In_ Clip const& clip) noexcept;

    // Whether a track has one on its timeline or in a launcher slot, so its source has to be
    // open whether the track is armed or not.
    bool TrackHasHeldKeysArpeggiator(_In_ Sequence const& sequence, _In_ Track const& track);

    // An ordinary notes clip holding what an arpeggiator that plays another track's notes or the
    // Key and chords row, a Strum (SequenceStrum.h) or Block chords (SequenceBlockChords.h), plays
    // in one placement, from the placement's start. Nothing for an arpeggiator that plays held keys.
    Clip MakeNotesFromArpeggiator(_In_ Sequence const& sequence, _In_ Clip const& arpeggiator, _In_ Placement const& placement);
}
