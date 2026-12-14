// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "KeepPlayedNotes.h"

#include "Harmony.h"

namespace midisequencer
{
    namespace
    {
        constexpr uint16_t EveryPitchClass = 0x0FFF;

        uint16_t ScaleMask(KeyChange const& key)
        {
            uint16_t mask{ 0 };

            for (auto const pitchClass : midiapp::ScalePitchClasses(MusicKeyOf(key)))
            {
                mask = static_cast<uint16_t>(mask | (1u << (pitchClass % 12)));
            }

            return mask;
        }

        uint16_t ChordMask(ChordEvent const& chord)
        {
            uint16_t mask{ 0 };

            for (auto const pitchClass : ChordPitchClasses(chord))
            {
                mask = static_cast<uint16_t>(mask | (1u << (pitchClass % 12)));
            }

            // A slash chord's bass is one of its notes too.
            if (chord.Bass.has_value())
            {
                mask = static_cast<uint16_t>(mask | (1u << (*chord.Bass % 12)));
            }

            return mask;
        }

        uint32_t SetNote(uint32_t word0, uint8_t note) noexcept
        {
            return (word0 & ~0x00007F00u) | (static_cast<uint32_t>(note & 0x7F) << 8);
        }
    }

    _Use_decl_annotations_
    uint16_t KeepNotesMask(KeepNotesIn keep, KeepNotesHarmony const& harmony)
    {
        uint16_t mask{ 0 };

        if (keep == KeepNotesIn::Chord && harmony.Chord.has_value())
        {
            mask = ChordMask(*harmony.Chord);
        }
        else if (keep != KeepNotesIn::Off && harmony.Key.has_value())
        {
            mask = ScaleMask(*harmony.Key);
        }

        // Every note is already in it.
        return (mask & EveryPitchClass) == EveryPitchClass ? 0 : static_cast<uint16_t>(mask & EveryPitchClass);
    }

    _Use_decl_annotations_
    uint8_t KeepNoteIn(uint8_t note, uint16_t mask) noexcept
    {
        note &= 0x7F;
        mask &= EveryPitchClass;

        if (mask == 0 || (mask & (1u << (note % 12))) != 0)
        {
            return note;
        }

        for (int distance = 1; distance < 12; ++distance)
        {
            auto const up = static_cast<int>(note) + distance;
            auto const down = static_cast<int>(note) - distance;

            if (up <= 127 && (mask & (1u << (up % 12))) != 0)
            {
                return static_cast<uint8_t>(up);
            }

            if (down >= 0 && (mask & (1u << (down % 12))) != 0)
            {
                return static_cast<uint8_t>(down);
            }
        }

        return note;
    }

    _Use_decl_annotations_
    bool PlayedNoteKeeper::Keep(uint16_t mask, uint32_t* words, uint8_t wordCount)
    {
        if (words == nullptr || wordCount == 0)
        {
            return true;
        }

        auto const type = words[0] >> 28;
        auto const status = (words[0] >> 20) & 0x0F;

        if (type == 0x4 && wordCount < 2)
        {
            return true;
        }

        bool on{ false };
        bool off{ false };

        if (type == 0x2)
        {
            if (status != 0x8 && status != 0x9 && status != 0xA)
            {
                return true;
            }

            // In MIDI 1.0 a note on at velocity 0 lets the key go.
            on = status == 0x9 && (words[0] & 0x7F) != 0;
            off = status == 0x8 || (status == 0x9 && !on);
        }
        else if (type == 0x4)
        {
            if (status != 0x0 && status != 0x1 && status != 0x6 && status != 0x8 && status != 0x9 && status != 0xA && status != 0xF)
            {
                return true;
            }

            on = status == 0x9;
            off = status == 0x8;
        }
        else
        {
            return true;
        }

        // Group, channel and note.
        auto const key = (words[0] >> 8) & 0x0F0F7F;
        auto const played = static_cast<uint8_t>(key & 0x7F);
        auto const sharingKey = [key](uint8_t note) { return (key & 0x0F0F00) | note; };
        auto const moved = m_moved.find(key);

        if (on)
        {
            // A second note on for a key still down keeps the note the first one went to.
            if (moved != m_moved.end())
            {
                words[0] = SetNote(words[0], moved->second);
                return true;
            }

            auto const note = KeepNoteIn(played, mask);
            m_moved.emplace(key, note);
            ++m_sharing[sharingKey(note)];
            words[0] = SetNote(words[0], note);
            return true;
        }

        if (off)
        {
            // A key that went down before anything was kept here is let go as played, like its
            // note on.
            if (moved == m_moved.end())
            {
                return true;
            }

            auto const note = moved->second;
            m_moved.erase(moved);
            words[0] = SetNote(words[0], note);

            auto const sharing = m_sharing.find(sharingKey(note));

            if (sharing == m_sharing.end() || sharing->second <= 1)
            {
                if (sharing != m_sharing.end())
                {
                    m_sharing.erase(sharing);
                }

                return true;
            }

            // Another key still holds this note.
            --sharing->second;
            return false;
        }

        // Pressure and the per-note messages go to the key's note, or, for a key that isn't
        // down, where its note on would go now.
        words[0] = SetNote(words[0], moved != m_moved.end() ? moved->second : KeepNoteIn(played, mask));
        return true;
    }

    _Use_decl_annotations_
    bool KeepPlayedNote(PlayedNoteKeepers& keepers, std::wstring const& trackId, KeepNotesIn keep, bool transposes, PlayedHarmony const* harmony, uint32_t* words, uint8_t wordCount)
    {
        auto found = keepers.find(trackId);

        if (keep == KeepNotesIn::Off && found == keepers.end())
        {
            return true;
        }

        auto const mask = harmony != nullptr ? KeepNotesMask(keep, transposes ? harmony->Moved : harmony->Written) : uint16_t{ 0 };

        if (found == keepers.end())
        {
            found = keepers.emplace(trackId, PlayedNoteKeeper{}).first;
        }

        auto const send = found->second.Keep(mask, words, wordCount);

        if (keep == KeepNotesIn::Off && !found->second.HasHeldKeys())
        {
            keepers.erase(found);
        }

        return send;
    }
}
