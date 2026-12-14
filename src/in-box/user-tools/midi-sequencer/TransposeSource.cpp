// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "TransposeSource.h"

#include <algorithm>

namespace midisequencer
{
    namespace
    {
        // More keys than any keyboard holds at once. One past it still sets the transpose; only
        // its note off goes on as usual, which is harmless.
        constexpr size_t MaximumTaken = 256;

        uint16_t TakenKey(uint8_t const group, uint8_t const channel, uint8_t const key) noexcept
        {
            return static_cast<uint16_t>(((group & 0x0F) << 11) | ((channel & 0x0F) << 7) | (key & 0x7F));
        }
    }

    _Use_decl_annotations_
    bool IsTransposeKey(TransposeSourceSettings const& settings, uint8_t key) noexcept
    {
        if (!settings.OnlyKeysInRange)
        {
            return true;
        }

        auto const low = std::min(settings.LowestKey, settings.HighestKey);
        auto const high = std::max(settings.LowestKey, settings.HighestKey);
        return key >= low && key <= high;
    }

    _Use_decl_annotations_
    bool IsTransposeGroupAndChannel(TransposeSourceSettings const& settings, uint8_t group, uint8_t channel) noexcept
    {
        return (settings.Group < 0 || settings.Group == static_cast<int8_t>(group & 0x0F)) &&
            (settings.Channel < 0 || settings.Channel == static_cast<int8_t>(channel & 0x0F));
    }

    _Use_decl_annotations_
    bool TransposeSourceShares(TransposeSourceSettings const& settings, int8_t group, uint16_t channels) noexcept
    {
        if (!settings.IsOn())
        {
            return false;
        }

        auto const groups = settings.Group < 0 || group < 0 || settings.Group == group;
        auto const channel = settings.Channel < 0 ? channels != 0 : (channels & (1u << (settings.Channel & 0x0F))) != 0;
        return groups && channel;
    }

    _Use_decl_annotations_
    TransposeHeard TransposeInput::Hear(TransposeSourceSettings const& settings, uint32_t const* words, uint8_t wordCount)
    {
        TransposeHeard heard{};

        if (words == nullptr || wordCount == 0)
        {
            return heard;
        }

        auto const first = words[0];
        auto const type = first >> 28;

        // Only channel voice messages name a key.
        if (type != 0x2 && !(type == 0x4 && wordCount >= 2))
        {
            return heard;
        }

        auto const status = static_cast<uint8_t>((first >> 20) & 0x0F);
        auto const group = static_cast<uint8_t>((first >> 24) & 0x0F);
        auto const channel = static_cast<uint8_t>((first >> 16) & 0x0F);
        auto const key = static_cast<uint8_t>((first >> 8) & 0x7F);
        auto const id = TakenKey(group, channel, key);
        auto const taken = std::find(m_taken.begin(), m_taken.end(), id);
        auto const wasTaken = taken != m_taken.end();

        auto down{ false };
        auto up{ false };

        switch (status)
        {
        case 0x9:
            if (type == 0x2 && (first & 0x7F) == 0)
            {
                // A MIDI 1.0 note on with no velocity is a note off.
                up = true;
            }
            else if (type == 0x4 && (words[1] >> 16) == 0)
            {
                // A MIDI 2.0 note on with no velocity sets nothing. It goes where its key goes.
                heard.Consumed = wasTaken;
                return heard;
            }
            else
            {
                down = true;
            }
            break;

        case 0x8:
            up = true;
            break;

        case 0xA:
            // Poly pressure.
            heard.Consumed = wasTaken;
            return heard;

        case 0x0:
        case 0x1:
        case 0x6:
        case 0xF:
            // MIDI 2.0 per-note controllers, per-note pitch bend and per-note management.
            heard.Consumed = type == 0x4 && wasTaken;
            return heard;

        default:
            return heard;
        }

        if (down)
        {
            if (!IsTransposeGroupAndChannel(settings, group, channel) || !IsTransposeKey(settings, key))
            {
                // Pressed again without letting go, after the settings changed: still that key's.
                heard.Consumed = wasTaken;
                return heard;
            }

            if (wasTaken)
            {
                m_taken.erase(taken);
            }

            if (m_taken.size() < MaximumTaken)
            {
                m_taken.push_back(id);
            }

            heard.Consumed = true;
            heard.KeyDown = key;

            if (settings.KeysDo == TransposeKeysDo::Chords)
            {
                auto const change = m_chords.Press(key);
                heard.ChordChanged = change.Changed;
                heard.Chord = change.Chord;
            }
            else
            {
                heard.Amount = m_keyboard.Press(key, settings.Playing);
            }

            return heard;
        }

        if (up && wasTaken)
        {
            m_taken.erase(taken);
            heard.Consumed = true;

            // The same key held on another channel keeps it down.
            auto const stillDown = std::any_of(m_taken.begin(), m_taken.end(), [key](uint16_t const other) { return (other & 0x7F) == key; });

            if (!stillDown)
            {
                // Both let go of it, so a key pressed before What the keys do changed isn't held
                // down for ever by the other.
                auto const amount = m_keyboard.Release(key, settings.Playing);
                auto const change = m_chords.Release(key, settings.Playing.WhileHeld);

                if (settings.KeysDo == TransposeKeysDo::Chords)
                {
                    heard.ChordChanged = change.Changed;
                    heard.Chord = change.Chord;
                }
                else
                {
                    heard.Amount = amount;
                }
            }
        }

        return heard;
    }

    void TransposeInput::Clear() noexcept
    {
        m_taken.clear();
        m_keyboard.Clear();
        m_chords.Clear();
    }
}
