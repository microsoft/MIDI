// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Following the Key and chords row (proposal revision 2, section 3): generators that play in the
// song's key, Chord tones, clips that follow the key, and the arpeggiator's Chords source. No XAML
// here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <vector>

#include "LiveChords.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // What a pass is heard with while playing (LivePreview.h).
    struct LivePlayContext;

    // A note moved by scale steps from one key to another: its place in the first key's scale
    // keeps its place in the second's, so E in C major is F♯ in D major and E♭ in C minor. A
    // note between two scale notes keeps its distance from the one below. The root moves by the
    // smaller way round (C to B goes down a semitone, not up 11). Scales with fewer notes map
    // each step to the nearest one below. Stays inside 0 to 127.
    uint8_t MoveByScaleSteps(_In_ uint8_t note, _In_ KeyChange const& from, _In_ KeyChange const& to) noexcept;

    // The note of a chord nearest a note, the lower one when two are as near.
    uint8_t NearestChordTone(_In_ uint8_t note, _In_ ChordEvent const& chord);

    // Whether a tick starts a beat of the meter there.
    bool StartsBeat(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick) noexcept;

    // The song's key at a tick, when the sequence has a Key and chords row with a key.
    std::optional<KeyChange> SongKeyAt(_In_ Sequence const& sequence, _In_ int64_t tick) noexcept;

    // The generator as it plays at a tick: in the song's key, when it follows it and the song has
    // one there. Nothing when it plays as written, so the caller can skip the copy. live moves the
    // song's key first, for live transpose, or gives it a key from the keyboard's chord when the
    // row has none (LiveChords.h).
    std::optional<GeneratorSettings> GeneratorInSongKey(_In_ Sequence const& sequence, _In_ GeneratorSettings const& generator, _In_ int64_t tick, _In_ LiveHarmony const& live = {});

    // Whether a clip's notes move with the song's key: notes clips and melodic patterns with
    // Follow key on. Drum patterns never follow.
    bool ClipFollowsKey(_In_ Clip const& clip) noexcept;

    // The key the notes of a clip that follows the key move into at a tick. Nothing when they
    // play as written.
    std::optional<std::pair<KeyChange, KeyChange>> FollowKeyMove(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ int64_t tick, _In_ LiveHarmony const& live = {}) noexcept;

    // Whether a generator type plays notes from a key, so Song key and Chord tones apply to it.
    // Euclidean rhythms, Life drums and the arpeggiator don't.
    bool GeneratorUsesKey(_In_ GeneratorType type) noexcept;

    // Whether a clip follows the song's key: Follow key, or a generator with Song key. The
    // timeline marks these.
    bool FollowsSongKey(_In_ Clip const& clip) noexcept;

    // Everything that plays a clip uses these two, so playback, an arpeggiator following a track
    // and a generator listening to one all hear the same notes.
    //
    // The clip to make a generator's pass from: a copy in the song's key at songTick, when it
    // follows the song's key and that's different from its own. Nothing to play the clip as it is.
    std::optional<Clip> ClipInSongKey(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ int64_t songTick, _In_ LiveHarmony const& live = {});

    // A note as it plays at songTick: moved into the song's key, for a clip that follows it, and
    // onto the chord there, for a generator with Chord tones when the note starts a beat.
    // live moves that chord first, for live transpose, or replaces it with the keyboard's chord.
    // Follow key always uses the key as written, or the keyboard's when the row has none: live
    // transpose moves those notes afterward.
    Note AsPlayed(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ Note note, _In_ int64_t songTick, _In_ LiveHarmony const& live = {}) noexcept;

    // Whether a generator clip reads the song's key at songTick (Song key on, a type that plays
    // from a key, and a key on the row there), so live transpose moves the key it reads rather
    // than the notes it makes.
    bool GeneratorReadsSongKey(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ int64_t songTick, _In_ LiveHarmony const& live = {}) noexcept;

    // The note numbers a clip's notes play at on one pass of a placement on the timeline, in the
    // clip's note order: each from AsPlayed at its place in the song, passStart plus its tick, as
    // playback does (SequenceRender.cpp). The clip editor outlines the ones that differ from the
    // written note. Empty when the clip doesn't follow the key. While playing, live says what the
    // pass is heard with (LivePreview.h): its numbers are moved for live transpose, and a launched
    // clip's pass starts at its PassStart instead.
    std::vector<uint8_t> PlayedNumbers(_In_ Sequence const& sequence, _In_ Clip const& clip, _In_ int64_t passStart,
        _In_opt_ LivePlayContext const* live = nullptr);

    // The pass of a placement the clip editor shows as played: the one the playhead is in when
    // it's inside the placement, otherwise the first.
    uint64_t ShownPlacementPass(_In_ Clip const& clip, _In_ int64_t placementTick, _In_ int64_t placementLength, _In_ int64_t position) noexcept;

    struct DrawingPass
    {
        int64_t Start{};
        int64_t Length{};
    };

    // Nothing past the placement or past the first pass of a clip that doesn't loop.
    std::optional<DrawingPass> PlacementDrawingPass(_In_ Clip const& clip, _In_ Placement const& placement, _In_ uint64_t pass) noexcept;

    // Notes relative to the start of the displayed pass. A frozen variation still reads the key
    // and chords at the placement's actual pass. Without a placement, preview the generator's
    // own settings rather than guessing where in the song it will be launched. While playing,
    // live says what the pass is heard with (LivePreview.h): the shift, the chord from the
    // keyboard, and, for a launched clip, where in the song its pass starts.
    std::vector<Note> GeneratorDrawingNotes(_In_ Sequence const& song, _In_ Clip const& clip, _In_ std::optional<Placement> const& placement,
        _In_ uint64_t pass, _In_ uint64_t variation, _In_opt_ LivePlayContext const* live = nullptr);

    // A new clip in a sequence with a key (Pete's decision 2 of November 1 2026): a generator that
    // plays from a key uses Song key, and a melodic pattern follows the key, written in the song's
    // key at the tick. Anything else, or a sequence with no key there, is left as made.
    void StartInSongKey(_Inout_ Clip& clip, _In_ Sequence const& sequence, _In_ int64_t tick);

    // ---- chords to notes (proposal section 6) ----

    // The chords as a notes clip that doesn't loop, from the first chord's start: each chord held
    // for its length, its notes in close position around middle C with the bass an octave below
    // (ChordNotes), at the velocity given, on channel 1. Its name is left empty. Empty chords give
    // an empty clip a bar long.
    Clip ChordsAsNotes(_In_ std::vector<ChordEvent> const& chords, _In_ uint16_t velocity);

    // ---- Find key (proposal section 4) ----

    struct KeyCandidate
    {
        KeyChange Key{};            // major or natural minor
        double Score{ 0.0 };        // how well the notes fit it, -1 to 1
    };

    // The most likely keys for some notes, best first, by matching how long each note name sounds
    // against the typical shape of each major and minor key (Krumhansl and Schmuckler's key
    // profiles). At most count of them. Nothing when there are no notes, or every note name
    // sounds equally long, so there's no telling.
    std::vector<KeyCandidate> FindKeys(_In_ std::vector<Note> const& notes, _In_ size_t count);
}
