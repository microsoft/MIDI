// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Live knobs for generators (design section 72): the generator settings a controller can be
// learned for, by the id a ControllerMapping keeps, with each one's range and how a value is
// written back; and Freeze, which keeps a generator playing the pass it's on.
//
// Free of pch.h and XAML, so the unit tests use it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "HeardRecord.h"
#include "LiveControls.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // The ids. They're saved in files, so they never change.
    inline constexpr wchar_t GeneratorControlBusy[] = L"busy";              // how busy: the chance melody, Evolve, the infinity series
    inline constexpr wchar_t GeneratorControlDensity[] = L"density";        // Life's scatter
    inline constexpr wchar_t GeneratorControlLifeRule[] = L"lifeRule";
    inline constexpr wchar_t GeneratorControlMutations[] = L"mutations";    // Evolve
    inline constexpr wchar_t GeneratorControlRate[] = L"rate";              // the step, every type
    inline constexpr wchar_t GeneratorControlBlockRhythm[] = L"blockRhythm";
    inline constexpr wchar_t GeneratorControlStrumShape[] = L"strumShape";
    inline constexpr wchar_t GeneratorControlKey[] = L"key";                // the key note
    inline constexpr wchar_t GeneratorControlOctave[] = L"octave";          // the range, an octave at a time

    // The step sizes the generator's header offers, shortest first: an arpeggiator also gets the
    // chip speeds.
    std::vector<int64_t> GeneratorStepChoices(_In_ bool arpeggiator);

    // The range of values a setting takes for a controller, or nothing when this type of
    // generator doesn't have it. Choices count from 0 in the order the panel shows them. The rate
    // counts from the slowest step, so turning a knob up plays faster.
    std::optional<LiveControlRange> GeneratorControlRange(_In_ GeneratorSettings const& generator, _In_ std::wstring_view target);

    // Sets a setting to a value in its range. False when nothing changed, or the type doesn't
    // have it. The key also turns Song key off, since a controller picks the key itself. The
    // octave moves the whole range and keeps its width.
    bool SetGeneratorControl(_Inout_ GeneratorSettings& generator, _In_ std::wstring_view target, _In_ int32_t value);

    // Freeze: a generator keeps playing one pass, the first it plays after it was frozen, until
    // it's thawed, however many times its placement or its launched clip goes round. A pass is
    // worked out from the settings, the seed and the pass number, so playing that number again
    // plays the same notes. Kept by clip id. Not thread safe: the engine keeps one under its lock.
    class FrozenPasses
    {
    public:
        static constexpr size_t MaximumFrozen = 256;

        // False when too many are frozen already.
        bool Freeze(_In_ std::wstring const& clipId, _In_ bool frozen);

        bool IsFrozen(_In_ std::wstring const& clipId) const noexcept;

        // The pass a frozen clip plays, once it has played one since it was frozen.
        std::optional<uint64_t> PinnedPass(_In_ std::wstring const& clipId) const noexcept;

        // The pass a clip plays in place of pass: pass itself unless it's frozen.
        uint64_t PassToPlay(_In_ std::wstring const& clipId, _In_ uint64_t pass);

        std::vector<std::wstring> FrozenClips() const;

        bool Empty() const noexcept { return m_frozen.empty(); }
        void Clear() noexcept { m_frozen.clear(); }

        // While pins is set, each frozen clip PassToPlay answers for goes in it, with its pass, so
        // the engine can write down what one render played (HeardRecord.h). Nothing allocates.
        void CapturePins(_In_opt_ HeardPins* pins) noexcept { m_pins = pins; }

    private:
        std::unordered_map<std::wstring, std::optional<uint64_t>> m_frozen{};
        HeardPins* m_pins{ nullptr };
    };
}
