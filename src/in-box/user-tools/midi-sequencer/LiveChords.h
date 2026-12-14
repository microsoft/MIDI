// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Chords from the keyboard (design section 69): with the transpose keyboard set to Chords, the
// keys held make a chord, and that chord replaces the Key and chords row's chord for everything
// that reads chords, on every track, while the sequence plays. This is the part with no XAML, so
// the tests compile it unchanged: naming the chord from the keys held, Stays and While held, and
// the chord and key the generators read.

#include <sal.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // A chord played on the keyboard. One key held is a root without a type: it takes the type of
    // the row's chord where it plays, or major when the row has none there.
    struct KeyboardChord
    {
        uint8_t Root{ 0 };                          // 0 is C
        std::optional<ChordType> Type{};
        std::optional<uint8_t> Bass{};              // a note other than the root, as in C/E

        bool operator==(KeyboardChord const&) const = default;
    };

    // The chord the keys held make, named with ChordTheory.h (NameChords), the same chord types
    // the Key and chords row uses: its root, its type, and the lowest key as the bass when it
    // isn't the root. One key, or keys that are all one note name, is that root on its own. Keys
    // that make no chord the row knows are the lowest key on its own. Nothing when no key is held.
    std::optional<KeyboardChord> ChordFromKeys(_In_ std::vector<uint8_t> const& keys);

    // A keyboard chord as it plays where the row has rowChord (null when it has none there).
    ChordEvent PlayedChord(_In_ KeyboardChord const& chord, _In_opt_ ChordEvent const* rowChord) noexcept;

    // Its name, "C/E", spelled in the row's key at a tick.
    std::wstring KeyboardChordName(_In_ Sequence const& sequence, _In_ KeyboardChord const& chord, _In_ int64_t songTick);

    // What a key going down or up did to the chord.
    struct ChordKeysChange
    {
        bool Changed{ false };

        // The chord now. Nothing goes back to the row's chords.
        std::optional<KeyboardChord> Chord{};
    };

    // The keys held on the keyboard in Chords. Each key that goes down makes a chord from every
    // key held. With Stays, the chord stays when keys go up, until the next one. With While held,
    // a key going up makes the chord from the keys still held, and the last one going up goes back
    // to the row. Not thread safe: the caller keeps one per keyboard under its own lock.
    class ChordKeyboard
    {
    public:
        ChordKeysChange Press(_In_ uint8_t key);
        ChordKeysChange Release(_In_ uint8_t key, _In_ bool whileHeld);

        void Clear() noexcept
        {
            m_held.clear();
            m_current.reset();
        }

    private:
        // At most 128.
        std::vector<uint8_t> m_held{};
        std::optional<KeyboardChord> m_current{};
    };

    // What the generators and Follow key clips read from the Key and chords row while playing:
    // live transpose's shift, and the chord played on the keyboard. Made from a shift alone, it's
    // the row moved by live transpose (design section 66); left out, it's the row as written.
    struct LiveHarmony
    {
        LiveHarmony() = default;
        LiveHarmony(_In_ int32_t shift) noexcept : Shift{ shift } {}

        // Semitones the row's chords and key are moved by.
        int32_t Shift{ 0 };

        // Shift counted in steps of the song's scale instead (design section 70): it's the
        // distance from the no-transpose key, and each chord is moved by degree. The key isn't
        // moved, because the music stays in it.
        bool ShiftInScaleSteps{ false };
        uint8_t NoTransposeKey{ 60 };

        // The chord from the keyboard, which replaces the row's chord everywhere, and the song
        // tick where it started. It isn't moved by Shift: it's what the player holds. With no
        // chord, ChordStart is where the keyboard went back to the row, and the row's chord
        // sounding there starts again there; the lowest tick when it never left the row.
        std::optional<KeyboardChord> Chord{};
        int64_t ChordStart{ std::numeric_limits<int64_t>::min() };

        // Where the next chord from the keyboard takes over, as a song tick. A chord read before
        // it ends there at the latest, so its notes don't ring on into the next one.
        int64_t ChordsEndBy{ std::numeric_limits<int64_t>::max() };
    };

    // Whether there's a chord to read anywhere: one from the keyboard, or chords on the row.
    bool HasChordsToRead(_In_ Sequence const& sequence, _In_ LiveHarmony const& live) noexcept;

    // The chord playing at a song tick: the keyboard's, or the row's moved by Shift, either one
    // ending by ChordsEndBy. Nothing when there's none there.
    std::optional<ChordEvent> PlayingChordAt(_In_ Sequence const& sequence, _In_ LiveHarmony const& live, _In_ int64_t songTick);

    // The song tick of the first chord that starts at or after a song tick, before ChordsEndBy.
    std::optional<int64_t> NextChordStart(_In_ Sequence const& sequence, _In_ LiveHarmony const& live, _In_ int64_t songTick);

    // The key at a song tick: the row's, moved by Shift when shifted asks for it, or, when the row
    // has no key, the root of the keyboard's chord (major, or natural minor for a chord with a
    // minor third). Nothing when there's neither.
    std::optional<KeyChange> PlayingKeyAt(_In_ Sequence const& sequence, _In_ LiveHarmony const& live, _In_ int64_t songTick, _In_ bool shifted);
}
