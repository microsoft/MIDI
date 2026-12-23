// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "midi_file_sequence.h"

#include <bit>
#include <map>
#include <optional>

namespace midiplayer
{
    using TrackChannelOverrides = std::map<uint16_t, uint8_t>;

    inline std::optional<uint8_t> SingleFileChannel(_In_ uint16_t mask) noexcept
    {
        return std::has_single_bit(mask) ? std::optional{ static_cast<uint8_t>(std::countr_zero(mask)) } : std::nullopt;
    }

    inline std::optional<uint8_t> PlaybackChannelOverride(
        _In_ midifile::MidiSequence const& sequence,
        _In_ TrackChannelOverrides const& overrides,
        _In_ uint16_t trackIndex) noexcept
    {
        auto const found = overrides.find(trackIndex);
        if (found == overrides.end() || found->second >= 16 || trackIndex >= sequence.Tracks.size())
        {
            return std::nullopt;
        }

        auto const source = SingleFileChannel(sequence.Tracks[trackIndex].ChannelMask);
        return source && *source != found->second ? std::optional{ found->second } : std::nullopt;
    }

    struct PlaybackChannelWarnings
    {
        bool SharedDestination{};
        bool SetupLeftOnSource{};
    };

    inline PlaybackChannelWarnings GetPlaybackChannelWarnings(
        _In_ midifile::MidiSequence const& sequence,
        _In_ TrackChannelOverrides const& overrides,
        _In_ uint16_t trackIndex,
        _In_ uint8_t source,
        _In_ uint8_t destination) noexcept
    {
        PlaybackChannelWarnings warnings{};
        auto const destinationBit = static_cast<uint16_t>(1u << destination);

        for (size_t index = 0; index < sequence.Tracks.size(); ++index)
        {
            if (index == trackIndex)
            {
                continue;
            }

            auto const other = PlaybackChannelOverride(sequence, overrides, static_cast<uint16_t>(index));
            if (other ? *other == destination : (sequence.Tracks[index].ChannelMask & destinationBit) != 0)
            {
                warnings.SharedDestination = true;
                break;
            }
        }

        for (auto const& event : sequence.Events)
        {
            if (event.TrackIndex != trackIndex && event.Channel == source &&
                (event.Kind == midifile::EventKind::ControlChange ||
                 event.Kind == midifile::EventKind::ProgramChange ||
                 event.Kind == midifile::EventKind::PitchBend) &&
                PlaybackChannelOverride(sequence, overrides, event.TrackIndex) != destination)
            {
                warnings.SetupLeftOnSource = true;
                break;
            }
        }

        return warnings;
    }
}
