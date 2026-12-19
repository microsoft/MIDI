// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiPropertyExchangeCodec.h"
#include "CapabilityInquiry.MidiPropertyExchangeCodec.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        // Mcoded7 (M2-103-UM section 6.1.7) sends up to seven bytes behind one byte that holds their
        // high bits. The first byte of the group has its high bit in bit 6, the next in bit 5, and so on.
        constexpr size_t Mcoded7GroupByteCount{ 7 };

        // Every view returned here is indexed by a 32-bit size.
        constexpr size_t MaximumViewByteCount{ UINT32_MAX };

        foundation::Collections::IVectorView<uint8_t> EmptyByteView() noexcept
        {
            try
            {
                return winrt::single_threaded_vector<uint8_t>().GetView();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        // Reads every byte once. Throws if the source can't be read, so a caller never works with
        // part of it.
        std::vector<uint8_t> ReadAllBytes(_In_ foundation::Collections::IIterable<uint8_t> const& source)
        {
            std::vector<uint8_t> bytes{};

            for (auto const value : source)
            {
                if (bytes.size() >= MaximumViewByteCount)
                {
                    throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW));
                }

                bytes.push_back(value);
            }

            return bytes;
        }
    }

    _Use_decl_annotations_
    bool MidiPropertyExchangeCodec::TryEncodeMcoded7(
        foundation::Collections::IIterable<uint8_t> const& data,
        foundation::Collections::IVectorView<uint8_t>& encoded) noexcept
    {
        encoded = EmptyByteView();

        if (data == nullptr)
        {
            return false;
        }

        try
        {
            auto const source = ReadAllBytes(data);

            // One prefix byte for each group of up to seven.
            auto const groupCount = (source.size() + Mcoded7GroupByteCount - 1) / Mcoded7GroupByteCount;

            if (source.size() > MaximumViewByteCount - groupCount)
            {
                return false;
            }

            std::vector<uint8_t> output{};
            output.reserve(source.size() + groupCount);

            for (size_t start = 0; start < source.size(); start += Mcoded7GroupByteCount)
            {
                auto const count = (std::min)(Mcoded7GroupByteCount, source.size() - start);

                uint8_t highBits{ 0 };

                for (size_t i = 0; i < count; i++)
                {
                    if ((source[start + i] & 0x80) != 0)
                    {
                        highBits |= static_cast<uint8_t>(0x40 >> i);
                    }
                }

                output.push_back(highBits);

                for (size_t i = 0; i < count; i++)
                {
                    output.push_back(static_cast<uint8_t>(source[start + i] & 0x7F));
                }
            }

            encoded = winrt::single_threaded_vector<uint8_t>(std::move(output)).GetView();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            encoded = EmptyByteView();
            return false;
        }
    }

    _Use_decl_annotations_
    bool MidiPropertyExchangeCodec::TryDecodeMcoded7(
        foundation::Collections::IIterable<uint8_t> const& encoded,
        foundation::Collections::IVectorView<uint8_t>& data) noexcept
    {
        data = EmptyByteView();

        if (encoded == nullptr)
        {
            return false;
        }

        try
        {
            auto const source = ReadAllBytes(encoded);

            std::vector<uint8_t> output{};
            output.reserve(source.size());

            size_t offset = 0;

            while (offset < source.size())
            {
                auto const highBits = source[offset++];

                if ((highBits & 0x80) != 0)
                {
                    return false;
                }

                auto const count = (std::min)(Mcoded7GroupByteCount, source.size() - offset);

                // A prefix byte must have at least one byte after it.
                if (count == 0)
                {
                    return false;
                }

                // In a short final group, the bits for bytes that aren't there must be zero.
                auto const unusedBits = static_cast<uint8_t>((1u << (Mcoded7GroupByteCount - count)) - 1);

                if ((highBits & unusedBits) != 0)
                {
                    return false;
                }

                for (size_t i = 0; i < count; i++)
                {
                    auto const value = source[offset++];

                    if ((value & 0x80) != 0)
                    {
                        return false;
                    }

                    auto const highBit = ((highBits & (0x40 >> i)) != 0) ? static_cast<uint8_t>(0x80) : static_cast<uint8_t>(0);

                    output.push_back(static_cast<uint8_t>(value | highBit));
                }
            }

            data = winrt::single_threaded_vector<uint8_t>(std::move(output)).GetView();

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            data = EmptyByteView();
            return false;
        }
    }
}
