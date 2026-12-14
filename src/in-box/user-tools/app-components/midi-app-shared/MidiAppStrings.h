// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Strings from the tool's own Strings\<language>\Resources.resw. Each tool's StringResources.h
// includes this and points its own resources namespace at midiapp::resources, so existing calls
// such as res::GetString keep working.

namespace midiapp::resources
{
    // Never throws. If the resource system can't be used, or the key is missing, the key itself
    // comes back, so the window still shows something a developer can find.
    winrt::hstring GetString(_In_ std::wstring_view resourceKey) noexcept;

    namespace details
    {
        // std::format has no formatter for winrt::hstring
        inline std::wstring AsFormattable(_In_ winrt::hstring const& value)
        {
            return std::wstring{ value };
        }

        // Decayed, so a string literal becomes a pointer rather than an array copy
        template <typename TValue>
        inline std::decay_t<TValue const&> AsFormattable(_In_ TValue const& value)
        {
            return value;
        }
    }

    // A resource string with std::format placeholders ({0}, {1}) filled in. If the string can't
    // be formatted, the unformatted string comes back rather than nothing.
    template <typename... TArgs>
    winrt::hstring FormatString(_In_ std::wstring_view resourceKey, _In_ TArgs&&... args) noexcept
    {
        try
        {
            auto const formatString = GetString(resourceKey);

            // Materialized first, because make_wformat_args needs lvalues
            auto values = std::make_tuple(details::AsFormattable(std::forward<TArgs>(args))...);

            return std::apply(
                [&formatString](auto&... unpacked)
                {
                    return winrt::hstring{ std::vformat(
                        std::wstring_view{ formatString }, std::make_wformat_args(unpacked...)) };
                },
                values);
        }
        catch (...)
        {
            return GetString(resourceKey);
        }
    }

    // A count with its noun, such as "1 file" or "5 files". The singular is its own resource
    // string, because many languages change more than an ending, so it can't be built in code.
    inline winrt::hstring FormatCount(
        _In_ std::wstring_view oneKey,
        _In_ std::wstring_view manyKey,
        _In_ uint32_t count) noexcept
    {
        return count == 1 ? GetString(oneKey) : FormatString(manyKey, count);
    }

    // A file size in words, from the tool's SizeBytesFormat, SizeKilobytesFormat,
    // SizeMegabytesFormat and SizeGigabytesFormat strings. Gigabytes carry one decimal place,
    // because the difference between one and two matters to somebody about to copy a file onto a
    // memory stick.
    std::wstring DescribeFileSize(_In_ uint64_t bytes) noexcept;
}
