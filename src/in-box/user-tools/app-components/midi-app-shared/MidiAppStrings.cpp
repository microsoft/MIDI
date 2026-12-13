// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiAppStrings.h"

namespace midiapp::resources
{
    namespace
    {
        std::once_flag g_loaderInitialized;
        winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceLoader g_loader{ nullptr };

        winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceLoader const& Loader() noexcept
        {
            std::call_once(g_loaderInitialized, []() noexcept
                {
                    try
                    {
                        g_loader = winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceLoader();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to create the resource loader. Falling back to resource keys.")
                });

            return g_loader;
        }
    }

    _Use_decl_annotations_
    winrt::hstring GetString(std::wstring_view resourceKey) noexcept
    {
        try
        {
            auto const& loader = Loader();

            if (loader != nullptr)
            {
                auto value = loader.GetString(resourceKey);

                if (!value.empty())
                {
                    return value;
                }
            }
        }
        catch (...)
        {
            // Expected: a key with no string throws, and that isn't worth an event on every call
        }

        try
        {
            return winrt::hstring{ resourceKey };
        }
        catch (...)
        {
            return {};
        }
    }

    _Use_decl_annotations_
    std::wstring DescribeFileSize(uint64_t bytes) noexcept
    {
        try
        {
            if (bytes < 1024)
            {
                return std::wstring{ FormatString(L"SizeBytesFormat", std::to_wstring(bytes)) };
            }

            if (bytes < 1024 * 1024)
            {
                return std::wstring{ FormatString(L"SizeKilobytesFormat", std::to_wstring((bytes + 512) / 1024)) };
            }

            if (bytes < 1024ull * 1024 * 1024)
            {
                return std::wstring{ FormatString(L"SizeMegabytesFormat", std::to_wstring((bytes + 512 * 1024) / (1024 * 1024))) };
            }

            auto const tenths = (bytes * 10 + 512ull * 1024 * 1024) / (1024ull * 1024 * 1024);

            return std::wstring{ FormatString(
                L"SizeGigabytesFormat",
                std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10)) };
        }
        catch (...)
        {
            return {};
        }
    }
}
