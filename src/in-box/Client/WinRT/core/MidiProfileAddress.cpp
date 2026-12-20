// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiProfileAddress.h"
#include "CapabilityInquiry.MidiProfileAddress.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        constexpr uint8_t HighestFunctionBlockNumber{ 0x1F };
        constexpr uint8_t ImplicitFunctionBlockNumber{ 0x7F };
        constexpr uint8_t HighestIndex{ 0x0F };

        constexpr uint8_t DeviceIdGroup{ 0x7E };
        constexpr uint8_t DeviceIdFunctionBlock{ 0x7F };

        bool IsNumberedFunctionBlock(_In_ uint8_t const functionBlockNumber) noexcept
        {
            return functionBlockNumber <= HighestFunctionBlockNumber;
        }

        // Channel and group addresses can sit on a numbered block or on the implicit block of a
        // group, which uses 0x7F.
        bool IsChannelOrGroupFunctionBlock(_In_ uint8_t const functionBlockNumber) noexcept
        {
            return IsNumberedFunctionBlock(functionBlockNumber) || functionBlockNumber == ImplicitFunctionBlockNumber;
        }

        bool IsIndex(_In_ std::optional<uint8_t> const& index) noexcept
        {
            return index.has_value() && index.value() <= HighestIndex;
        }
    }

    _Use_decl_annotations_
    ci::MidiProfileAddress MidiProfileAddress::InternalCreate(
        ci::MidiProfileAddressKind const kind,
        uint8_t const functionBlockNumber,
        std::optional<uint8_t> const groupIndex,
        std::optional<uint8_t> const channelIndex) noexcept
    {
        switch (kind)
        {
        case ci::MidiProfileAddressKind::Channel:
            if (!IsChannelOrGroupFunctionBlock(functionBlockNumber) || !IsIndex(groupIndex) || !IsIndex(channelIndex))
            {
                return nullptr;
            }
            break;

        case ci::MidiProfileAddressKind::Group:
            if (!IsChannelOrGroupFunctionBlock(functionBlockNumber) || !IsIndex(groupIndex) || channelIndex.has_value())
            {
                return nullptr;
            }
            break;

        case ci::MidiProfileAddressKind::FunctionBlock:
            if (channelIndex.has_value())
            {
                return nullptr;
            }

            // A numbered block has no group. The implicit block of a group is known only by its group.
            if (IsNumberedFunctionBlock(functionBlockNumber))
            {
                if (groupIndex.has_value())
                {
                    return nullptr;
                }
            }
            else if (functionBlockNumber != ImplicitFunctionBlockNumber || !IsIndex(groupIndex))
            {
                return nullptr;
            }
            break;

        default:
            return nullptr;
        }

        try
        {
            auto address = winrt::make_self<MidiProfileAddress>();

            address->m_kind = kind;
            address->m_functionBlockNumber = functionBlockNumber;
            address->m_groupIndex = groupIndex;
            address->m_channelIndex = channelIndex;

            return *address;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    ci::MidiProfileAddress MidiProfileAddress::CreateChannel(
        uint8_t const functionBlockNumber,
        midi2::MidiGroup const& group,
        midi2::MidiChannel const& channel) noexcept
    {
        auto const groupIndex = GroupIndexOf(group);
        auto const channelIndex = ChannelIndexOf(channel);

        if (!groupIndex.has_value() || !channelIndex.has_value())
        {
            return nullptr;
        }

        return InternalCreate(ci::MidiProfileAddressKind::Channel, functionBlockNumber, groupIndex, channelIndex);
    }

    _Use_decl_annotations_
    ci::MidiProfileAddress MidiProfileAddress::CreateGroup(
        uint8_t const functionBlockNumber,
        midi2::MidiGroup const& group) noexcept
    {
        auto const groupIndex = GroupIndexOf(group);

        if (!groupIndex.has_value())
        {
            return nullptr;
        }

        return InternalCreate(ci::MidiProfileAddressKind::Group, functionBlockNumber, groupIndex, std::nullopt);
    }

    _Use_decl_annotations_
    ci::MidiProfileAddress MidiProfileAddress::CreateFunctionBlock(
        uint8_t const functionBlockNumber) noexcept
    {
        if (!IsNumberedFunctionBlock(functionBlockNumber))
        {
            return nullptr;
        }

        return InternalCreate(ci::MidiProfileAddressKind::FunctionBlock, functionBlockNumber, std::nullopt, std::nullopt);
    }

    _Use_decl_annotations_
    ci::MidiProfileAddress MidiProfileAddress::CreateImplicitFunctionBlock(
        midi2::MidiGroup const& group) noexcept
    {
        auto const groupIndex = GroupIndexOf(group);

        if (!groupIndex.has_value())
        {
            return nullptr;
        }

        return InternalCreate(ci::MidiProfileAddressKind::FunctionBlock, ImplicitFunctionBlockNumber, groupIndex, std::nullopt);
    }

    uint8_t MidiProfileAddress::DeviceId() const noexcept
    {
        switch (m_kind)
        {
        case ci::MidiProfileAddressKind::Channel:
            return m_channelIndex.value_or(0) & HighestIndex;

        case ci::MidiProfileAddressKind::Group:
            return DeviceIdGroup;

        default:
            return DeviceIdFunctionBlock;
        }
    }

    _Use_decl_annotations_
    bool MidiProfileAddress::IsSameAddressAs(ci::MidiProfileAddress const& other) const noexcept
    {
        if (other == nullptr)
        {
            return false;
        }

        try
        {
            return other.Kind() == m_kind &&
                other.FunctionBlockNumber() == m_functionBlockNumber &&
                GroupIndexOf(other.Group()) == m_groupIndex &&
                ChannelIndexOf(other.Channel()) == m_channelIndex;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    // Invariant diagnostic text. The block number is hexadecimal, like the Device ID it travels
    // beside, and the group and channel are zero-based indices.
    winrt::hstring MidiProfileAddress::ToString() const noexcept
    {
        try
        {
            auto const block = static_cast<uint32_t>(m_functionBlockNumber);
            auto const group = static_cast<uint32_t>(m_groupIndex.value_or(0));
            auto const channel = static_cast<uint32_t>(m_channelIndex.value_or(0));

            switch (m_kind)
            {
            case ci::MidiProfileAddressKind::Channel:
                return winrt::to_hstring(std::format("Channel: block {:02X}, group index {}, channel index {}", block, group, channel));

            case ci::MidiProfileAddressKind::Group:
                return winrt::to_hstring(std::format("Group: block {:02X}, group index {}", block, group));

            default:
                if (m_groupIndex.has_value())
                {
                    return winrt::to_hstring(std::format("Function block: block {:02X}, group index {}", block, group));
                }

                return winrt::to_hstring(std::format("Function block: block {:02X}", block));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return L"";
        }
    }
}
