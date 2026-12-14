// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveChords.h"
#include "Harmony.h"
#include "LiveTranspose.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        // A chord from the keyboard with nothing after it yet: long enough to outlast any song,
        // short enough that adding a tick to it can't overflow.
        constexpr int64_t OpenLength = int64_t{ 1 } << 40;

        constexpr int64_t Never = std::numeric_limits<int64_t>::max();
        constexpr int64_t NeverLeft = std::numeric_limits<int64_t>::min();

        // Where the keyboard's chord started. Left out, from the top.
        int64_t KeyboardStart(LiveHarmony const& live) noexcept
        {
            return live.ChordStart == NeverLeft ? 0 : live.ChordStart;
        }

        // The chord from the keyboard at a song tick at or after its start, with where it starts
        // and ends. One key held changes type with the row, so it starts again at each of the
        // row's chords.
        ChordEvent KeyboardChordAt(Sequence const& sequence, LiveHarmony const& live, int64_t songTick)
        {
            auto const& chord = *live.Chord;
            auto const chordStart = KeyboardStart(live);
            auto const tick = std::max(songTick, chordStart);
            ChordEvent const* row = sequence.Harmony ? ChordAt(*sequence.Harmony, tick) : nullptr;

            auto played = PlayedChord(chord, row);
            auto start = chordStart;
            auto end = live.ChordsEndBy != Never ? live.ChordsEndBy : chordStart + OpenLength;

            if (!chord.Type.has_value() && sequence.Harmony)
            {
                if (row != nullptr)
                {
                    start = std::max(start, row->Tick);
                    end = std::min(end, row->Tick + row->Length);
                }
                else
                {
                    // Between the row's chords: major, from the end of one to the start of the next.
                    auto const& chords = sequence.Harmony->Chords;
                    auto const after = std::upper_bound(chords.begin(), chords.end(), tick, [](int64_t t, ChordEvent const& c) { return t < c.Tick; });

                    if (after != chords.end())
                    {
                        end = std::min(end, after->Tick);
                    }

                    if (after != chords.begin())
                    {
                        start = std::max(start, (after - 1)->Tick + (after - 1)->Length);
                    }
                }
            }

            played.Tick = start;
            played.Length = std::max<int64_t>(1, end - start);
            return played;
        }

        bool HasMinorThird(ChordType const type)
        {
            auto const intervals = midiapp::ChordIntervals(type);
            auto const has = [&intervals](uint8_t const interval) { return std::find(intervals.begin(), intervals.end(), interval) != intervals.end(); };
            return has(3) && !has(4);
        }
    }

    _Use_decl_annotations_
    std::optional<KeyboardChord> ChordFromKeys(std::vector<uint8_t> const& keys)
    {
        if (keys.empty())
        {
            return std::nullopt;
        }

        auto const lowest = static_cast<uint8_t>(*std::min_element(keys.begin(), keys.end()) % 12);

        std::vector<uint8_t> classes{};

        for (auto const key : keys)
        {
            classes.push_back(static_cast<uint8_t>(key % 12));
        }

        std::sort(classes.begin(), classes.end());
        classes.erase(std::unique(classes.begin(), classes.end()), classes.end());

        if (classes.size() < 2)
        {
            return KeyboardChord{ lowest, std::nullopt, std::nullopt };
        }

        if (auto const named = midiapp::NameChords(keys); !named.empty())
        {
            auto const& best = named.front();
            return KeyboardChord{ static_cast<uint8_t>(best.Root % 12), best.Type, best.Bass };
        }

        // Keys that make no chord exactly, such as a seventh played without its fifth: the
        // smallest chord on the lowest key that has every one of them.
        std::optional<ChordType> fits{};
        size_t fewest{ SIZE_MAX };

        for (size_t i = 0; i < midiapp::ChordTypeCount; ++i)
        {
            auto const type = static_cast<ChordType>(i);
            auto const chordClasses = midiapp::ChordPitchClasses(midiapp::ChordSymbol{ lowest, type, std::nullopt });

            auto const all = std::all_of(classes.begin(), classes.end(), [&chordClasses](uint8_t const pc)
            {
                return std::find(chordClasses.begin(), chordClasses.end(), pc) != chordClasses.end();
            });

            if (all && chordClasses.size() < fewest)
            {
                fits = type;
                fewest = chordClasses.size();
            }
        }

        return KeyboardChord{ lowest, fits, std::nullopt };
    }

    _Use_decl_annotations_
    ChordEvent PlayedChord(KeyboardChord const& chord, ChordEvent const* rowChord) noexcept
    {
        ChordEvent played{};
        played.Root = static_cast<uint8_t>(chord.Root % 12);
        played.Type = chord.Type.has_value() ? *chord.Type : rowChord != nullptr ? rowChord->Type : ChordType::Major;

        if (chord.Bass.has_value() && *chord.Bass % 12 != played.Root)
        {
            played.Bass = static_cast<uint8_t>(*chord.Bass % 12);
        }

        return played;
    }

    _Use_decl_annotations_
    std::wstring KeyboardChordName(Sequence const& sequence, KeyboardChord const& chord, int64_t songTick)
    {
        ChordEvent const* row = sequence.Harmony ? ChordAt(*sequence.Harmony, songTick) : nullptr;
        KeyChange const* key = sequence.Harmony ? KeyAt(*sequence.Harmony, songTick) : nullptr;
        return ChordName(PlayedChord(chord, row), key);
    }

    _Use_decl_annotations_
    ChordKeysChange ChordKeyboard::Press(uint8_t key)
    {
        key &= 0x7F;

        if (std::find(m_held.begin(), m_held.end(), key) == m_held.end() && m_held.size() < 128)
        {
            m_held.push_back(key);
        }

        // The same chord again, such as a key doubled an octave up, changes nothing.
        auto chord = ChordFromKeys(m_held);
        ChordKeysChange change{};
        change.Changed = chord != m_current;
        change.Chord = chord;
        m_current = std::move(chord);
        return change;
    }

    _Use_decl_annotations_
    ChordKeysChange ChordKeyboard::Release(uint8_t key, bool whileHeld)
    {
        key &= 0x7F;
        auto const found = std::find(m_held.begin(), m_held.end(), key);

        if (found == m_held.end())
        {
            return {};
        }

        m_held.erase(found);

        if (!whileHeld)
        {
            return {};
        }

        auto chord = ChordFromKeys(m_held);
        ChordKeysChange change{};
        change.Changed = chord != m_current;
        change.Chord = chord;
        m_current = std::move(chord);
        return change;
    }

    _Use_decl_annotations_
    bool HasChordsToRead(Sequence const& sequence, LiveHarmony const& live) noexcept
    {
        return live.Chord.has_value() || (sequence.Harmony && !sequence.Harmony->Chords.empty());
    }

    _Use_decl_annotations_
    std::optional<ChordEvent> PlayingChordAt(Sequence const& sequence, LiveHarmony const& live, int64_t songTick)
    {
        if (songTick >= live.ChordsEndBy)
        {
            return std::nullopt;
        }

        if (live.Chord.has_value() && songTick >= KeyboardStart(live))
        {
            return KeyboardChordAt(sequence, live, songTick);
        }

        if (!sequence.Harmony)
        {
            return std::nullopt;
        }

        auto const found = ChordAt(*sequence.Harmony, songTick);

        if (found == nullptr)
        {
            return std::nullopt;
        }

        auto chord = *found;

        if (live.Shift != 0 && live.ShiftInScaleSteps)
        {
            // Moved by degree in the scale where the chord starts, so it stays one chord.
            auto const scale = TransposeScaleAt(sequence, found->Tick);
            chord = ChordMovedByScaleSteps(chord, scale, TransposeStepsForAmount(scale, live.NoTransposeKey, live.Shift));
        }
        else if (live.Shift != 0)
        {
            chord = TransposedChord(chord, live.Shift);
        }

        // Back to the row from the keyboard: the chord sounding there starts again there.
        if (!live.Chord.has_value() && live.ChordStart != NeverLeft && songTick >= live.ChordStart && chord.Tick < live.ChordStart)
        {
            chord.Length -= live.ChordStart - chord.Tick;
            chord.Tick = live.ChordStart;
        }

        // The keyboard's chord, or the next one, takes over where it starts.
        auto const limit = live.Chord.has_value() ? KeyboardStart(live) : live.ChordsEndBy;

        if (limit != Never && chord.Tick + chord.Length > limit)
        {
            chord.Length = std::max<int64_t>(1, limit - chord.Tick);
        }

        return chord;
    }

    _Use_decl_annotations_
    std::optional<int64_t> NextChordStart(Sequence const& sequence, LiveHarmony const& live, int64_t songTick)
    {
        if (songTick >= live.ChordsEndBy)
        {
            return std::nullopt;
        }

        auto const endBy = live.ChordsEndBy != Never ? std::optional<int64_t>{ live.ChordsEndBy } : std::nullopt;

        if (live.Chord.has_value() && songTick >= KeyboardStart(live))
        {
            auto const playing = KeyboardChordAt(sequence, live, songTick);

            if (playing.Tick >= songTick)
            {
                return playing.Tick;
            }

            // One key held starts again where the row's chord changes.
            auto const end = playing.Tick + playing.Length;
            auto const last = live.ChordsEndBy != Never ? live.ChordsEndBy : KeyboardStart(live) + OpenLength;
            return end < last ? std::optional<int64_t>{ end } : endBy;
        }

        auto const limit = live.Chord.has_value() ? KeyboardStart(live) : live.ChordsEndBy;
        std::optional<int64_t> next{};

        if (sequence.Harmony)
        {
            auto const& chords = sequence.Harmony->Chords;
            auto const found = std::lower_bound(chords.begin(), chords.end(), songTick, [](ChordEvent const& c, int64_t at) { return c.Tick < at; });

            if (found != chords.end() && found->Tick < limit)
            {
                next = found->Tick;
            }

            // Back to the row from the keyboard: the chord sounding there starts again there.
            if (!live.Chord.has_value() && live.ChordStart != NeverLeft && live.ChordStart >= songTick && live.ChordStart < limit &&
                (!next.has_value() || live.ChordStart < *next) && ChordAt(*sequence.Harmony, live.ChordStart) != nullptr)
            {
                next = live.ChordStart;
            }
        }

        if (next.has_value())
        {
            return next;
        }

        return live.Chord.has_value() ? std::optional<int64_t>{ KeyboardStart(live) } : endBy;
    }

    _Use_decl_annotations_
    std::optional<KeyChange> PlayingKeyAt(Sequence const& sequence, LiveHarmony const& live, int64_t songTick, bool shifted)
    {
        if (sequence.Harmony && !sequence.Harmony->Keys.empty())
        {
            if (auto const key = KeyAt(*sequence.Harmony, songTick); key != nullptr)
            {
                return shifted && live.Shift != 0 && !live.ShiftInScaleSteps ? TransposedKey(*key, live.Shift) : *key;
            }
        }

        // The row has no key: the keyboard's chord gives one, for everything played while it's
        // held, so a generator's pass follows it at once.
        if (live.Chord.has_value())
        {
            auto const chord = KeyboardChordAt(sequence, live, songTick);
            return KeyChange{ KeyboardStart(live), chord.Root, HasMinorThird(chord.Type) ? ScaleKind::NaturalMinor : ScaleKind::Major };
        }

        return std::nullopt;
    }
}
