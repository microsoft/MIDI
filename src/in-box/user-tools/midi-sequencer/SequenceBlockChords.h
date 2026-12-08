// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Block chords generator clips (Pete, November 27 2026: "a way to simply play the chords from the
// chord track"). It plays the chord the Key and chords row has at each moment, or the chord
// another track is playing, all its notes at once, on a rhythm: as each chord starts, every beat,
// every bar, every step, or a pattern of hits. It can play the whole chord or one part of it (the
// root, the top note, the bass, a note picked at random, each note in turn), voiced close, open or
// drop 2, and moved up or down by semitones. Like the Strum, it's worked out from the sequence, so
// jumping back replays what you heard, Make notes bakes it into notes, and an export has it.
//
// The pattern is a character a step:
//   X  a hit          x  a softer one          -  nothing new (any other character does the same)
//
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "LiveChords.h"
#include "SequenceModel.h"

namespace midisequencer
{
    inline constexpr size_t MaximumBlockPattern = 64;
    inline constexpr int8_t MinimumTranspose = -48;
    inline constexpr int8_t MaximumTranspose = 48;

    // A note moved by semitones. One pushed past 0 or 127 comes back by octaves, so it keeps its
    // name rather than dropping out.
    uint8_t TransposeInRange(_In_ int32_t note, _In_ int32_t semitones) noexcept;

    // How far up the octave bounce moves a hit: an octave on every other one, counted from 0, when
    // the generator has it on.
    int32_t OctaveBounceSemitones(_In_ GeneratorSettings const& generator, _In_ uint64_t hit) noexcept;

    // Starts on the Key and chords row, a chord as each one starts, as the row plays it.
    GeneratorSettings MakeBlockChordsGenerator();

    // Only X, x and - (a . becomes -), at most MaximumBlockPattern of them.
    std::wstring CleanBlockPattern(_In_ std::wstring_view pattern);

    // A chord as Block chords stacks it, low to high, before the transpose. classes are its pitch
    // classes, root first in the order they stack; bass is the pitch class that goes lowest;
    // written is how the row or the other track plays it, for As written.
    std::vector<uint8_t> VoiceBlockChord(
        _In_ BlockVoicing voicing,
        _In_ std::vector<uint8_t> const& classes,
        _In_ uint8_t bass,
        _In_ std::vector<uint8_t> const& written);

    // The notes one hit plays of a voiced chord (low to high, already transposed). root, third and
    // bass are pitch classes after the transpose; third is a value above 11 when the chord has
    // none. turn counts the hits since the chord started, for Each in turn; roll picks for Random.
    std::vector<uint8_t> PickBlockNotes(
        _In_ BlockPlay play,
        _In_ std::vector<uint8_t> const& voiced,
        _In_ uint8_t root,
        _In_ uint8_t third,
        _In_ uint8_t bass,
        _In_ uint64_t turn,
        _In_ uint64_t roll);

    // Each note one pass of a Block chords clip plays that starts inside [fromTick, toTick).
    // songTick maps a tick to where it is in the song, for the Key and chords row
    // (RenderOptions::SongTick); left out, a tick is where it is.     live moves the chords
        // it reads for live transpose, or replaces them with the chord played on the keyboard
        // (LiveChords.h).
    void ForEachBlockChordNote(
        _In_ Sequence const& sequence,
        _In_ Clip const& clip,
        _In_ int64_t passStart,
        _In_ int64_t passEnd,
        _In_ uint64_t pass,
        _In_ int64_t fromTick,
        _In_ int64_t toTick,
        _In_ std::function<void(Note const&)> const& add,
        _In_opt_ std::function<int64_t(int64_t)> const* songTick = nullptr,
        _In_ LiveHarmony const& live = {});

    bool IsBlockChords(_In_ Clip const& clip) noexcept;

    // Whether a chord generator (Block chords or a Strum) has a chord to play anywhere in one
    // pass at [passStart, passEnd): one on the Key and chords row, or notes on the track it
    // follows. Keys you hold come live, so they count as there.
    bool HasChordsToPlay(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ int64_t passStart, _In_ int64_t passEnd);
}
