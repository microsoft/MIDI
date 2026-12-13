// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "DeviceMasterVolume.h"
#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Utilities.Messages.h>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace midisequencer
{
    _Use_decl_annotations_
    std::vector<DeviceMasterTarget> DeviceMasterTargets(Sequence const& sequence, StudioInputs const& inputs,
        EndpointRef const& chordsDestination, EndpointKey const& resolve)
    {
        std::vector<DeviceMasterTarget> targets;
        std::set<DeviceMasterKey> seen;
        auto const addOutput = [&](EndpointRef const& endpoint, uint8_t group)
        {
            if (endpoint.IsEmpty()) { return; }
            if (group > 15) { throw std::invalid_argument("Invalid output group."); }
            auto id = resolve(endpoint);
            if (id.empty() || (GroupsOff(inputs.Ports, endpoint, true, resolve) & (1u << group)) != 0) { return; }
            DeviceMasterKey key{ std::move(id), group };
            if (seen.insert(key).second) { targets.push_back({ endpoint, std::move(key) }); }
        };
        ForEachTrack(sequence, [&](Track const& track, size_t)
        {
            if (!track.IsFolder) { addOutput(track.Destination.Endpoint, track.Destination.Group); }
            return true;
        });
        addOutput(chordsDestination, 0);
        addOutput(inputs.Metronome, inputs.MetronomeGroup);
        for (auto const& output : inputs.Sync)
        {
            if (output.Sync.AnyChosen()) { addOutput(output.Endpoint, output.Group); }
        }
        addOutput(inputs.TimeCode, inputs.TimeCodeGroup);
        return targets;
    }

    _Use_decl_annotations_
    std::array<uint32_t, 2> DeviceMasterMessage(uint8_t group, uint16_t volume)
    {
        if (group > 15 || volume > 0x3FFF) { throw std::invalid_argument("Invalid master volume request."); }
        namespace midi = winrt::Windows::Devices::Midi2;
        auto const packet = midi::Utilities::Messages::MidiMessageBuilder::BuildSystemExclusive7Message(
            0, midi::MidiGroup{ group }, 0, 6, 0x7F, 0x7F, 0x04, 0x01,
            static_cast<uint8_t>(volume & 0x7F), static_cast<uint8_t>((volume >> 7) & 0x7F));
        return { packet.Word0(), packet.Word1() };
    }

    _Use_decl_annotations_
    void DeviceMasterVolume::Targets(std::vector<DeviceMasterTarget> targets)
    {
        std::set<DeviceMasterKey> seen;
        for (auto const& target : targets)
        {
            if (target.Key.first.empty() || target.Key.second > 15 || !seen.insert(target.Key).second)
            {
                throw std::invalid_argument("A master needs one resolved output port.");
            }
        }
        m_targets = std::move(targets);
    }

    _Use_decl_annotations_
    std::optional<uint16_t> DeviceMasterVolume::Requested(DeviceMasterKey const& key) const
    {
        auto const found = m_requested.find(key);
        return found == m_requested.end() ? std::nullopt : std::optional{ found->second };
    }

    _Use_decl_annotations_
    bool DeviceMasterVolume::Request(DeviceMasterKey const& key, double percent, Sender const& send)
    {
        if (!std::isfinite(percent) || percent < 0 || percent > 100) { return false; }
        auto const found = std::find_if(m_targets.begin(), m_targets.end(),
            [&key](auto const& target) { return target.Key == key; });
        if (found == m_targets.end()) { return false; }
        auto const target = *found;
        auto const value = static_cast<uint16_t>(std::lround(percent * 16383.0 / 100.0));
        m_requested[key] = value;
        send(target, value);
        return true;
    }
}
