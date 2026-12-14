// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LiveControls.h"

#include <algorithm>
#include <utility>

namespace midisequencer
{
    _Use_decl_annotations_
    std::optional<HeardController> ControllerIn(uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return std::nullopt;
        }

        auto const type = words[0] >> 28;

        if (((words[0] >> 20) & 0x0F) != 0xB)
        {
            return std::nullopt;
        }

        HeardController heard{};
        heard.Group = static_cast<uint8_t>((words[0] >> 24) & 0x0F);
        heard.Channel = static_cast<uint8_t>((words[0] >> 16) & 0x0F);
        heard.Number = static_cast<uint8_t>((words[0] >> 8) & 0x7F);

        if (type == 0x2)
        {
            heard.Value = words[0] & 0x7F;
            return heard;
        }

        if (type == 0x4 && wordCount >= 2)
        {
            heard.Value = words[1];
            heard.Wide = true;
            return heard;
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    int32_t ScaleController(HeardController const& heard, LiveControlRange const& range) noexcept
    {
        auto const low = std::min(range.Minimum, range.Maximum);
        auto const high = std::max(range.Minimum, range.Maximum);
        auto const values = static_cast<uint64_t>(static_cast<int64_t>(high) - static_cast<int64_t>(low)) + 1;

        // The part of the travel the value is in: 2^32 values for a 32-bit controller, 128 for a
        // 7-bit one. A 7-bit controller has fewer steps than a setting with more than 128 values,
        // so its 128 steps are spread over the range from the bottom to the top.
        if (!heard.Wide && values > 128)
        {
            auto const spread = (static_cast<uint64_t>(std::min<uint32_t>(heard.Value, 127)) * (values - 1) + 63) / 127;
            return static_cast<int32_t>(static_cast<int64_t>(low) + static_cast<int64_t>(std::min(spread, values - 1)));
        }

        auto const part = heard.Wide
            ? (static_cast<uint64_t>(heard.Value) * values) >> 32
            : (static_cast<uint64_t>(std::min<uint32_t>(heard.Value, 127)) * values) / 128;

        return static_cast<int32_t>(static_cast<int64_t>(low) + static_cast<int64_t>(std::min(part, values - 1)));
    }

    _Use_decl_annotations_
    uint8_t ControllerPosition(LiveControlRange const& range, int32_t value) noexcept
    {
        auto const low = std::min(range.Minimum, range.Maximum);
        auto const high = std::max(range.Minimum, range.Maximum);
        auto const values = static_cast<uint64_t>(static_cast<int64_t>(high) - static_cast<int64_t>(low)) + 1;
        auto const offset = static_cast<uint64_t>(static_cast<int64_t>(std::clamp(value, low, high)) - static_cast<int64_t>(low));

        if (values > 128)
        {
            return static_cast<uint8_t>(std::min<uint64_t>((offset * 127 + (values - 1) / 2) / (values - 1), 127));
        }

        // The first 7-bit value of the value's part of the travel.
        return static_cast<uint8_t>(std::min<uint64_t>((offset * 128 + values - 1) / values, 127));
    }

    _Use_decl_annotations_
    bool MappingHears(ControllerMapping const& mapping, bool fromRemote, HeardController const& heard) noexcept
    {
        return mapping.Remote == fromRemote && mapping.Group == heard.Group && mapping.Channel == heard.Channel && mapping.Controller == heard.Number;
    }

    _Use_decl_annotations_
    ControllerMapping LearnedMapping(std::wstring_view target, EndpointRef const& endpoint, bool fromRemote, HeardController const& heard)
    {
        ControllerMapping mapping{};
        mapping.Target = std::wstring{ target.substr(0, MaximumControlTargetLength) };
        mapping.Remote = fromRemote;

        if (!fromRemote)
        {
            mapping.Endpoint = endpoint;
        }

        mapping.Group = static_cast<uint8_t>(heard.Group & 0x0F);
        mapping.Channel = static_cast<uint8_t>(heard.Channel & 0x0F);
        mapping.Controller = static_cast<uint8_t>(heard.Number & 0x7F);
        return mapping;
    }

    _Use_decl_annotations_
    ControllerMapping const* FindMapping(std::vector<ControllerMapping> const& mappings, std::wstring_view target) noexcept
    {
        for (auto const& mapping : mappings)
        {
            if (mapping.Target == target)
            {
                return &mapping;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    bool SetMapping(std::vector<ControllerMapping>& mappings, ControllerMapping mapping)
    {
        if (mapping.Target.empty() || mapping.Target.size() > MaximumControlTargetLength)
        {
            return false;
        }

        for (auto& existing : mappings)
        {
            if (existing.Target == mapping.Target)
            {
                existing = std::move(mapping);
                return true;
            }
        }

        if (mappings.size() >= MaximumControllerMappings)
        {
            return false;
        }

        mappings.push_back(std::move(mapping));
        return true;
    }

    _Use_decl_annotations_
    bool ForgetMapping(std::vector<ControllerMapping>& mappings, std::wstring_view target)
    {
        return std::erase_if(mappings, [target](ControllerMapping const& mapping) { return mapping.Target == target; }) > 0;
    }

    _Use_decl_annotations_
    void NormalizeMappings(std::vector<ControllerMapping>& mappings)
    {
        std::vector<ControllerMapping> kept{};

        for (auto& mapping : mappings)
        {
            if (mapping.Target.empty() || mapping.Target.size() > MaximumControlTargetLength || FindMapping(kept, mapping.Target) != nullptr)
            {
                continue;
            }

            if (kept.size() >= MaximumControllerMappings)
            {
                break;
            }

            mapping.Group &= 0x0F;
            mapping.Channel &= 0x0F;
            mapping.Controller &= 0x7F;

            if (mapping.Remote)
            {
                mapping.Endpoint = EndpointRef{};
            }

            kept.push_back(std::move(mapping));
        }

        mappings = std::move(kept);
    }
}
