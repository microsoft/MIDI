// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Live transpose (design section 66): while the sequence plays, a key pressed on the transpose
// keyboard moves every track with T on up or down by its distance from the no-transpose key. The
// playback engine moves the notes; this is the arithmetic, with no XAML, so the tests use it
// unchanged.

#include <sal.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "SequenceModel.h"
#include "TransposeSteps.h"

namespace midisequencer
{
    // Far enough to reach any note from any other.
    inline constexpr int32_t MaximumLiveTranspose = 127;

    // When a key pressed on the transpose keyboard moves the music.
    enum class TransposeTakesEffect : uint8_t
    {
        RightAway = 0,      // from the next note that starts
        NextBeat = 1,
        NextBar = 2,
    };

    // How the transpose keyboard is played. The PC's settings keep these with the transpose
    // source (TransposeSource.h); the engine uses TakesEffect.
    struct LiveTransposeSettings
    {
        TransposeTakesEffect TakesEffect{ TransposeTakesEffect::RightAway };

        // Off: the amount stays after the key goes up (Stays). On: back to no transpose once every
        // key is up (While held).
        bool WhileHeld{ false };

        // The key that means no transpose. Middle C.
        uint8_t NoTransposeKey{ 60 };

        // Semitones, or steps of the song's scale (design section 70).
        TransposeMode Mode{ TransposeMode::Semitones };

        bool operator==(LiveTransposeSettings const&) const = default;
    };

    // How far a pressed key moves the music: its distance from the no-transpose key, in
    // semitones.
    int32_t TransposeAmountForKey(_In_ uint8_t key, _In_ uint8_t noTransposeKey) noexcept;

    // A note number moved by an amount. One that would land below 0 or above 127 is moved back by
    // octaves until it fits, rather than dropped.
    uint8_t TransposeNoteNumber(_In_ uint8_t number, _In_ int32_t amount) noexcept;

    // Whether a message names a note number, so live transpose has to move it with its note:
    // MIDI 1.0 and MIDI 2.0 note on, note off and poly pressure, and MIDI 2.0 per-note
    // controllers, per-note pitch bend and per-note management. Channel messages and everything
    // else don't.
    bool MessageNamesNote(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    // The note number a message names, or nothing when it names none (MessageNamesNote).
    std::optional<uint8_t> MessageNoteNumber(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    // Puts a note number into a message that names one. A MIDI 2.0 note on or off whose
    // attribute is a pitch (7.9) has the whole-semitone part of its pitch moved by the same
    // distance. Does nothing to a message that names no note.
    void SetMessageNoteNumber(_Inout_updates_(wordCount) uint32_t* words, _In_ uint8_t wordCount, _In_ uint8_t number) noexcept;

    // Where a key pressed at a tick takes effect: there, at the next beat or at the next bar
    // line, from the meter. A key pressed exactly on a beat or a bar line takes effect there.
    int64_t TransposeTakesEffectAt(_In_ std::vector<MeterChange> const& meter, _In_ int64_t tick, _In_ TransposeTakesEffect when) noexcept;

    // A key and a chord moved by an amount, for the generators that read the Key and chords row.
    // Roots and basses stay inside 0 to 11.
    KeyChange TransposedKey(_In_ KeyChange key, _In_ int32_t amount) noexcept;
    ChordEvent TransposedChord(_In_ ChordEvent chord, _In_ int32_t amount) noexcept;

    // The amount as the transport button shows it: "0", "+5", "−3" (with a true minus sign).
    std::wstring TransposeAmountText(_In_ int32_t amount);

    // The keys held on the transpose keyboard, for Stays and While held. Each key that goes down
    // gives the amount it sets. With While held, the last key up gives 0 back, and the key that set
    // the amount going up while others are held gives the newest of them. Not thread safe: the
    // caller keeps one per keyboard on one thread.
    class TransposeKeyboard
    {
    public:
        // The amount a key going down sets.
        int32_t Press(_In_ uint8_t key, _In_ LiveTransposeSettings const& settings);

        // The amount once a key has gone up, or nothing when the amount doesn't change.
        std::optional<int32_t> Release(_In_ uint8_t key, _In_ LiveTransposeSettings const& settings);

        void Clear() noexcept { m_held.clear(); }

    private:
        // In the order they went down. At most 128.
        std::vector<uint8_t> m_held{};
    };
}
