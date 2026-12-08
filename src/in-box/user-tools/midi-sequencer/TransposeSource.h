// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The transpose source (design sections 66 and 67): the keyboard whose keys set live transpose,
// and which of its keys do. Kept in the PC's settings, because it describes the studio, not the
// music. No XAML here, so the tests compile it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <vector>

#include "LiveChords.h"
#include "LiveTranspose.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // What the keys on the transpose keyboard do (design section 69).
    enum class TransposeKeysDo : uint8_t
    {
        Transpose = 0,      // move the tracks with T on
        Chords = 1,         // the keys held make a chord that replaces the Key and chords row's
    };

    struct TransposeSourceSettings
    {
        // Empty is No source: live transpose has no keyboard, and the tracks keep their T.
        EndpointRef Endpoint{};

        // -1 is any group, and any channel.
        int8_t Group{ -1 };
        int8_t Channel{ -1 };

        TransposeKeysDo KeysDo{ TransposeKeysDo::Transpose };

        // Only these keys set the transpose. The rest of the keyboard plays on as usual.
        bool OnlyKeysInRange{ false };
        uint8_t LowestKey{ 36 };
        uint8_t HighestKey{ 47 };

        // When a key takes effect, Stays or While held, and the no-transpose key.
        LiveTransposeSettings Playing{};

        bool IsOn() const noexcept { return !Endpoint.IsEmpty(); }

        bool operator==(TransposeSourceSettings const&) const = default;
    };

    // Whether a key sets the transpose: every key does, unless Only these keys leaves it out.
    bool IsTransposeKey(_In_ TransposeSourceSettings const& settings, _In_ uint8_t key) noexcept;

    // Whether a group and channel are ones the source listens to.
    bool IsTransposeGroupAndChannel(_In_ TransposeSourceSettings const& settings, _In_ uint8_t group, _In_ uint8_t channel) noexcept;

    // Whether a track recording from the same device on a group (-1 any) and channels (one bit
    // each) hears some of what the transpose source takes.
    bool TransposeSourceShares(_In_ TransposeSourceSettings const& settings, _In_ int8_t group, _In_ uint16_t channels) noexcept;

    // What one message from the source device did.
    struct TransposeHeard
    {
        // A transpose key, or its note off, pressure or other per-note message: it isn't played,
        // recorded or arpeggiated.
        bool Consumed{ false };

        // The key that went down, when one did.
        std::optional<uint8_t> KeyDown{};

        // The new amount, when it changes.
        std::optional<int32_t> Amount{};

        // In Chords, whether the chord changed, and the chord now. Nothing goes back to the Key
        // and chords row's chords.
        bool ChordChanged{ false };
        std::optional<KeyboardChord> Chord{};
    };

    // The keys held on the transpose keyboard. A key it takes on the way down is the one whose
    // note off, pressure and per-note messages it takes too, whatever the settings say by then, so
    // a key echoed before the settings changed still gets its note off. Not thread safe: the
    // caller keeps one under its own lock.
    class TransposeInput
    {
    public:
        // A message from the source device. The caller has checked the device.
        TransposeHeard Hear(_In_ TransposeSourceSettings const& settings, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount);

        // Forgets the keys held, such as when the source moves to another device.
        void Clear() noexcept;

    private:
        // Group, channel and key of each key taken and still down, in the order they went down.
        std::vector<uint16_t> m_taken{};
        TransposeKeyboard m_keyboard{};
        ChordKeyboard m_chords{};
    };
}
