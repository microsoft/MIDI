// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <sal.h>
#include <windows.h>
#include <chrono>
#include <cstdint>
#include <vector>
#include <winrt\Windows.ApplicationModel.DataTransfer.h>
#include <winrt\Windows.Foundation.h>
#include <winrt\Windows.Storage.Streams.h>
#include <wil\cppwinrt.h>
#include <wil\result_macros.h>

namespace midisequencer::clipboard
{
    namespace foundation = winrt::Windows::Foundation;
    namespace streams = winrt::Windows::Storage::Streams;

    // Both publication and persistence must succeed before a caller may cut its source.
    inline foundation::IAsyncOperation<bool> PublishAsync(
        _In_ winrt::Windows::ApplicationModel::DataTransfer::DataPackage package)
    {
        try
        {
            namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
            transfer::Clipboard::SetContent(package);
            auto const sequence = ::GetClipboardSequenceNumber();
            if (sequence == 0)
            {
                LOG_HR_MSG(E_FAIL, "The clipboard sequence is unavailable.");
                co_return false;
            }
            winrt::apartment_context ui{};
            for (int attempt = 0; ; ++attempt)
            {
                // A retry must not flush another copy that replaced this one during the wait.
                if (::GetClipboardSequenceNumber() != sequence)
                {
                    LOG_HR_MSG(E_CHANGED_STATE, "The clipboard changed while publishing.");
                    co_return false;
                }
                try
                {
                    transfer::Clipboard::Flush();
                    co_return true;
                }
                catch (...)
                {
                    if (attempt == 3) { throw; }
                }
                co_await winrt::resume_after(std::chrono::milliseconds{ 50 });
                co_await ui;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            co_return false;
        }
    }

    // A null buffer is over the reader's limit; an empty buffer is an unsupported data object.
    inline foundation::IAsyncOperation<streams::IBuffer> ReadBytesAsync(
        _In_ foundation::IInspectable data, _In_ uint32_t maximumBytes)
    {
        streams::IRandomAccessStream stream{ nullptr };
        if (auto const direct = data.try_as<streams::IRandomAccessStream>())
        {
            stream = direct;
        }
        else if (auto const reference = data.try_as<streams::IRandomAccessStreamReference>())
        {
            stream = co_await reference.OpenReadAsync();
        }
        else if (auto const buffer = data.try_as<streams::IBuffer>())
        {
            co_return buffer.Length() > maximumBytes ? nullptr : buffer;
        }
        if (stream == nullptr) { co_return streams::Buffer{ uint32_t{ 0 } }; }
        auto const length = stream.Size();
        if (length > maximumBytes) { co_return nullptr; }
        auto const size = static_cast<uint32_t>(length);
        streams::Buffer buffer{ size };
        co_return co_await stream.GetInputStreamAt(0).ReadAsync(buffer, size, streams::InputStreamOptions::None);
    }

    inline std::vector<uint8_t> BytesOf(_In_ streams::IBuffer const& buffer)
    {
        if (buffer == nullptr || buffer.Length() == 0) { return {}; }
        return std::vector<uint8_t>(buffer.data(), buffer.data() + buffer.Length());
    }
}
