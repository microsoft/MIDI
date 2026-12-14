// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Pure: no precompiled header, no WinRT and no WIL, so document code and unit tests can use it.

#include <windows.h>

#include <limits>
#include <string>
#include <string_view>

namespace midiapp
{
    namespace details
    {
        inline bool ConvertUtf8ToWide(
            _In_ std::string_view text,
            _In_ DWORD flags,
            _Out_ std::wstring& wide) noexcept
        {
            wide.clear();

            if (text.empty())
            {
                return true;
            }

            if (text.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return false;
            }

            auto const length = static_cast<int>(text.size());
            auto const required = ::MultiByteToWideChar(CP_UTF8, flags, text.data(), length, nullptr, 0);

            if (required <= 0)
            {
                return false;
            }

            try
            {
                wide.resize(static_cast<size_t>(required));
            }
            catch (...)
            {
                wide.clear();
                return false;
            }

            if (::MultiByteToWideChar(CP_UTF8, flags, text.data(), length, wide.data(), required) != required)
            {
                wide.clear();
                return false;
            }

            return true;
        }
    }

    // A byte order mark is legal at the start of a UTF-8 file but is not part of its text.
    inline std::string_view WithoutUtf8ByteOrderMark(_In_ std::string_view text) noexcept
    {
        if (text.size() >= 3 &&
            static_cast<unsigned char>(text[0]) == 0xEF &&
            static_cast<unsigned char>(text[1]) == 0xBB &&
            static_cast<unsigned char>(text[2]) == 0xBF)
        {
            text.remove_prefix(3);
        }

        return text;
    }

    // Each invalid UTF-8 sequence becomes U+FFFD, the replacement character, so text from a
    // damaged file still reads. Empty when the input is empty or the conversion fails.
    inline std::wstring Utf8ToWide(_In_ std::string_view text) noexcept
    {
        std::wstring wide{};
        (void)details::ConvertUtf8ToWide(text, 0, wide);

        return wide;
    }

    // Refuses invalid UTF-8 instead of replacing it. False, with wide empty, when the text
    // isn't valid UTF-8 or the conversion fails. Empty input is valid.
    inline bool TryUtf8ToWide(_In_ std::string_view text, _Out_ std::wstring& wide) noexcept
    {
        return details::ConvertUtf8ToWide(text, MB_ERR_INVALID_CHARS, wide);
    }

    // An unpaired surrogate becomes U+FFFD. Empty when the input is empty or the conversion fails.
    inline std::string WideToUtf8(_In_ std::wstring_view text) noexcept
    {
        std::string utf8{};

        if (text.empty() || text.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
        {
            return utf8;
        }

        auto const length = static_cast<int>(text.size());
        auto const required = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);

        if (required <= 0)
        {
            return utf8;
        }

        try
        {
            utf8.resize(static_cast<size_t>(required));
        }
        catch (...)
        {
            utf8.clear();
            return utf8;
        }

        if (::WideCharToMultiByte(CP_UTF8, 0, text.data(), length, utf8.data(), required, nullptr, nullptr) != required)
        {
            utf8.clear();
        }

        return utf8;
    }
}
