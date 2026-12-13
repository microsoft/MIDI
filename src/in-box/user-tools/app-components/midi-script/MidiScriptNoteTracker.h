// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The notes a copy of a script started and hasn't ended, so the host can end them when it throws
// that copy away (MIDI Script contract, section 15.12). One bit per output, group, channel and
// note, plus one bit for the protocol of the note on that started it.

#include <sal.h>

#include <array>
#include <cstdint>
#include <vector>

#include "MidiScriptMessage.h"

namespace midiscript
{
    class NoteTracker
    {
    public:
        // Makes room for outputCount outputs and forgets every note. Can throw std::bad_alloc,
        // so call it while the script loads, not on the message path.
        void Prepare(_In_ uint32_t outputCount);

        void Clear() noexcept;

        // A forward that went out. Forwards an error threw away never get here.
        void Observe(_In_ uint32_t output, _In_reads_(4) uint32_t const* words) noexcept;

        bool AnySounding() const noexcept { return m_sounding != 0; }

        // Calls send(output, words) with a note off for every note still sounding: by output,
        // then group, channel and note. Then forgets them all.
        template <typename Send>
        void EndAll(_In_ Send&& send) noexcept
        {
            for (uint32_t output = 0; output < m_outputs.size() && m_sounding != 0; output++)
            {
                auto& notes = m_outputs[output];

                for (uint32_t index = 0; index < BitsPerOutput && m_sounding != 0; index++)
                {
                    uint64_t const mask = 1ull << (index % 64);

                    if ((notes.Sounding[index / 64] & mask) == 0)
                    {
                        continue;
                    }

                    std::array<uint32_t, message::WordsPerMessage> words{};
                    message::MakeNoteOff(
                        words.data(),
                        (notes.Midi2[index / 64] & mask) != 0 ? Protocol::Midi2 : Protocol::Midi1,
                        static_cast<uint8_t>(index >> 11),
                        static_cast<uint8_t>((index >> 7) & 0x0F),
                        static_cast<uint8_t>(index & 0x7F));

                    notes.Sounding[index / 64] &= ~mask;
                    m_sounding--;

                    send(output, words);
                }
            }

            Clear();
        }

    private:
        static constexpr uint32_t BitsPerOutput{ 16 * 16 * 128 };

        struct OutputNotes
        {
            std::array<uint64_t, BitsPerOutput / 64> Sounding{};
            std::array<uint64_t, BitsPerOutput / 64> Midi2{};
        };

        std::vector<OutputNotes> m_outputs{};
        uint32_t m_sounding{ 0 };
    };
}
