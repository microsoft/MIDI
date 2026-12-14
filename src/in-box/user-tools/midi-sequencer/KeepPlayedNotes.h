// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Keep played notes in the key (design section 78, idea 11 of section 66.3). A track's "Keep
// played notes in" moves each note played live on its source to the nearest note of the song's
// key, or of the chord playing, before it's echoed, recorded, kept for Capture or given to the
// track's arpeggiator. The note off, poly pressure and per-note messages for that key follow the
// note it was moved to, whatever the key or chord has done since.
//
// Free of pch.h and XAML, so the unit tests use it unchanged.

#include <sal.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "SequenceModel.h"

namespace midisequencer
{
    // What a note played live is kept in: the key and the chord where it's played.
    struct KeepNotesHarmony
    {
        std::optional<KeyChange> Key{};
        std::optional<ChordEvent> Chord{};
    };

    // Both at once, where a note is played: as the row has them, for a track with T off, and
    // moved by live transpose, for a track with T on, so a note is kept in the key it's heard in.
    struct PlayedHarmony
    {
        KeepNotesHarmony Written{};
        KeepNotesHarmony Moved{};
    };

    // The pitch classes a note is kept in, one bit each, C in bit 0. The key's scale, or the
    // chord's notes and its bass. With The chord and no chord playing, it's the key's scale. 0,
    // which keeps every note as played, when it's Off or there's nothing to keep it in.
    uint16_t KeepNotesMask(_In_ KeepNotesIn keep, _In_ KeepNotesHarmony const& harmony);

    // The nearest note to a note whose pitch class is in a mask, between 0 and 127. A tie goes
    // up. The note as it is when the mask is 0 or holds it already.
    uint8_t KeepNoteIn(_In_ uint8_t note, _In_ uint16_t mask) noexcept;

    // Moves the notes of one source for one track, and remembers each key's note, so the note
    // off and the per-note messages for a key go to the note its note on went to. Two keys moved
    // to one note share it: the note sounds until both are let go, so its note off goes with the
    // last. Not thread safe: the caller keeps one per track and path under its own lock.
    class PlayedNoteKeeper
    {
    public:
        // Moves a message in place. MIDI 1.0 (type 2) and MIDI 2.0 (type 4) note on, note off,
        // poly pressure, and the MIDI 2.0 per-note controllers, per-note pitch bend and per-note
        // management are moved; everything else is left alone. Returns false when the message
        // shouldn't be sent: the note off of a key whose note another key still holds.
        bool Keep(_In_ uint16_t mask, _Inout_updates_(wordCount) uint32_t* words, _In_ uint8_t wordCount);

        // Whether any key is held, so a source with keeping Off still matches the note offs.
        bool HasHeldKeys() const noexcept { return !m_moved.empty(); }

        void Clear() noexcept
        {
            m_moved.clear();
            m_sharing.clear();
        }

    private:
        // By group, channel and key, the note it was moved to. By group, channel and note, how
        // many keys hold it. Each at most 16 x 16 x 128.
        std::map<uint32_t, uint8_t> m_moved{};
        std::map<uint32_t, uint16_t> m_sharing{};
    };

    // One keeper for each track on one path (echo and recording, or the arpeggiator), by track id.
    using PlayedNoteKeepers = std::map<std::wstring, PlayedNoteKeeper>;

    // Moves a message played on a track's source, with the track's keeper, in the key or chord
    // as written, or as moved by live transpose when the track has T on. Without harmony, nothing
    // new is moved, but keys already moved still let go of the note they went to. Returns false
    // when the message shouldn't be sent (PlayedNoteKeeper::Keep). A keeper left with no keys
    // down on a track that keeps nothing is forgotten.
    bool KeepPlayedNote(
        _Inout_ PlayedNoteKeepers& keepers,
        _In_ std::wstring const& trackId,
        _In_ KeepNotesIn keep,
        _In_ bool transposes,
        _In_opt_ PlayedHarmony const* harmony,
        _Inout_updates_(wordCount) uint32_t* words,
        _In_ uint8_t wordCount);
}
