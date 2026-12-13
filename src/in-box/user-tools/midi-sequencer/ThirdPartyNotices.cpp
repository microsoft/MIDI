// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ThirdPartyNotices.h"

#include <climits>
#include <new>

namespace midisequencer
{
    namespace
    {
        ThirdPartyNotices Failed(_In_ HRESULT error) noexcept
        {
            ThirdPartyNotices result{};
            result.Error = error;
            return result;
        }

        // The last Win32 error, never S_OK: a failure with no code set still has to read as one.
        HRESULT LastError() noexcept
        {
            auto const error = ::GetLastError();
            return error == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(error);
        }
    }

    _Use_decl_annotations_
    ThirdPartyNotices DecodeThirdPartyNotices(std::string_view bytes) noexcept
    {
        try
        {
            constexpr std::string_view ByteOrderMark{ "\xEF\xBB\xBF" };

            if (bytes.starts_with(ByteOrderMark))
            {
                bytes.remove_prefix(ByteOrderMark.size());
            }

            if (bytes.size() > MaximumThirdPartyNoticesBytes)
            {
                return Failed(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
            }

            if (bytes.empty() || bytes.find('\0') != std::string_view::npos)
            {
                return Failed(HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
            }

            static_assert(MaximumThirdPartyNoticesBytes <= INT_MAX);
            auto const byteCount = static_cast<int>(bytes.size());

            auto const length = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), byteCount, nullptr, 0);

            if (length <= 0)
            {
                return Failed(LastError());
            }

            std::wstring decoded(static_cast<size_t>(length), L'\0');

            if (::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), byteCount, decoded.data(), length) != length)
            {
                return Failed(LastError());
            }

            ThirdPartyNotices result{};
            result.Text.reserve(decoded.size());

            for (size_t i = 0; i < decoded.size(); ++i)
            {
                if (decoded[i] == L'\r')
                {
                    result.Text.push_back(L'\n');

                    if (i + 1 < decoded.size() && decoded[i + 1] == L'\n')
                    {
                        ++i;
                    }
                }
                else
                {
                    result.Text.push_back(decoded[i]);
                }
            }

            return result;
        }
        catch (std::bad_alloc const&)
        {
            return Failed(E_OUTOFMEMORY);
        }
        catch (...)
        {
            return Failed(E_UNEXPECTED);
        }
    }

    _Use_decl_annotations_
    ThirdPartyNotices LoadThirdPartyNotices(HMODULE module, uint16_t resourceId) noexcept
    {
        auto const found = ::FindResourceW(module, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10)); // RT_RCDATA

        if (found == nullptr)
        {
            return Failed(LastError());
        }

        auto const size = ::SizeofResource(module, found);
        auto const loaded = ::LoadResource(module, found);

        if (loaded == nullptr)
        {
            return Failed(LastError());
        }

        auto const bytes = static_cast<char const*>(::LockResource(loaded));

        if (bytes == nullptr)
        {
            return Failed(HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
        }

        // A resource stays mapped for the life of the module, and the text is copied out of it.
        return DecodeThirdPartyNotices(std::string_view{ bytes, size });
    }
}
