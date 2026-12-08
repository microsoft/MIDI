// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Live controllers (design section 72): a knob or slider on a MIDI controller, learned for a
// setting, moves that setting while the music plays. This is the part that doesn't care what the
// setting is: what a controller message says, whether a mapping hears it, and how its value
// becomes one of the setting's values. A setting is a target id and a range of whole numbers, so
// anything can be made learnable: GeneratorControls.h has the generators' settings.
//
// Free of pch.h and XAML, so the unit tests use it unchanged.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // A setting's id is short, and one owner keeps only a few mappings.
    inline constexpr size_t MaximumControlTargetLength = 64;
    inline constexpr size_t MaximumControllerMappings = 32;

    // A controller message: MIDI 1.0 (a 7-bit value) or MIDI 2.0 (a 32-bit value).
    struct HeardController
    {
        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };
        uint8_t Number{ 0 };
        uint32_t Value{ 0 };
        bool Wide{ false };             // MIDI 2.0: Value has 32 bits

        bool operator==(HeardController const&) const = default;
    };

    // The controller a message is, or nothing for anything else.
    std::optional<HeardController> ControllerIn(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

    // A setting's values: the whole numbers from Minimum to Maximum.
    struct LiveControlRange
    {
        int32_t Minimum{ 0 };
        int32_t Maximum{ 127 };
    };

    // A controller's travel is split into equal parts, one for each of the setting's values, so
    // the bottom gives Minimum and the top gives Maximum, for a 7-bit and a 32-bit controller
    // alike. A MIDI 1.0 value made into a MIDI 2.0 one lands on the same setting. A setting with
    // more values than a 7-bit controller has steps gets the steps spread from bottom to top.
    int32_t ScaleController(_In_ HeardController const& heard, _In_ LiveControlRange const& range) noexcept;

    // Where a 7-bit controller sits for a setting's value, for what the remote control sends back
    // to a surface. For any value a 7-bit controller can give, ScaleController gives that value
    // again, so a moved fader isn't sent somewhere else.
    uint8_t ControllerPosition(_In_ LiveControlRange const& range, _In_ int32_t value) noexcept;

    // Whether a mapping hears a controller. The app matches the device, by its id now; this
    // matches where it came from (a device or the remote control), the group, the channel and
    // the controller number.
    bool MappingHears(_In_ ControllerMapping const& mapping, _In_ bool fromRemote, _In_ HeardController const& heard) noexcept;

    // The mapping Learn makes from the first controller it hears.
    ControllerMapping LearnedMapping(_In_ std::wstring_view target, _In_ EndpointRef const& endpoint, _In_ bool fromRemote, _In_ HeardController const& heard);

    // The mapping for a target, or null.
    ControllerMapping const* FindMapping(_In_ std::vector<ControllerMapping> const& mappings, _In_ std::wstring_view target) noexcept;

    // Learn: the mapping replaces the one for its target, if any. False when the list is full.
    bool SetMapping(_Inout_ std::vector<ControllerMapping>& mappings, _In_ ControllerMapping mapping);

    // Forget: true when there was one.
    bool ForgetMapping(_Inout_ std::vector<ControllerMapping>& mappings, _In_ std::wstring_view target);

    // What a file can't be trusted with: no target, a target that's too long, a second mapping
    // for the same target, numbers out of range, and more than the most an owner keeps.
    void NormalizeMappings(_Inout_ std::vector<ControllerMapping>& mappings);
}
