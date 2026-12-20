// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <array>
#include <vector>

// Capability inquiry types keep plain values and hand out a new object on every read. MidiGroup,
// MidiChannel, MidiUniqueId and MidiProfileId have setters, so returning a stored object would let
// one caller change what every other caller sees.

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    using MidiProfileIdBytes = std::array<uint8_t, 5>;

    inline std::optional<uint8_t> GroupIndexOf(_In_ midi2::MidiGroup const& group) noexcept
    {
        if (group == nullptr)
        {
            return std::nullopt;
        }

        try
        {
            return static_cast<uint8_t>(group.Index() & 0x0F);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return std::nullopt;
        }
    }

    inline std::optional<uint8_t> ChannelIndexOf(_In_ midi2::MidiChannel const& channel) noexcept
    {
        if (channel == nullptr)
        {
            return std::nullopt;
        }

        try
        {
            return static_cast<uint8_t>(channel.Index() & 0x0F);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return std::nullopt;
        }
    }

    inline std::optional<uint32_t> MuidValueOf(_In_ ci::MidiUniqueId const& muid) noexcept
    {
        if (muid == nullptr)
        {
            return std::nullopt;
        }

        try
        {
            return static_cast<uint32_t>(muid.AsCombined28BitValue() & 0x0FFFFFFF);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return std::nullopt;
        }
    }

    inline std::optional<MidiProfileIdBytes> ProfileIdBytesOf(_In_ ci::MidiProfileId const& profileId) noexcept
    {
        if (profileId == nullptr)
        {
            return std::nullopt;
        }

        try
        {
            return MidiProfileIdBytes
            {
                static_cast<uint8_t>(profileId.IdByte1() & 0x7F),
                static_cast<uint8_t>(profileId.IdByte2() & 0x7F),
                static_cast<uint8_t>(profileId.IdByte3() & 0x7F),
                static_cast<uint8_t>(profileId.IdByte4() & 0x7F),
                static_cast<uint8_t>(profileId.IdByte5() & 0x7F)
            };
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return std::nullopt;
        }
    }

    inline midi2::MidiGroup NewGroup(_In_ std::optional<uint8_t> const& index) noexcept
    {
        if (!index.has_value())
        {
            return nullptr;
        }

        try
        {
            return midi2::MidiGroup(index.value());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    inline midi2::MidiChannel NewChannel(_In_ std::optional<uint8_t> const& index) noexcept
    {
        if (!index.has_value())
        {
            return nullptr;
        }

        try
        {
            return midi2::MidiChannel(index.value());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    inline ci::MidiUniqueId NewMuid(_In_ std::optional<uint32_t> const& value) noexcept
    {
        if (!value.has_value())
        {
            return nullptr;
        }

        try
        {
            return ci::MidiUniqueId(value.value());
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    inline ci::MidiProfileId NewProfileId(_In_ std::optional<MidiProfileIdBytes> const& bytes) noexcept
    {
        if (!bytes.has_value())
        {
            return nullptr;
        }

        try
        {
            auto const& b = bytes.value();
            return ci::MidiProfileId(b[0], b[1], b[2], b[3], b[4]);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    // A JSON object or value is copied through its text, so the copy shares nothing with the
    // original.
    inline json::JsonObject CopyJsonObject(_In_ json::JsonObject const& value) noexcept
    {
        if (value == nullptr)
        {
            return nullptr;
        }

        try
        {
            json::JsonObject copy{ nullptr };
            if (json::JsonObject::TryParse(value.Stringify(), copy))
            {
                return copy;
            }

            return nullptr;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    inline json::IJsonValue CopyJsonValue(_In_ json::IJsonValue const& value) noexcept
    {
        if (value == nullptr)
        {
            return nullptr;
        }

        try
        {
            json::JsonValue copy{ nullptr };
            if (json::JsonValue::TryParse(value.Stringify(), copy))
            {
                return copy;
            }

            return nullptr;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    inline foundation::Collections::IVectorView<uint8_t> NewByteView(_In_ std::vector<uint8_t> const& bytes) noexcept
    {
        try
        {
            return winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>(bytes)).GetView();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    // A message has vector properties a caller can change, so it is kept as the system exclusive
    // bytes it was parsed from and parsed again on every read.
    inline std::optional<std::vector<uint8_t>> MessageBytesOf(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept
    {
        if (message == nullptr)
        {
            return std::nullopt;
        }

        try
        {
            auto const data = message.Data();

            if (data == nullptr)
            {
                return std::nullopt;
            }

            std::vector<uint8_t> bytes(data.Size());

            if (!bytes.empty())
            {
                data.GetMany(0, bytes);
            }

            return bytes;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return std::nullopt;
        }
    }

    inline ci::MidiCapabilityInquiryMessage NewMessage(_In_ std::optional<std::vector<uint8_t>> const& bytes) noexcept
    {
        if (!bytes.has_value())
        {
            return nullptr;
        }

        try
        {
            return ci::MidiCapabilityInquiryMessage::FromSystemExclusiveData(
                winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>(bytes.value())));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }
}
