// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveTranspose.h"

#include <algorithm>
#include <format>

namespace midisequencer
{
    namespace
    {
        // MIDI 2.0's note attribute that carries a pitch, 7 bits of semitone and 9 of fraction.
        constexpr uint32_t AttributePitch79 = 0x03;

        uint8_t PitchClass(_In_ int32_t value) noexcept
        {
            return static_cast<uint8_t>(((value % 12) + 12) % 12);
        }
    }

    _Use_decl_annotations_
    int32_t TransposeAmountForKey(uint8_t key, uint8_t noTransposeKey) noexcept
    {
        return static_cast<int32_t>(key & 0x7F) - static_cast<int32_t>(noTransposeKey & 0x7F);
    }

    _Use_decl_annotations_
    uint8_t TransposeNoteNumber(uint8_t number, int32_t amount) noexcept
    {
        auto moved = static_cast<int32_t>(number & 0x7F) + std::clamp(amount, -MaximumLiveTranspose, MaximumLiveTranspose);

        while (moved > 127)
        {
            moved -= 12;
        }

        while (moved < 0)
        {
            moved += 12;
        }

        return static_cast<uint8_t>(moved);
    }

    _Use_decl_annotations_
    bool MessageNamesNote(uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return false;
        }

        auto const type = words[0] >> 28;
        auto const status = (words[0] >> 20) & 0x0F;

        if (type == 0x2)
        {
            // Note off, note on, poly pressure.
            return status == 0x8 || status == 0x9 || status == 0xA;
        }

        if (type == 0x4 && wordCount >= 2)
        {
            // Registered and assignable per-note controllers, note off, note on, poly pressure,
            // per-note pitch bend, per-note management.
            return status == 0x0 || status == 0x1 || status == 0x8 || status == 0x9 || status == 0xA || status == 0x6 || status == 0xF;
        }

        return false;
    }

    _Use_decl_annotations_
    std::optional<uint8_t> MessageNoteNumber(uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (!MessageNamesNote(words, wordCount))
        {
            return std::nullopt;
        }

        return static_cast<uint8_t>((words[0] >> 8) & 0x7F);
    }

    _Use_decl_annotations_
    void SetMessageNoteNumber(uint32_t* words, uint8_t wordCount, uint8_t number) noexcept
    {
        if (!MessageNamesNote(words, wordCount))
        {
            return;
        }

        auto const before = static_cast<int32_t>((words[0] >> 8) & 0x7F);
        words[0] = (words[0] & ~0x00007F00u) | (static_cast<uint32_t>(number & 0x7F) << 8);

        auto const type = words[0] >> 28;
        auto const status = (words[0] >> 20) & 0x0F;

        if (type == 0x4 && (status == 0x8 || status == 0x9) && (words[0] & 0xFF) == AttributePitch79)
        {
            auto const pitch = static_cast<int32_t>((words[1] >> 9) & 0x7F);
            auto const moved = std::clamp(pitch + static_cast<int32_t>(number & 0x7F) - before, 0, 127);
            words[1] = (words[1] & ~0x0000FE00u) | (static_cast<uint32_t>(moved) << 9);
        }
    }

    _Use_decl_annotations_
    int64_t TransposeTakesEffectAt(std::vector<MeterChange> const& meter, int64_t tick, TransposeTakesEffect when) noexcept
    {
        tick = std::max<int64_t>(0, tick);

        if (when == TransposeTakesEffect::RightAway)
        {
            return tick;
        }

        auto const position = BarPositionAtTick(meter, tick);
        auto const nextBar = TickAtBar(meter, position.Bar + 1);

        if (when == TransposeTakesEffect::NextBar)
        {
            return position.Beat == 1 && position.TicksIntoBeat == 0 ? tick : nextBar;
        }

        if (position.TicksIntoBeat == 0)
        {
            return tick;
        }

        // A beat never runs past the bar line, even in a meter whose last beat is short.
        return std::min(tick - position.TicksIntoBeat + TicksPerBeat(MeterAtTick(meter, tick)), nextBar);
    }

    _Use_decl_annotations_
    KeyChange TransposedKey(KeyChange key, int32_t amount) noexcept
    {
        key.Root = PitchClass(static_cast<int32_t>(key.Root) + amount);
        return key;
    }

    _Use_decl_annotations_
    ChordEvent TransposedChord(ChordEvent chord, int32_t amount) noexcept
    {
        chord.Root = PitchClass(static_cast<int32_t>(chord.Root) + amount);

        if (chord.Bass.has_value())
        {
            chord.Bass = PitchClass(static_cast<int32_t>(*chord.Bass) + amount);
        }

        return chord;
    }

    _Use_decl_annotations_
    std::wstring TransposeAmountText(int32_t amount)
    {
        if (amount > 0)
        {
            return std::format(L"+{}", amount);
        }

        if (amount < 0)
        {
            return std::format(L"\u2212{}", -static_cast<int64_t>(amount));
        }

        return L"0";
    }

    _Use_decl_annotations_
    int32_t TransposeKeyboard::Press(uint8_t key, LiveTransposeSettings const& settings)
    {
        key &= 0x7F;
        std::erase(m_held, key);
        m_held.push_back(key);
        return TransposeAmountForKey(key, settings.NoTransposeKey);
    }

    _Use_decl_annotations_
    std::optional<int32_t> TransposeKeyboard::Release(uint8_t key, LiveTransposeSettings const& settings)
    {
        key &= 0x7F;
        auto const wasNewest = !m_held.empty() && m_held.back() == key;
        auto const removed = std::erase(m_held, key) > 0;

        if (!settings.WhileHeld || !removed)
        {
            return std::nullopt;
        }

        if (m_held.empty())
        {
            return 0;
        }

        // A key still held takes over only when the one that set the amount went up.
        if (wasNewest)
        {
            return TransposeAmountForKey(m_held.back(), settings.NoTransposeKey);
        }

        return std::nullopt;
    }
}
