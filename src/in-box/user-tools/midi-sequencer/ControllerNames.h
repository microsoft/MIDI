// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "SequenceModel.h"
#include <map>
#include <tuple>

namespace midisequencer
{
    // One destination group. Never part of a sequence or its undo history.
    class ControllerNames
    {
    public:
        static ControllerNames Read(
            _In_ winrt::Windows::Data::Json::JsonArray const& list,
            _In_ uint8_t group, _In_ uint8_t firstGroup);

        std::wstring Name(_In_ AutomationLane const& lane, _In_ int8_t destinationChannel) const;
        bool Empty() const noexcept { return m_names.empty(); }
        bool HasInvalidEntries() const noexcept { return m_invalid; }

    private:
        using Key = std::tuple<uint8_t, LaneTarget, uint16_t>;
        std::map<Key, std::wstring> m_names{};
        bool m_invalid{};
    };
}
