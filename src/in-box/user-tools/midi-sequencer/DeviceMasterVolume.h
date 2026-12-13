// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "StudioSetup.h"

#include <array>
#include <map>
#include <optional>

namespace midisequencer
{
    using DeviceMasterKey = std::pair<std::wstring, uint8_t>;

    struct DeviceMasterTarget
    {
        EndpointRef Endpoint{};
        DeviceMasterKey Key{};
        bool operator==(_In_ DeviceMasterTarget const&) const = default;
    };

    // The active chord destination is empty when its row is off, hidden or has no chords.
    std::vector<DeviceMasterTarget> DeviceMasterTargets(
        _In_ Sequence const& sequence, _In_ StudioInputs const& inputs,
        _In_ EndpointRef const& chordsDestination, _In_ EndpointKey const& resolve);
    std::array<uint32_t, 2> DeviceMasterMessage(_In_ uint8_t group, _In_ uint16_t volume);

    // Requested values are local to this process, not device readings or song state.
    class DeviceMasterVolume
    {
    public:
        using Sender = std::function<void(DeviceMasterTarget const&, uint16_t)>;
        void Targets(_In_ std::vector<DeviceMasterTarget> targets);
        std::vector<DeviceMasterTarget> const& Targets() const noexcept { return m_targets; }
        std::optional<uint16_t> Requested(_In_ DeviceMasterKey const& key) const;
        bool Request(_In_ DeviceMasterKey const& key, _In_ double percent, _In_ Sender const& send);

    private:
        std::vector<DeviceMasterTarget> m_targets{};
        std::map<DeviceMasterKey, uint16_t> m_requested{};
    };
}
