// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiPropertyExchangeCodec.h"
#include "MidiCiPropertyData.h"
#include "CapabilityInquiry.MidiPropertyExchangeCodec.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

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

            size_t required{ 0 };

            if (!native::Mcoded7EncodedByteCount(source.size(), required) ||
                required > MaximumViewByteCount)
            {
                return false;
            }

            std::vector<uint8_t> output(required);
            size_t written{ 0 };

            if (!native::EncodeMcoded7(source.data(), source.size(), output.data(), output.size(), written))
            {
                return false;
            }

            output.resize(written);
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

            std::vector<uint8_t> output(source.size());
            size_t written{ 0 };

            if (!native::DecodeMcoded7(source.data(), source.size(), output.data(), output.size(), written))
            {
                return false;
            }

            output.resize(written);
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
