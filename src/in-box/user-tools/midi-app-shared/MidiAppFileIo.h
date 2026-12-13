// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Pure: no precompiled header, no WinRT and no WIL, so document code and unit tests can use it.
// Each function takes a null-terminated path, so a std::wstring and a std::filesystem::path
// both pass theirs with c_str().

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace midiapp
{
    // For a caller that has always read a file whatever its size. Prefer a real limit.
    constexpr uint64_t NoFileSizeLimit = (std::numeric_limits<uint64_t>::max)();

    // Added to the target's name for the file WriteFileBytes writes first.
    constexpr wchar_t TemporaryWriteSuffix[] = L".writing";

    struct FileReadResult
    {
        std::vector<uint8_t> Bytes{};

        // ERROR_FILE_TOO_LARGE when the file is over the limit the caller gave
        DWORD Error{ ERROR_SUCCESS };

        bool Succeeded() const noexcept { return Error == ERROR_SUCCESS; }
    };

    struct FileWriteResult
    {
        DWORD Error{ ERROR_SUCCESS };

        bool Succeeded() const noexcept { return Error == ERROR_SUCCESS; }
    };

    namespace details
    {
        // Large reads and writes go in pieces, because one call takes a DWORD count.
        constexpr size_t FileChunkBytes = 16u * 1024 * 1024;

        class FileHandle
        {
        public:
            explicit FileHandle(_In_ HANDLE handle) noexcept : m_handle{ handle } {}
            FileHandle(FileHandle const&) = delete;
            FileHandle& operator=(FileHandle const&) = delete;
            ~FileHandle() noexcept { Close(); }

            HANDLE Get() const noexcept { return m_handle; }
            bool IsValid() const noexcept { return m_handle != INVALID_HANDLE_VALUE && m_handle != nullptr; }

            void Close() noexcept
            {
                if (IsValid())
                {
                    ::CloseHandle(m_handle);
                }

                m_handle = INVALID_HANDLE_VALUE;
            }

        private:
            HANDLE m_handle{ INVALID_HANDLE_VALUE };
        };

        inline DWORD LastErrorOr(_In_ DWORD fallback) noexcept
        {
            auto const error = ::GetLastError();

            return error == ERROR_SUCCESS ? fallback : error;
        }

        inline DWORD WriteAll(
            _In_ HANDLE file,
            _In_reads_bytes_(size) void const* data,
            _In_ size_t size) noexcept
        {
            auto const* bytes = static_cast<uint8_t const*>(data);
            size_t offset{ 0 };

            while (offset < size)
            {
                DWORD written{ 0 };
                auto const chunk = static_cast<DWORD>((std::min)(size - offset, FileChunkBytes));

                if (!::WriteFile(file, bytes + offset, chunk, &written, nullptr))
                {
                    return LastErrorOr(ERROR_WRITE_FAULT);
                }

                if (written == 0)
                {
                    return ERROR_WRITE_FAULT;
                }

                offset += written;
            }

            return ERROR_SUCCESS;
        }
    }

    // Reads a whole file, refusing one over maximumBytes before reading any of it. The file
    // is untrusted: set the limit for what the caller can safely hold. Fails if the file gets
    // shorter while it is read.
    inline FileReadResult ReadFileBytes(_In_z_ wchar_t const* path, _In_ uint64_t maximumBytes) noexcept
    {
        FileReadResult result{};

        details::FileHandle file{ ::CreateFileW(
            path,
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr) };

        if (!file.IsValid())
        {
            result.Error = details::LastErrorOr(ERROR_OPEN_FAILED);
            return result;
        }

        LARGE_INTEGER size{};

        if (!::GetFileSizeEx(file.Get(), &size) || size.QuadPart < 0)
        {
            result.Error = details::LastErrorOr(ERROR_READ_FAULT);
            return result;
        }

        auto const length = static_cast<uint64_t>(size.QuadPart);

        if (length > maximumBytes || length > static_cast<uint64_t>((std::numeric_limits<size_t>::max)()))
        {
            result.Error = ERROR_FILE_TOO_LARGE;
            return result;
        }

        try
        {
            result.Bytes.resize(static_cast<size_t>(length));
        }
        catch (...)
        {
            result.Bytes.clear();
            result.Error = ERROR_NOT_ENOUGH_MEMORY;
            return result;
        }

        size_t offset{ 0 };

        while (offset < result.Bytes.size())
        {
            DWORD read{ 0 };
            auto const chunk = static_cast<DWORD>((std::min)(result.Bytes.size() - offset, details::FileChunkBytes));

            if (!::ReadFile(file.Get(), result.Bytes.data() + offset, chunk, &read, nullptr))
            {
                result.Error = details::LastErrorOr(ERROR_READ_FAULT);
                result.Bytes.clear();
                return result;
            }

            if (read == 0)
            {
                result.Error = ERROR_HANDLE_EOF;
                result.Bytes.clear();
                return result;
            }

            offset += read;
        }

        return result;
    }

    inline FileReadResult ReadFileBytes(_In_ std::wstring const& path, _In_ uint64_t maximumBytes) noexcept
    {
        return ReadFileBytes(path.c_str(), maximumBytes);
    }

    // The four bytes a zip file starts with: "PK", 3, 4. A file that starts with them is a zip,
    // such as a content pack (ContentPack.h), whatever its extension says.
    inline constexpr uint8_t ZipFileSignature[]{ 0x50, 0x4B, 0x03, 0x04 };

    inline bool StartsWithZipSignature(_In_ std::span<uint8_t const> bytes) noexcept
    {
        return bytes.size() >= sizeof(ZipFileSignature) &&
            std::equal(std::begin(ZipFileSignature), std::end(ZipFileSignature), bytes.begin());
    }

    // Reads only the first four bytes, so it works on a file of any size, including one too big
    // for ReadFileBytes. False when the file can't be opened or read.
    inline bool FileStartsWithZipSignature(_In_z_ wchar_t const* path) noexcept
    {
        details::FileHandle file{ ::CreateFileW(
            path,
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr) };

        if (!file.IsValid())
        {
            return false;
        }

        uint8_t bytes[sizeof(ZipFileSignature)]{};
        DWORD read{ 0 };

        if (!::ReadFile(file.Get(), bytes, static_cast<DWORD>(sizeof(bytes)), &read, nullptr))
        {
            return false;
        }

        return StartsWithZipSignature(std::span<uint8_t const>{ bytes, read });
    }

    inline bool FileStartsWithZipSignature(_In_ std::wstring const& path) noexcept
    {
        return FileStartsWithZipSignature(path.c_str());
    }

    // Writes beside the target with TemporaryWriteSuffix added to its name, flushes it, then
    // moves it over the target in one step, so a failure part way leaves the file that was
    // there. The temporary file is deleted on any failure. The folder must let a file be
    // replaced; see OverwriteFileBytes for one that doesn't.
    inline FileWriteResult WriteFileBytes(
        _In_z_ wchar_t const* path,
        _In_reads_bytes_(size) void const* data,
        _In_ size_t size) noexcept
    {
        FileWriteResult result{};
        std::wstring temporary{};

        try
        {
            temporary = path;
            temporary += TemporaryWriteSuffix;
        }
        catch (...)
        {
            result.Error = ERROR_NOT_ENOUGH_MEMORY;
            return result;
        }

        {
            details::FileHandle file{ ::CreateFileW(
                temporary.c_str(),
                GENERIC_WRITE,
                0,
                nullptr,
                CREATE_ALWAYS,
                FILE_ATTRIBUTE_NORMAL,
                nullptr) };

            if (!file.IsValid())
            {
                result.Error = details::LastErrorOr(ERROR_OPEN_FAILED);
                return result;
            }

            result.Error = details::WriteAll(file.Get(), data, size);

            if (result.Succeeded() && !::FlushFileBuffers(file.Get()))
            {
                result.Error = details::LastErrorOr(ERROR_WRITE_FAULT);
            }
        }

        if (result.Succeeded() &&
            !::MoveFileExW(temporary.c_str(), path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            result.Error = details::LastErrorOr(ERROR_WRITE_FAULT);
        }

        if (!result.Succeeded())
        {
            ::DeleteFileW(temporary.c_str());
        }

        return result;
    }

    inline FileWriteResult WriteFileBytes(_In_z_ wchar_t const* path, _In_ std::span<uint8_t const> bytes) noexcept
    {
        return WriteFileBytes(path, bytes.data(), bytes.size());
    }

    inline FileWriteResult WriteFileBytes(_In_z_ wchar_t const* path, _In_ std::string_view bytes) noexcept
    {
        return WriteFileBytes(path, bytes.data(), bytes.size());
    }

    inline FileWriteResult WriteFileBytes(
        _In_ std::wstring const& path,
        _In_reads_bytes_(size) void const* data,
        _In_ size_t size) noexcept
    {
        return WriteFileBytes(path.c_str(), data, size);
    }

    inline FileWriteResult WriteFileBytes(_In_ std::wstring const& path, _In_ std::span<uint8_t const> bytes) noexcept
    {
        return WriteFileBytes(path.c_str(), bytes.data(), bytes.size());
    }

    inline FileWriteResult WriteFileBytes(_In_ std::wstring const& path, _In_ std::string_view bytes) noexcept
    {
        return WriteFileBytes(path.c_str(), bytes.data(), bytes.size());
    }

    // Truncates and rewrites the file in place. Only for a folder that lets a file be written
    // but not deleted or replaced, where WriteFileBytes can't work. A failure part way leaves
    // a damaged file, so use WriteFileBytes everywhere else.
    inline FileWriteResult OverwriteFileBytes(_In_ std::wstring const& path, _In_ std::string_view bytes) noexcept
    {
        FileWriteResult result{};

        details::FileHandle file{ ::CreateFileW(
            path.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr) };

        if (!file.IsValid())
        {
            result.Error = details::LastErrorOr(ERROR_OPEN_FAILED);
            return result;
        }

        result.Error = details::WriteAll(file.Get(), bytes.data(), bytes.size());

        return result;
    }
}
