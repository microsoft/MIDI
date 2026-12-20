// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ControllerNames.h"

#ifdef GetObject
#undef GetObject
#endif

namespace midisequencer
{
    namespace
    {
        namespace json = winrt::Windows::Data::Json;

        int Integer(_In_opt_ json::IJsonValue const& value, _In_ int maximum)
        {
            if (value && value.ValueType() == json::JsonValueType::Number)
            {
                auto const n = value.GetNumber();
                if (n >= 0 && n <= maximum && n == std::trunc(n))
                {
                    return static_cast<int>(n);
                }
            }
            return -1;
        }

        std::wstring Text(_In_ json::JsonObject const& entry, _In_ wchar_t const* key)
        {
            auto const value = entry.TryLookup(key);
            return value && value.ValueType() == json::JsonValueType::String ?
                std::wstring{ value.GetString() } : std::wstring{};
        }

        std::optional<uint16_t> ControllerNumber(_In_ json::JsonObject const& entry, _In_ LaneTarget target)
        {
            if (target == LaneTarget::PitchBend || target == LaneTarget::ChannelPressure)
            {
                return uint16_t{ 0 };
            }

            auto const value = entry.TryLookup(L"ctrlIndex");
            if (!value || value.ValueType() != json::JsonValueType::Array) { return std::nullopt; }

            auto const index = value.GetArray();
            if (index.Size() != 2 && (target != LaneTarget::Controller || index.Size() != 1)) { return std::nullopt; }
            auto const high = Integer(index.GetAt(0), 127);
            auto const low = index.Size() == 2 ? Integer(index.GetAt(1), 127) : 0;
            if (high < 0 || low < 0) { return std::nullopt; }

            // A 14-bit CC pair names the coarse controller, not its separate fine lane.
            if (target == LaneTarget::Controller && index.Size() == 2 && (high > 31 || low != high + 32))
            {
                return std::nullopt;
            }
            return static_cast<uint16_t>(target == LaneTarget::Controller ? high : high * 128 + low);
        }
    }

    _Use_decl_annotations_
    ControllerNames ControllerNames::Read(json::JsonArray const& list, uint8_t group, uint8_t firstGroup)
    {
        ControllerNames result{};
        // M2-117 counts channels from 1 across the groups of this function block.
        auto const firstChannel = 1 + 16 * (group - firstGroup);
        for (auto const& value : list)
        {
            if (value.ValueType() != json::JsonValueType::Object)
            {
                result.m_invalid = true;
                continue;
            }
            auto const entry = value.GetObject();
            auto const channel = Integer(entry.TryLookup(L"channel"), 256);
            if (channel < 1) { result.m_invalid = true; continue; }
            if (channel < firstChannel || channel >= firstChannel + 16) { continue; }

            // The device may describe its physical knob separately from the effect of
            // writing to it. Automation sends absolute values.
            auto const recognize = entry.HasKey(L"recognize") ? Text(entry, L"recognize") : L"absolute";
            if (recognize == L"none" || recognize == L"relative") { continue; }
            if (recognize != L"absolute" && recognize != L"both") { result.m_invalid = true; continue; }
            if (entry.HasKey(L"priority"))
            {
                auto const priority = Integer(entry.TryLookup(L"priority"), 5);
                if (priority < 1) { result.m_invalid = true; continue; }
                if (priority == 5) { continue; }
            }

            auto const type = Text(entry, L"ctrlType");
            LaneTarget target{};
            if (type == L"cc") { target = LaneTarget::Controller; }
            else if (type == L"rpn") { target = LaneTarget::Registered; }
            else if (type == L"nrpn") { target = LaneTarget::Assignable; }
            else if (type == L"chPress") { target = LaneTarget::ChannelPressure; }
            else if (type == L"pBend") { target = LaneTarget::PitchBend; }
            else { continue; }

            auto const number = ControllerNumber(entry, target);
            auto title = Text(entry, L"title");
            auto const first = title.find_first_not_of(L" ");
            if (!number || first == std::wstring::npos || title.size() > 128 ||
                std::any_of(title.begin(), title.end(), [](wchar_t c) { return c < L' '; }))
            {
                result.m_invalid = true;
                continue;
            }

            title = title.substr(first, title.find_last_not_of(L" ") - first + 1);
            Key const key{ static_cast<uint8_t>(channel - firstChannel), target, *number };
            auto const [at, added] = result.m_names.try_emplace(key, title);
            if (!added && at->second != title)
            {
                // Keep the conflict until the end so a third entry can't win by order.
                at->second.clear();
                result.m_invalid = true;
            }
        }
        std::erase_if(result.m_names, [](auto const& item) { return item.second.empty(); });
        return result;
    }

    _Use_decl_annotations_
    std::wstring ControllerNames::Name(AutomationLane const& lane, int8_t destinationChannel) const
    {
        if (!lane.Name.empty()) { return lane.Name; }
        auto const channel = destinationChannel < 0 ? lane.Channel : static_cast<uint8_t>(destinationChannel);
        auto const found = m_names.find({ channel, lane.Target, lane.Number });
        return found != m_names.end() ? found->second : std::wstring{};
    }
}
