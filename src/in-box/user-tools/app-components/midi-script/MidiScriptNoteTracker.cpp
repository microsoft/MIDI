// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptNoteTracker.h"

#include <algorithm>
#include <bit>

namespace midiscript
{
    _Use_decl_annotations_
    void NoteTracker::Prepare(uint32_t outputCount)
    {
        m_outputs.assign(outputCount, OutputNotes{});
        m_sounding = 0;
    }

    void NoteTracker::Clear() noexcept
    {
        for (auto& notes : m_outputs)
        {
            notes.Sounding.fill(0);
            notes.Midi2.fill(0);
        }

        m_sounding = 0;
    }

    _Use_decl_annotations_
    void NoteTracker::Observe(uint32_t output, uint32_t const* words) noexcept
    {
        if (output >= m_outputs.size())
        {
            return;
        }

        auto const event = message::NoteEventOf(words);

        if (event.What == message::NoteEvent::Type::None)
        {
            return;
        }

        auto& notes = m_outputs[output];
        uint32_t const channelBase = (static_cast<uint32_t>(event.Group) << 11) | (static_cast<uint32_t>(event.Channel) << 7);

        if (event.What == message::NoteEvent::Type::AllNotesOff)
        {
            // 128 notes are two 64-bit words.
            for (uint32_t word = channelBase / 64; word < (channelBase + 128) / 64; word++)
            {
                m_sounding -= static_cast<uint32_t>(std::popcount(notes.Sounding[word]));
                notes.Sounding[word] = 0;
                notes.Midi2[word] = 0;
            }

            return;
        }

        uint32_t const index = channelBase | event.Note;
        uint64_t const mask = 1ull << (index % 64);
        auto& sounding = notes.Sounding[index / 64];

        if (event.What == message::NoteEvent::Type::NoteOn)
        {
            if ((sounding & mask) == 0)
            {
                sounding |= mask;
                m_sounding++;
            }

            // A note started twice is one entry. It ends in the protocol of the latest note on.
            if (event.MessageProtocol == Protocol::Midi2)
            {
                notes.Midi2[index / 64] |= mask;
            }
            else
            {
                notes.Midi2[index / 64] &= ~mask;
            }

            return;
        }

        if ((sounding & mask) != 0)
        {
            sounding &= ~mask;
            notes.Midi2[index / 64] &= ~mask;
            m_sounding--;
        }
    }
}
